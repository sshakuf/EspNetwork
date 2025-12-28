#include "ComManager.h"
#include "WiFi.h"
#include <Arduino.h>

// mac 88:56:A6:63:0A:DC
#define LED_PIN 8
#define BUTTON_PIN 9
#define BUTTON_HOLD_SHORT 100  // 0.1 second in milliseconds
#define BUTTON_HOLD_LONG 3000   // 3 seconds in milliseconds


#define TEST_OPCODE 0x22


// uint8_t defaultSlaveAddress[] = {0x88, 0x56, 0xA6, 0x63, 0x0A, 0xDC};
// uint8_t defaultSlaveAddress[] = {0x88, 0x56, 0xA6, 0x63, 0x14, 0x10};

uint8_t defaultSlaveAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
unsigned long lastHeartbeatAck = 0;

// Button state tracking
bool buttonPressed = false;
unsigned long buttonPressTime = 0;
bool shortHoldDetected = false;  // 1 second hold triggered
bool longHoldDetected = false;   // 5 second hold triggered

// Create ComManager instance
ComManager comManager;

// Blink LED to indicate connection
void blinkConnected() {
  digitalWrite(LED_PIN, HIGH);
  delay(50);
  digitalWrite(LED_PIN, LOW);
}

// ESP-NOW receive callback
void onDataRecv(const uint8_t *mac, const Message* msg) {
  blinkConnected();

  // Handle other messages
  if (msg->opcode == TEST_OPCODE) {
    String msgPayload = String((char *)msg->payload);
    Serial.print("TEST_OPCODE message received: ");
      Serial.print(msgPayload);
      Serial.println(" Index:" + String(msg->index));

  }
      //  else {
  //   Serial.println((const char *)data);
  //   blinkConnected();
  // }
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP); // Button pin with internal pull-up
  digitalWrite(LED_PIN, HIGH);
  Serial.begin(115200);
  delay(2000);
  digitalWrite(LED_PIN, LOW);

  Serial.println("\n\n=== ESP32 Starting ===");
  Serial.print("MAC Address: ");
  Serial.println(WiFi.macAddress());

  // Set default peer address
  comManager.setDefaultPeerAddress(defaultSlaveAddress);

  // Initialize communication manager
  if (!comManager.initialize(onDataRecv)) {
    Serial.println("ComManager initialization failed");
    return;
  }

  Serial.println("=== Setup Complete ===\n");
}

void checkButton() {
  // Check button state (active LOW due to INPUT_PULLUP)
  bool currentButtonState = digitalRead(BUTTON_PIN) == LOW;

  if (currentButtonState && !buttonPressed) {
    // Button just pressed
    buttonPressed = true;
    buttonPressTime = millis();
    shortHoldDetected = false;
    longHoldDetected = false;
  } else if (currentButtonState && buttonPressed) {
    // Button is being held - check hold duration
    unsigned long holdDuration = millis() - buttonPressTime;

    // Check for (long press)
    if (holdDuration >= BUTTON_HOLD_LONG && !longHoldDetected) {
      longHoldDetected = true;
      Serial.println("Button held for long press !");
      Serial.println("Broadcasting MAC address...");
      if (comManager.broadcastMAC() == ESP_OK) {
        Serial.println("MAC broadcast sent successfully");
        blinkConnected();
      } else {
        Serial.println("MAC broadcast failed");
      }
    }
    // Check for (short press)
    else if (holdDuration >= BUTTON_HOLD_SHORT && !shortHoldDetected) {
      shortHoldDetected = true;
      Serial.println("Button held for short press!");
      Serial.println("Sending test message...");
      if (comManager.sendCommand(TEST_OPCODE, (const uint8_t *)"test", 4) == ESP_OK) {
        Serial.println("Test message sent successfully");
        blinkConnected();
      } else {
        Serial.println("Test message send failed");
      }
    }
  } else if (!currentButtonState && buttonPressed) {
    // Button released
    buttonPressed = false;
  }
}

void loop() {
  comManager.loop();
  
  checkButton();

  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();

    // Check for mirror message prefix (!)
    if (cmd.startsWith("!")) {
      String mirrorMsg = cmd.substring(1);
      Serial.print("Sending mirror message: ");
      Serial.println(mirrorMsg);
      if (comManager.sendMirrorMessage(mirrorMsg.c_str()) == ESP_OK) {
        Serial.println("Mirror message sent successfully");
      } else {
        Serial.println("Mirror message send failed");
      }
      return;
    }

    cmd.toUpperCase();

    if (cmd == "OPEN" || cmd == "1") {
      comManager.sendCommand(1);
    } else if (cmd == "BROADCAST" || cmd == "B") {
      Serial.println("Broadcasting MAC address...");
      if (comManager.broadcastMAC() == ESP_OK) {
        Serial.println("MAC broadcast sent successfully");
      } else {
        Serial.println("MAC broadcast failed");
      }
    } else if (cmd.startsWith("PEER ")) {
      String macStr = cmd.substring(5);
      if (macStr.length() == 12) {
        uint8_t tempAddress[6];
        Serial.print("Setting new peer MAC: ");
        for (int i = 0; i < 6; ++i) {
          tempAddress[i] = (uint8_t)strtoul(
              macStr.substring(i * 2, i * 2 + 2).c_str(), nullptr, 16);
          Serial.print(tempAddress[i], HEX);
          Serial.print(":");
        }
        Serial.println();

        if (comManager.updatePeer(tempAddress)) {
          Serial.println("Peer updated successfully");
        } else {
          Serial.println("Failed to update peer");
        }
      }
    } else {
      comManager.sendCommand(TEST_OPCODE, (const uint8_t *)cmd.c_str(), cmd.length());
      // comManager.sendString_testing(cmd.c_str());
    }
  }
}

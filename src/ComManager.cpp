#include "ComManager.h"
#include "WiFi.h"
#include <string.h>

#define EEPROM_SIZE 64
#define MAC_ADDR_EEPROM_OFFSET 0

// Define static members
ComManager* ComManager::theComManager = nullptr;
void (*ComManager::on_recv_callback)(const uint8_t *, const Message*) = nullptr;

ComManager::ComManager() : isInitialized(false), messageIndex(0) {
  // Initialize with zeros
  memset(defaultPeerAddress, 0, 6);
  memset(currentPeerAddress, 0, 6);
  
  // Initialize retry buffer
  resetRetryState();
}

void ComManager::PrintMac(const uint8_t * mac)
{
  Serial.print("MAC Address: ");
      for (int i = 0; i < 6; i++) {
        Serial.printf("%02X", mac[i]);
        if (i < 5) Serial.print(":");
      }
      Serial.println();
}

void ComManager::onDataRecv(const uint8_t *mac, const uint8_t *data, int len)
{
  if (theComManager != nullptr) {
    // Check for mirror message first
    if (theComManager->handleMirrorMessage(mac, data, len)) {
      return; // Mirror message handled, don't call user callback
    }

    // Check for MAC broadcast
    if (theComManager->handleMACBroadcast(data, len)) {
      // Continue to call user callback for MAC broadcasts
    }

    // Check if this is a Message struct (at least the size of Message)
    if (len == sizeof(Message)) {
      Message* msg = (Message*)data;
      
      // Check if this is an ACK message
      if (msg->startByte == ACK_BYTE) {
        Serial.print("ACK received for message index: ");
        Serial.println(msg->index);
        
        // Check if this ACK is for a message we're waiting for
        if (theComManager->isWaitingForAck(msg->index)) {
          //Serial.print("ACK received for message ");
          //Serial.println(msg->index);
          theComManager->resetRetryState();
        }
        
        // Don't send ACK for ACK messages, and don't call user callback
        return;
      }
      
      // Check if this is a regular message (START_BYTE)
      if (msg->startByte == START_BYTE) {
        // Verify CRC
        uint8_t calculatedCrc = checksum(data, sizeof(Message) - 1);
        if (calculatedCrc == msg->crc) {

          // Call user callback if registered
        if (on_recv_callback != nullptr) {
          on_recv_callback(mac, (const Message*)msg);
        }
          // Send ACK back to sender
          theComManager->sendAck(msg->index, mac);
        } else {
          Serial.println("Message CRC verification failed");
        }
      }
    }

    
  }
}

bool ComManager::initialize(void (*onReceiveCallback)(const uint8_t *,
                                                      const Message *)) {
  if (isInitialized) {
    return true;
  }

  // Set static pointer to this instance
  theComManager = this;

  // Initialize WiFi in station mode
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();

  // Initialize ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    return false;
  }

  // Store user callback
  on_recv_callback = onReceiveCallback;

  // Register our static callback with ESP-NOW
  esp_now_register_recv_cb(ComManager::onDataRecv);
  // // Register receive callback if provided
  // if (onReceiveCallback != nullptr) {
  //   if (esp_now_register_recv_cb(onReceiveCallback) != ESP_OK) {
  //     Serial.println("Failed to register receive callback");
  //     return false;
  //   }
  // }

  // Initialize EEPROM
  EEPROM.begin(EEPROM_SIZE);

  // Load peer from EEPROM
  loadPeerFromEEPROM();
  Serial.print("Loaded peer from EEPROM: ");
  PrintMac(currentPeerAddress);
  Serial.print("________ ");

  // // Check if EEPROM has valid MAC (not all 0xFF)
  // bool hasValidMac = false;


  // // If no valid MAC in EEPROM, use default
  // if (!hasValidMac && defaultPeerAddress[0] != 0) {
  //   memcpy(currentPeerAddress, defaultPeerAddress, 6);
  //   savePeerToEEPROM();
  // }

  // Add the peer
  if (currentPeerAddress[0] != 0 || currentPeerAddress[1] != 0) {
    if (addPeerInternal(currentPeerAddress) == ESP_OK) {
      
    } else {
      Serial.println("Failed to add peer");
      return false;
    }
  }

  // Add broadcast peer for MAC broadcasting
  if (currentPeerAddress[0] != 0xff || currentPeerAddress[1] != 0xff) {
    uint8_t broadcastAddr[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    if (addPeerInternal(broadcastAddr) == ESP_OK) {
      Serial.println("Broadcast peer added successfully");
    } else {
      Serial.println("Warning: Failed to add broadcast peer");
    }
  }

  isInitialized = true;
  return true;
}

esp_err_t ComManager::send(const uint8_t *data, size_t len) {
  if (!isInitialized) {
    return ESP_ERR_INVALID_STATE;
  }
  return esp_now_send(currentPeerAddress, data, len);
}

esp_err_t ComManager::sendString_testing(const char *buffer) {
  return send((const uint8_t *)buffer, strlen(buffer));
}

esp_err_t ComManager::sendMirrorMessage(const char *buffer) {
  if (!isInitialized) {
    return ESP_ERR_INVALID_STATE;
  }

  size_t msgLen = strlen(buffer);
  size_t totalLen = msgLen + 1; // +1 for start byte
  uint8_t *msg = new uint8_t[totalLen];

  msg[0] = MIRROR_START_BYTE;
  memcpy(&msg[1], buffer, msgLen);

  esp_err_t result = esp_now_send(currentPeerAddress, msg, totalLen);
  delete[] msg;

  return result;
}

esp_err_t ComManager::sendCommand(uint8_t opcode, const uint8_t* data, size_t dataLen) {
  // Check if currently waiting for ACK - cancel retry if new message takes priority
  if (retryBuffer.state == RETRY_WAITING_ACK) {
    Serial.print("Cancelling retry for message ");
    Serial.print(retryBuffer.messageIndex);
    Serial.println(", new message takes priority");
    resetRetryState();
  }
  
  Message msg;
  
  // Populate message fields
  msg.startByte = START_BYTE;
  msg.index = messageIndex++;
  msg.opcode = opcode;
  
  // Initialize payload to zeros
  memset(msg.payload, 0, sizeof(msg.payload));
  
  // Copy provided data into payload if available
  if (data != nullptr && dataLen > 0) {
    // Copy min(dataLen, 12) bytes to prevent buffer overflow
    size_t bytesToCopy = (dataLen < sizeof(msg.payload)) ? dataLen : sizeof(msg.payload);
    memcpy(msg.payload, data, bytesToCopy);
  }
  
  // Calculate CRC over all fields except the CRC field itself
  // CRC is calculated over: startByte + index + opcode + payload
  msg.crc = 0;
  uint8_t* msgBytes = (uint8_t*)&msg;
  msg.crc = checksum(msgBytes, sizeof(Message) - 1);
  
  esp_err_t result = send((const uint8_t*)&msg, sizeof(Message));
  
  // Start retry timer if send was successful
  if (result == ESP_OK) {
    startRetryTimer(msg);
  }
  
  return result;
}

esp_err_t ComManager::sendAck(uint16_t messageIndex, const uint8_t *peerAddr) {
  Message ackMsg;
  
  // Populate ACK message fields
  ackMsg.startByte = ACK_BYTE;
  ackMsg.index = messageIndex;  // Echo back the received message index
  ackMsg.opcode = 0;
  
  // Initialize payload to zeros
  memset(ackMsg.payload, 0, sizeof(ackMsg.payload));
  
  // Calculate CRC
  ackMsg.crc = 0;
  uint8_t* msgBytes = (uint8_t*)&ackMsg;
  ackMsg.crc = checksum(msgBytes, sizeof(Message) - 1);
  
  // Send ACK to the specific peer that sent the message
  return esp_now_send(peerAddr, (const uint8_t*)&ackMsg, sizeof(Message));
}

esp_err_t ComManager::broadcastMAC() {
  if (!isInitialized) {
    return ESP_ERR_INVALID_STATE;
  }

  // Get local MAC address
  uint8_t localMAC[6];
  WiFi.macAddress(localMAC);

  // Create broadcast message: [START_BYTE][OPCODE][MAC:6 bytes][CHECKSUM]
  uint8_t msg[9];
  msg[0] = START_BYTE;
  msg[1] = MAC_BROADCAST_OPCODE;
  memcpy(&msg[2], localMAC, 6);
  msg[8] = checksum(msg, 8);

  // Broadcast to all devices (FF:FF:FF:FF:FF:FF)
  uint8_t broadcastAddr[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  return esp_now_send(broadcastAddr, msg, sizeof(msg));
}

bool ComManager::handleMACBroadcast(const uint8_t *data, int len) {

  // Check if this is a MAC broadcast message
  if (len == 9 && data[0] == START_BYTE && data[1] == MAC_BROADCAST_OPCODE) {
    // Verify checksum
    if (data[8] != checksum(data, 8)) {
      Serial.println("MAC broadcast checksum failed");
      return false;
    }

    // Extract MAC address
    uint8_t receivedMAC[6];
    memcpy(receivedMAC, &data[2], 6);

    Serial.print("MAC_BROADCAST received: ");
    for (int i = 0; i < 6; i++) {
      Serial.printf("%02X", receivedMAC[i]);
      if (i < 5) Serial.print(":");
    }
    Serial.println();

    // Update peer to this MAC
    updatePeer(receivedMAC);
    // Add broadcast peer for MAC broadcasting
    uint8_t broadcastAddr[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    if (addPeerInternal(broadcastAddr) == ESP_OK) {
      Serial.println("Broadcast peer added successfully");
    } else {
      Serial.println("Warning: Failed to add broadcast peer");
    }
    Serial.println("Peer updated from broadcast");

    return true;
  }
  return false;
}

bool ComManager::handleMirrorMessage(const uint8_t *mac, const uint8_t *data, int len) {
  // Check if this is a mirror message (starts with 0xBB)
  if (len > 1 && data[0] == MIRROR_START_BYTE) {
    // Extract the message content (everything after the start byte)
    size_t msgLen = len - 1;
    char *messageContent = new char[msgLen + 1];
    memcpy(messageContent, &data[1], msgLen);
    messageContent[msgLen] = '\0';

    Serial.print("MIRROR message received: ");
    Serial.println(messageContent);

    // Mirror it back with START_BYTE (0xAA)
    Serial.print("Mirroring back: ");
    Serial.println(messageContent);

    sendString_testing(messageContent);

    delete[] messageContent;
    return true;
  }
  return false;
}

bool ComManager::addPeer(const uint8_t *peerAddr) {
  return addPeerInternal(peerAddr) == ESP_OK;
}

bool ComManager::removePeer(const uint8_t *peerAddr) {
  return esp_now_del_peer(peerAddr) == ESP_OK;
}

bool ComManager::updatePeer(const uint8_t *newPeerAddr) {
  // Remove old peer
  removePeer(currentPeerAddress);

  // Update current peer address
  memcpy(currentPeerAddress, newPeerAddr, 6);

  // Save to EEPROM
  savePeerToEEPROM();

  // Add new peer
  return addPeer(currentPeerAddress);
}

void ComManager::setDefaultPeerAddress(const uint8_t *addr) {
  memcpy(defaultPeerAddress, addr, 6);
}

void ComManager::loadPeerFromEEPROM() {
  for (int i = 0; i < 6; i++) {
    currentPeerAddress[i] = EEPROM.read(MAC_ADDR_EEPROM_OFFSET + i);
  }
}

void ComManager::savePeerToEEPROM() {
  for (int i = 0; i < 6; i++) {
    EEPROM.write(MAC_ADDR_EEPROM_OFFSET + i, currentPeerAddress[i]);
  }
  EEPROM.commit();
}


esp_err_t ComManager::addPeerInternal(const uint8_t *peerAddr) {
  Serial.print("Adding peer: ");
  PrintMac(peerAddr);
  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, peerAddr, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;
  return esp_now_add_peer(&peerInfo);
}

uint8_t ComManager::checksum(const uint8_t *data, int len) {
  uint8_t crc = 0;
  for (int i = 0; i < len; i++) {
    crc ^= data[i];
  }
  return crc;
}

// Retry mechanism helper methods
void ComManager::resetRetryState() {
  retryBuffer.state = RETRY_IDLE;
  retryBuffer.retryCount = 0;
  retryBuffer.messageIndex = 0;
}

void ComManager::startRetryTimer(const Message& msg) {
  retryBuffer.msg = msg;
  retryBuffer.messageIndex = msg.index;
  retryBuffer.sendTime = millis();
  retryBuffer.retryCount = 0;
  retryBuffer.state = RETRY_WAITING_ACK;
}

bool ComManager::isWaitingForAck(uint16_t ackIndex) {
  return (retryBuffer.state == RETRY_WAITING_ACK) && (retryBuffer.messageIndex == ackIndex);
}

void ComManager::loop() {
  // Check if we're waiting for an ACK
  if (retryBuffer.state != RETRY_WAITING_ACK) {
    return; // Nothing to do
  }
  
  // Calculate elapsed time
  unsigned long elapsed = millis() - retryBuffer.sendTime;
  
  // Check if timeout has expired
  if (elapsed < RETRY_TIMEOUT) {
    return; // Still waiting
  }
  
  // Timeout expired - check if we should retry
  if (retryBuffer.retryCount < MAX_RETRY_COUNT) {
    // Increment retry count
    retryBuffer.retryCount++;
    
    Serial.print("Retry attempt ");
    Serial.print(retryBuffer.retryCount);
    Serial.print(" for message ");
    Serial.println(retryBuffer.messageIndex);
    
    // Resend the message
    send((const uint8_t*)&retryBuffer.msg, sizeof(Message));
    
    // Update send time
    retryBuffer.sendTime = millis();
  } else {
    // Max retries reached
    Serial.print("Max retries reached for message ");
    Serial.print(retryBuffer.messageIndex);
    Serial.println(", giving up");
    
    retryBuffer.state = RETRY_FAILED;
    resetRetryState();
  }
}

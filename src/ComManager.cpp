#include "ComManager.h"
#include "WiFi.h"
#include <string.h>

#define EEPROM_SIZE 64
#define MAC_ADDR_EEPROM_OFFSET 0

// Define static members
ComManager* ComManager::theComManager = nullptr;
void (*ComManager::on_recv_callback)(const uint8_t *, const uint8_t *, int) = nullptr;

ComManager::ComManager() : isInitialized(false) {
  // Initialize with zeros
  memset(defaultPeerAddress, 0, 6);
  memset(currentPeerAddress, 0, 6);
}

void ComManager::PrintMac(const uint8_t * mac)
{
  Serial.println("Peer added successfully");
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

    // Call user callback if registered
    if (on_recv_callback != nullptr) {
      on_recv_callback(mac, data, len);
    }
  }
}

bool ComManager::initialize(void (*onReceiveCallback)(const uint8_t *,
                                                      const uint8_t *, int)) {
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

  // Check if EEPROM has valid MAC (not all 0xFF)
  bool hasValidMac = false;


  // If no valid MAC in EEPROM, use default
  if (!hasValidMac && defaultPeerAddress[0] != 0) {
    memcpy(currentPeerAddress, defaultPeerAddress, 6);
    savePeerToEEPROM();
  }

  // Add the peer
  if (currentPeerAddress[0] != 0 || currentPeerAddress[1] != 0) {
    if (addPeerInternal(currentPeerAddress) == ESP_OK) {
      
    } else {
      Serial.println("Failed to add peer");
      return false;
    }
  }

  // Add broadcast peer for MAC broadcasting
  uint8_t broadcastAddr[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  if (addPeerInternal(broadcastAddr) == ESP_OK) {
    Serial.println("Broadcast peer added successfully");
  } else {
    Serial.println("Warning: Failed to add broadcast peer");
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

esp_err_t ComManager::sendString(const char *buffer) {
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

esp_err_t ComManager::sendCommand(uint8_t opcode) {
  uint8_t msg[4];
  msg[0] = START_BYTE;
  msg[1] = 0x01;
  msg[2] = opcode;
  msg[3] = msg[0] ^ msg[1] ^ msg[2]; // checksum
  return send(msg, sizeof(msg));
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

    sendString(messageContent);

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

const uint8_t *ComManager::getCurrentPeer() const { return currentPeerAddress; }

uint8_t ComManager::checksum(const uint8_t *data, int len) {
  uint8_t cs = 0;
  for (int i = 0; i < len; i++) {
    cs ^= data[i];
  }
  return cs;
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

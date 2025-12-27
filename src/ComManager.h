#ifndef COMMANAGER_H
#define COMMANAGER_H

#include <Arduino.h>
#include <EEPROM.h>
#include <esp_now.h>

#define START_BYTE 0xAA
#define MIRROR_START_BYTE 0xBB
#define MAC_BROADCAST_OPCODE 0xFE

class ComManager {
public:
  ComManager();

  // Static members
  static ComManager* theComManager;
  static void (*on_recv_callback)(const uint8_t *, const uint8_t *, int);
  static void onDataRecv(const uint8_t *mac, const uint8_t *data, int len);

  // Initialize ESP-NOW and register callback
  bool initialize(void (*onReceiveCallback)(const uint8_t *, const uint8_t *,
                                            int));

  // Send raw data
  esp_err_t send(const uint8_t *data, size_t len);

  // Send string
  esp_err_t sendString(const char *buffer);

  // Send mirror message (with 0xBB start byte)
  esp_err_t sendMirrorMessage(const char *buffer);

  // Send command with opcode
  esp_err_t sendCommand(uint8_t opcode);

  // Broadcast MAC address to all devices
  esp_err_t broadcastMAC();

  // Check if received data is a MAC broadcast and handle it
  bool handleMACBroadcast(const uint8_t *data, int len);

  // Check if received data is a mirror message and handle it
  bool handleMirrorMessage(const uint8_t *mac, const uint8_t *data, int len);

  // Peer management
  bool addPeer(const uint8_t *peerAddr);
  bool removePeer(const uint8_t *peerAddr);
  bool updatePeer(const uint8_t *newPeerAddr);

  // MAC address management
  void setDefaultPeerAddress(const uint8_t *addr);
  void loadPeerFromEEPROM();
  void savePeerToEEPROM();
  const uint8_t *getCurrentPeer() const;
  void PrintMac(const uint8_t * mac);

  // Utility
  static uint8_t checksum(const uint8_t *data, int len);

private:
  uint8_t defaultPeerAddress[6];
  uint8_t currentPeerAddress[6];
  bool isInitialized;

  esp_err_t addPeerInternal(const uint8_t *peerAddr);
};

#endif // COMMANAGER_H

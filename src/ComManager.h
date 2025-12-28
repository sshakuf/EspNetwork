#ifndef COMMANAGER_H
#define COMMANAGER_H

#include <Arduino.h>
#include <EEPROM.h>
#include <esp_now.h>

#define RETRY_TIMEOUT 100        // 10ms timeout for ACK
#define MAX_RETRY_COUNT 5       // Maximum retry attempts

#define START_BYTE 0xAA
#define MIRROR_START_BYTE 0xBB
#define MAC_BROADCAST_OPCODE 0xFE
#define ACK_BYTE 0xAC

// Message structure with running index
struct Message {
  uint8_t startByte;
  uint16_t index;
  uint8_t opcode;
  uint8_t payload[12];
  uint8_t crc;
} __attribute__((packed));

class ComManager {
public:
  ComManager();

  // Static members
  static ComManager* theComManager;
  static void (*on_recv_callback)(const uint8_t *, const Message*);
  static void onDataRecv(const uint8_t *mac, const uint8_t *data, int len);

  // Initialize ESP-NOW and register callback
  bool initialize(void (*onReceiveCallback)(const uint8_t *, const Message*));


  // Send mirror message (with 0xBB start byte)
  esp_err_t sendMirrorMessage(const char *buffer);

  // Send command with opcode
  esp_err_t sendCommand(uint8_t opcode, const uint8_t* data = nullptr, size_t dataLen = 0);

  // Must be called from main loop
  void loop();

  // Broadcast MAC address to all devices
  esp_err_t broadcastMAC();

  // Peer management
  bool addPeer(const uint8_t *peerAddr);
  bool removePeer(const uint8_t *peerAddr);
  bool updatePeer(const uint8_t *newPeerAddr);

  // MAC address management
  void setDefaultPeerAddress(const uint8_t *addr);
  void loadPeerFromEEPROM();
  void savePeerToEEPROM();
  void PrintMac(const uint8_t * mac);

  // Utility
  static uint8_t checksum(const uint8_t *data, int len);

  // Send string
  esp_err_t sendString_testing(const char *buffer);


protected:
  // Send raw data
  esp_err_t send(const uint8_t *data, size_t len);


  // Send ACK message for a received message index
  esp_err_t sendAck(uint16_t messageIndex, const uint8_t *peerAddr);

  // Check if received data is a MAC broadcast and handle it
  bool handleMACBroadcast(const uint8_t *data, int len);

  // Check if received data is a mirror message and handle it
  bool handleMirrorMessage(const uint8_t *mac, const uint8_t *data, int len);


private:
  enum RetryState {
    RETRY_IDLE,           // No message pending
    RETRY_WAITING_ACK,    // Waiting for ACK
    RETRY_FAILED          // Max retries reached
  };

  struct {
    Message msg;                  // Message to retry
    uint16_t messageIndex;        // Index of message waiting for ACK
    unsigned long sendTime;       // Timestamp when message was sent
    uint8_t retryCount;          // Current retry attempt count
    RetryState state;            // Current retry state
  } retryBuffer;

  uint8_t defaultPeerAddress[6];
  uint8_t currentPeerAddress[6];
  bool isInitialized;
  uint16_t messageIndex;

  esp_err_t addPeerInternal(const uint8_t *peerAddr);
  
  void resetRetryState();
  void startRetryTimer(const Message& msg);
  bool isWaitingForAck(uint16_t ackIndex);
};

#endif // COMMANAGER_H

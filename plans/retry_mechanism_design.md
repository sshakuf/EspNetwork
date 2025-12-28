# Retry Mechanism Design for ComManager

## Overview

Implement an automatic retry mechanism that resends messages if ACK is not received within a timeout period. The system will track the last sent message and retry up to a maximum count before giving up.

## Requirements

1. **Timeout**: Wait 10ms (RETRY_TIMEOUT) for ACK after sending
2. **Max Retries**: Maximum retry count (MAX_RETRY_COUNT) before giving up
3. **Message Tracking**: Save the last message sent for potential retry
4. **New Message Priority**: If a new message is sent, stop retrying the old message
5. **Loop Method**: Non-blocking loop method to be called from main loop

## Architecture

### State Machine

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> WaitingForAck: sendCommand called
    WaitingForAck --> Idle: ACK received
    WaitingForAck --> Retrying: Timeout expired
    Retrying --> WaitingForAck: Resend message
    Retrying --> Failed: Max retries reached
    Failed --> Idle: Give up
    WaitingForAck --> Idle: New message sent
    Retrying --> Idle: New message sent
```

### Data Flow

```mermaid
flowchart TD
    A[sendCommand called] --> B[Save message to buffer]
    B --> C[Send message via ESP-NOW]
    C --> D[Start timeout timer]
    D --> E[Set state to WaitingForAck]
    E --> F{loop method called}
    F --> G{State?}
    G -->|Idle| F
    G -->|WaitingForAck| H{Timeout expired?}
    H -->|No| F
    H -->|Yes| I{Retry count < MAX?}
    I -->|Yes| J[Increment retry count]
    J --> K[Resend message]
    K --> L[Restart timeout timer]
    L --> F
    I -->|No| M[Set state to Failed]
    M --> N[Log failure]
    N --> O[Reset to Idle]
    O --> F
    P[ACK received] --> Q[Match message index?]
    Q -->|Yes| R[Set state to Idle]
    Q -->|No| F
    R --> S[Reset retry count]
    S --> F
```

## Implementation Details

### Constants

```cpp
#define RETRY_TIMEOUT 10        // 10ms timeout for ACK
#define MAX_RETRY_COUNT 5       // Maximum retry attempts
```

### New Data Structures

#### Retry State Enum

```cpp
enum RetryState {
  RETRY_IDLE,           // No message pending
  RETRY_WAITING_ACK,    // Waiting for ACK
  RETRY_FAILED          // Max retries reached
};
```

#### Message Buffer

Store the last sent message for potential retry:

```cpp
struct {
  Message msg;              // The message to retry
  uint16_t messageIndex;    // Index of message waiting for ACK
  unsigned long sendTime;   // Time when message was sent
  uint8_t retryCount;       // Current retry attempt count
  RetryState state;         // Current retry state
} retryBuffer;
```

### Class Modifications

#### ComManager.h - New Members

```cpp
private:
  // Retry mechanism state
  struct {
    Message msg;
    uint16_t messageIndex;
    unsigned long sendTime;
    uint8_t retryCount;
    RetryState state;
  } retryBuffer;

  // Helper methods
  void resetRetryState();
  void startRetryTimer(const Message& msg);
  bool isWaitingForAck(uint16_t ackIndex);
```

#### ComManager.h - New Public Method

```cpp
public:
  // Must be called from main loop
  void loop();
```

### Method Implementations

#### [`sendCommand`](src/ComManager.cpp:179) Modifications

1. Before sending, check if we're waiting for ACK on a previous message
2. If yes, cancel the retry (new message takes priority)
3. After successful send, save message to retry buffer
4. Start retry timer
5. Set state to RETRY_WAITING_ACK

#### [`onDataRecv`](src/ComManager.cpp:28) Modifications

1. When ACK is received, check if it matches the pending message index
2. If match found, set retry state to RETRY_IDLE
3. Reset retry count

#### New [`loop`](src/ComManager.cpp) Method

```cpp
void ComManager::loop() {
  if (retryBuffer.state == RETRY_WAITING_ACK) {
    unsigned long elapsed = millis() - retryBuffer.sendTime;

    if (elapsed >= RETRY_TIMEOUT) {
      if (retryBuffer.retryCount < MAX_RETRY_COUNT) {
        // Retry the message
        retryBuffer.retryCount++;
        Serial.printf("Retrying message index %d (attempt %d/%d)\n",
                     retryBuffer.messageIndex,
                     retryBuffer.retryCount,
                     MAX_RETRY_COUNT);

        // Resend the message
        send((const uint8_t*)&retryBuffer.msg, sizeof(Message));

        // Restart timer
        retryBuffer.sendTime = millis();
      } else {
        // Max retries reached
        Serial.printf("Message index %d failed after %d retries\n",
                     retryBuffer.messageIndex,
                     MAX_RETRY_COUNT);
        retryBuffer.state = RETRY_FAILED;
        resetRetryState();
      }
    }
  }
}
```

## Integration with main.cpp

### Update main loop

```cpp
void loop() {
  // Call ComManager loop for retry mechanism
  comManager.loop();

  // Existing code...
  checkButton();
  // ... rest of loop code
}
```

## Benefits

1. **Reliability**: Automatic retry ensures messages are delivered even with packet loss
2. **Non-blocking**: Uses millis() for timing, doesn't block main loop
3. **Configurable**: Easy to adjust timeout and retry count
4. **Priority**: New messages always take priority over retries
5. **Visibility**: Serial logging shows retry attempts and failures
6. **Efficient**: Only retries when necessary, minimal overhead when idle

## Testing Strategy

1. **Normal Operation**: Verify messages are sent and ACKs received without retries
2. **Packet Loss**: Simulate packet loss by temporarily disabling ACK sending
3. **Timeout**: Verify retry occurs after 10ms timeout
4. **Max Retries**: Verify system gives up after MAX_RETRY_COUNT attempts
5. **New Message Priority**: Send new message while waiting for ACK, verify old retry is cancelled
6. **Performance**: Measure loop execution time to ensure minimal overhead

## Future Enhancements

1. **Callback on Failure**: Add callback function when message fails after max retries
2. **Exponential Backoff**: Increase timeout with each retry attempt
3. **Statistics**: Track success rate, retry counts, failure counts
4. **Queue**: Support multiple pending messages with retry
5. **Selective Retry**: Option to disable retry for certain message types

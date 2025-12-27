# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

ESP32-C3 firmware for wireless communication using ESP-NOW protocol. Built with PlatformIO and Arduino framework for the Super Mini ESP32-C3 board.

## Build System

**PlatformIO Configuration**: [platformio.ini](platformio.ini)

- Default environment: `super_mini_esp32c3`
- Platform: ESP32 (espressif32)
- Framework: Arduino
- Monitor speed: 460800 baud

**Build Commands**:

```bash
# Build project
pio run --environment super_mini_esp32c3

# Build and upload to device
pio run --target upload

# Open serial monitor
pio device monitor

# Build, upload, and monitor
pio run --target upload && pio device monitor

# Clean build artifacts
pio run --target clean
```

## Architecture

### Core Components

**ComManager** ([src/ComManager.h](src/ComManager.h), [src/ComManager.cpp](src/ComManager.cpp))

- Singleton-style ESP-NOW communication manager
- Manages peer connections and MAC address broadcasting
- Handles EEPROM persistence of peer addresses
- Implements static callback pattern for ESP-NOW receive events

**Key Design Pattern**:

- Uses static members (`theComManager`, `on_recv_callback`) to bridge ESP-NOW C-style callbacks to C++ instance methods
- Static `onDataRecv()` function wraps instance method calls and user callbacks
- Must call `initialize()` to set `theComManager = this` before use

**Main Application** ([src/main.cpp](src/main.cpp))

- Button interface on GPIO 9 with pull-up (active LOW)
  - Short press (100ms): Send test message
  - Long press (3s): Broadcast MAC address
- Serial command interface (115200 baud default, 460800 for monitor)
- Peer management and communication status tracking

### Communication Protocol

**Message Format**:

- Start byte: `0xAA`
- MAC broadcast opcode: `0xFE`
- Checksum: XOR of all bytes

**MAC Broadcast Message** (9 bytes):

```
[START_BYTE][MAC_BROADCAST_OPCODE][6-byte MAC][CHECKSUM]
```

**Command Message** (4 bytes):

```
[START_BYTE][LENGTH][OPCODE][CHECKSUM]
```

### Serial Commands

Available commands (case-insensitive):

- `OPEN` or `1`: Send command with opcode 1
- `BROADCAST` or `B`: Broadcast local MAC address
- `PEER <12-hex-digits>`: Update peer MAC (e.g., `PEER 88566A630ADC`)
- Any other text: Send as raw string

### EEPROM Storage

- Size: 64 bytes
- MAC address offset: 0
- Stores current peer address (6 bytes)
- Loaded on initialization, saved on peer updates

## Important C++ Patterns

### Static Member Initialization

Static members declared in class must be defined in .cpp file:

```cpp
// In ComManager.h
class ComManager {
  static ComManager* theComManager;
  static void (*on_recv_callback)(const uint8_t *, const uint8_t *, int);
};

// In ComManager.cpp
ComManager* ComManager::theComManager = nullptr;
void (*ComManager::on_recv_callback)(const uint8_t *, const uint8_t *, int) = nullptr;
```

### ESP-NOW Callback Pattern

ESP-NOW requires C-style function pointers. Bridge to C++ methods using:

1. Static function with C linkage
2. Static pointer to class instance
3. Call instance methods through pointer
4. Support user-provided callbacks via function pointer member

## Hardware Configuration

**Target Board**: Super Mini ESP32-C3

- Uses custom board definition in PlatformIO
- RISC-V architecture (riscv32-esp toolchain)
- GPIO 9: Button input (internal pull-up)
- GPIO 8: LED output (connection indicator)

## Development Notes

- The project uses C++11 standard (`gnu++11`)
- WiFi is initialized in Station mode (no AP)
- ESP-NOW operates independently of WiFi connection
- Button debouncing is handled by hold duration timers
- Peer addresses persist across power cycles via EEPROM

# Paddle AI Firmware (nRF52840 Sense Starter Kit)

Base firmware starter kit for the **Seeed Studio XIAO nRF52840 Sense** using **PlatformIO** in **VS Code**.

This initial check-in includes a simple baseline sketch that:
- prints chip/device information over USB serial at boot
- blinks the onboard LED
- prints a heartbeat message every 5 seconds

## Hardware

- **Board:** [Seeed Studio XIAO nRF52840 Sense](https://wiki.seeedstudio.com/XIAO_BLE/)
- **MCU:** Nordic nRF52840 (ARM Cortex-M4F @ 64 MHz)
- **Memory:** 1 MB flash + 256 KB RAM (+ 2 MB onboard QSPI flash on board)
- **USB:** Native USB (TinyUSB / UF2 bootloader)
- **Onboard sensors:** PDM microphone, 6-axis IMU (LSM6DS3TR-C)

## Prerequisites / Downloads

Install these before opening the project:

1. **Visual Studio Code**
   - Download: https://code.visualstudio.com/

2. **PlatformIO IDE extension for VS Code**
   - VS Code Marketplace: https://marketplace.visualstudio.com/items?itemName=platformio.platformio-ide
   - Or install from VS Code: Extensions (`Cmd+Shift+X` on macOS) → search `PlatformIO IDE` → Install.

3. **Python 3** (required by PlatformIO Core)
   - macOS usually includes Python 3; PlatformIO can also manage its own environment.
   - Download if needed: https://www.python.org/downloads/

4. **Git** (to clone/push this repo)
   - Download: https://git-scm.com/downloads

5. **USB data cable** for XIAO nRF52840 Sense
   - Must be a data-capable cable (not charge-only).

> No separate Arduino Board Manager setup is required for this PlatformIO project.

## Project Structure

```text
.
├── .gitignore
├── .vscode/
│   └── extensions.json          # Recommends PlatformIO extension
├── boards/
│   └── seeed_xiao_nrf52840_sense_usb.json  # Optional/custom board definition (not used by default env)
├── platformio.ini               # PlatformIO environment/config
├── src/
│   └── main.cpp                 # Firmware entry point
└── README.md
```

## PlatformIO Configuration (`platformio.ini`)

The project uses this environment:

```ini
; XIAO nRF52840 Sense — correct board + upload config
[env:seeed_xiao_nrf52840_sense]
platform = https://github.com/Seeed-Studio/platform-seeedboards.git
board = seeed-xiao-afruitnrf52-nrf52840-sense
framework = arduino
monitor_speed = 115200
monitor_filters = default, log2file
monitor_rts = 0
monitor_dtr = 0
```

### Why these settings matter

- **platform**: Uses Seeed Studio's PlatformIO platform package for XIAO boards.
- **board**: Selects the XIAO nRF52840 Sense board definition.
- **framework = arduino**: Uses the Adafruit/Arduino nRF52 core provided by the platform.
- **monitor_speed = 115200**: Matches `Serial.begin(115200);` in firmware.
- **monitor_rts = 0 / monitor_dtr = 0**: Prevents monitor open/close from toggling control lines unexpectedly.

## Getting Started (VS Code + PlatformIO)

### 1. Clone the repository

```bash
git clone https://github.com/vinukj/paddle-ai-firmware.git
cd paddle-ai-firmware
```

### 2. Open in VS Code

```bash
code .
```

When prompted, install recommended extensions (PlatformIO IDE).

### 3. Let PlatformIO install dependencies

On first open/build, PlatformIO will automatically download:
- Seeed Studio platform/package dependencies
- nRF52 Arduino framework/toolchain
- adafruit-nrfutil and required tools

This may take several minutes on first setup.

### 4. Build the firmware

From VS Code:
- Use PlatformIO sidebar → `Project Tasks` → `seeed_xiao_nrf52840_sense` → `General` → `Build`

Or from terminal:

```bash
export PATH="$HOME/.platformio/penv/bin:$PATH"
pio run
```

### 5. Put the board in bootloader mode (if needed)

For XIAO nRF52840 Sense:
1. Connect the board via USB data cable.
2. **Double-tap the RESET button** quickly.
3. The board should enter UF2 bootloader mode. On macOS, you may see a `XIAO-SENSE` volume.

If the board is already running a compatible UF2/serial bootloader, PlatformIO upload may also auto-reset it.

### 6. Upload/Flash firmware

From VS Code:
- PlatformIO → `Project Tasks` → `seeed_xiao_nrf52840_sense` → `General` → `Upload`

**Firmware envs (DRAFT):**

```bash
# Default IMU probe
pio run -e seeed_xiao_nrf52840_sense -t upload

# PDM feature-only spike (no raw audio storage/print)
pio run -e seeed_xiao_nrf52840_sense_pdm_spike -t upload

# QSPI read-only probe (no erase/write; debug scaffold)
pio run -e seeed_xiao_nrf52840_sense_qspi_spike_adafruit -t upload

# BLE Bluefruit advert/notify spike
pio run -e seeed_xiao_nrf52840_sense_ble_spike -t upload

# BLE GATT demo (draft paddle service/characteristics, Bluefruit)
pio run -e seeed_xiao_nrf52840_sense_ble_gatt_demo -t upload

# Recorder demo (IMU + RAM session_file, no flash/BLE)
pio run -e seeed_xiao_nrf52840_sense_recorder_demo -t upload
```

After a spike, reflash the default `seeed_xiao_nrf52840_sense` env.

Or from terminal:

```bash
export PATH="$HOME/.platformio/penv/bin:$PATH"
pio run -t upload
```

Expected success message includes `Device programmed.`

### 7. Monitor serial output

From VS Code:
- PlatformIO → `Project Tasks` → `seeed_xiao_nrf52840_sense` → `General` → `Monitor`

Or from terminal:

```bash
export PATH="$HOME/.platformio/penv/bin:$PATH"
pio device monitor -b 115200
```

If you open the monitor after boot, you may miss the startup banner. Single-tap RESET once to see the full boot output.

## Expected Serial Output

At boot, the firmware prints chip information:

```text
==========================================
   Seeed XIAO nRF52840 Sense - Chip Info
==========================================
CPU Freq: 64 MHz (ARM Cortex-M4F)
Flash Size: 1MB internal + 2MB QSPI Flash
RAM Size: 256 KB
Device ID (FICR): 0x...
MAC Address: ...
Onboard Sensors:
  - PDM Digital Microphone (Audio)
  - 6-axis IMU (LSM6DS3TR-C)
==========================================
```

Then every 5 seconds:

```text
Heartbeat [uptime ms]: 16179
```

The onboard LED also blinks during normal operation.

## Firmware Notes

- `src/main.cpp` is the application entry point.
- `#include <Adafruit_TinyUSB.h>` is included to ensure PlatformIO/LDF links the framework TinyUSB stack cleanly for USB CDC serial.
- The sketch waits up to 5 seconds for USB serial host connection at startup, then continues and prints chip info.

## Common Issues & Troubleshooting

### `command 'arduino.showBoardManager' not found` in VS Code

This project is a **PlatformIO** project. That command comes from the Arduino VS Code extension, not PlatformIO. Use PlatformIO Build/Upload/Monitor instead of Arduino Board Manager.

### Upload fails / no port found

- Confirm USB cable supports data.
- Double-tap RESET to enter bootloader mode.
- Check detected devices:

```bash
export PATH="$HOME/.platformio/penv/bin:$PATH"
pio device list
```

### Serial monitor shows no output

- Confirm baud is `115200`.
- Close any other serial monitor using the same port (only one process can lock it).
- Single-tap RESET after monitor is open to see boot banner.
- Check port ownership:

```bash
lsof /dev/cu.usbmodem*
```

### Monitor connects to Bluetooth port

If no board serial port is detected, PlatformIO may fall back to another port. Ensure the XIAO is connected and enumerated as `/dev/cu.usbmodem*` (macOS), then rerun monitor.

### USB CDC not enumerating after flashing

- Make sure you flashed this project's PlatformIO firmware (not an incompatible Arduino/board config).
- Avoid duplicate TinyUSB library copies conflicting with the framework.
- Re-enter bootloader mode and flash again.

## Development Workflow

```bash
# Build
pio run

# Upload
pio run -t upload

# Serial monitor
pio device monitor -b 115200

# Clean build artifacts
pio run -t clean
```

## Base Check-in

This repository is intentionally a minimal, known-good starting point for Seeed XIAO nRF52840 Sense + PlatformIO + VS Code. Extend from here by adding sensors, BLE, HID, TinyUSB features, or application logic in `src/`.
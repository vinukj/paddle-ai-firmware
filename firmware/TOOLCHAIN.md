# Firmware Toolchain Record

> Phase 0 evidence log. Update this file when toolchain/package choices are validated.

## Current baseline (captured 2026-12-03)

- **Host OS:** macOS (darwin), workspace `/Users/vinayjagtap/Codes/paddle-device`
- **PlatformIO Core:** 6.2.0 (`~/.platformio/penv/bin/pio`)
- **Project config:** `platformio.ini`
- **Env:** `seeed_xiao_nrf52840_sense`
- **Platform:** `https://github.com/Seeed-Studio/platform-seeedboards.git` (floating git URL; **pin to commit/tag after Phase 0 validation**)
- **Board:** `seeed-xiao-afruitnrf52-nrf52840-sense` (Seeed platform package)
- **Framework:** Arduino (`framework-arduinoadafruitnrf52 @ 1.10101.0`)
- **Toolchain:** `toolchain-gccarmnoneeabi @ 1.70201.0 (7.2.1)`
- **SoftDevice:** S140 v7.3.0 (per board/framework config; verify during spike)
- **Upload:** `nrfutil` / adafruit-nrfutil
- **Monitor:** 115200, `monitor_rts=0`, `monitor_dtr=0`

## Libraries (current)

- `Adafruit TinyUSB Library` (framework-provided; avoid duplicate local/libdeps copies)
- `Seeed Arduino LSM6DS3 @ 2.0.8+sha.d128467` (added for IMU bring-up spike; validate on hardware)

## Open validation items

- [ ] Pin Seeed platform to exact commit/tag.
- [ ] Resolve board definition authority (`platformio.ini` package board vs `boards/seeed_xiao_nrf52840_sense_usb.json`).
- [ ] Verify LSM6DS3TR-C WHO_AM_I, I2C address, ODR/range, axis map, saturation behavior.
- [ ] Measure usable QSPI flash/FS bytes and power-loss recovery.
- [ ] Validate BLE coexistence with IMU/PDM/flash logging.
- [ ] Record clean-machine build/upload steps.
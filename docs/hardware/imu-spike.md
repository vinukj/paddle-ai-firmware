# IMU Spike — XIAO nRF52840 Sense (LSM6DS3TR-C)

**Date:** 2026-12-03  
**Status:** Phase 0 bring-up PASS (basic read path verified on hardware)  
**Firmware:** `src/main.cpp` (IMU probe), `platformio.ini` env `seeed_xiao_nrf52840_sense`  
**Library:** `Seeed Arduino LSM6DS3 @ 2.0.8+sha.d128467`

## What was validated

- PlatformIO build succeeded with Seeed LSM6DS3 library.
- Firmware flashed over nrfutil to connected XIAO nRF52840 Sense.
- USB CDC serial enumerated after flash (`/dev/cu.usbmodem1101`).
- IMU initialized successfully over I2C (`LSM6DS3(I2C_MODE, 0x6A)`, `begin() == 0`).
- Accel/gyro/temp readings streamed at ~20Hz over serial.

## Sample capture (resting board, excerpt)

Columns: `ms,count,ax(g),ay(g),az(g),gx(dps),gy(dps),gz(dps),tempC`

Observed at rest (board stationary on desk, approximate):
- `ax ~ -0.11 to -0.12 g`
- `ay ~  +0.28 to +0.31 g`
- `az ~  +1.00 to +1.02 g` (gravity-dominant axis)
- `gx/gy/gz ~ small bias/noise around 0 dps` (few dps, expected uncalibrated bias)
- `tempC ~ 27.4-27.7 C`

Motion response observed during capture (samples ~364-373): accel/gyro changed sharply, confirming sensor responds to movement.

## Not yet validated (Phase 0 remaining)

- [x] WHO_AM_I read/printed at boot and in periodic STATUS line: observed `whoami=0x6A` on hardware (matches LSM6DS3-C/TR-C expected value; verify against datasheet for exact variant).
- [ ] Record configured accel/gyro ODR and full-scale ranges from library defaults/config.
- [ ] Axis mapping test with physical +X/+Y/+Z racket orientations. Procedure drafted in `docs/hardware/axis-mapping.md`; physical mount validation pending.
- [ ] Saturation/clipping test with representative swings; log max abs/raw saturation flags.
- [ ] Stationary bias calibration (gyro bias, gravity baseline).
- [ ] Higher ODR benchmarking (104/208/416 Hz as feasible) with sample-loss measurement.
- [ ] Concurrency test with PDM/BLE/flash logging.

## ODR/range/config (current probe)

- **Serial print rate:** ~20Hz (`window_hz` in STATUS), controlled by 50ms delay in probe loop. This is **not** the IMU ODR.
- **IMU ODR/range readback:** probe now reads `CTRL1_XL`/`CTRL2_G` at boot and reports decoded accel/gyro ODR+FS in boot banner and STATUS (`accel_cfg`, `gyro_cfg`). Decode is best-effort; verify against LSM6DS3 datasheet and actual library configuration.
- **Saturation:** STATUS tracks `satA/satG` counters using **assumed** FS (`2g/245dps`) until actual FS readback is validated and thresholds are pinned.
- **Next:** configure explicit ODR/FS for swing capture (target >=400Hz evaluation), validate saturation against actual FS, and record register snapshots in evidence log.

## Risks/notes

- Library default ODR/range must be confirmed; do not assume suitable for swing capture until tested.
- Current probe uses 20Hz serial print for readability, not high-rate acquisition.
- Board was on desk, not mounted on racket; axis map is not yet calibrated to racket frame.
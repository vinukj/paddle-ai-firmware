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

- [x] Code added to read/print WHO_AM_I register at boot (`imu.readRegister(..., LSM6DS3_ACC_GYRO_WHO_AM_I_REG)`); boot banner capture missed during automated monitor attach, but IMU init + streaming reads confirmed on hardware. Re-capture on next physical debug session.
- [ ] Record configured accel/gyro ODR and full-scale ranges from library defaults/config.
- [ ] Axis mapping test with physical +X/+Y/+Z racket orientations.
- [ ] Saturation/clipping test with representative swings; log max abs/raw saturation flags.
- [ ] Stationary bias calibration (gyro bias, gravity baseline).
- [ ] Higher ODR benchmarking (104/208/416 Hz as feasible) with sample-loss measurement.
- [ ] Concurrency test with PDM/BLE/flash logging.

## Risks/notes

- Library default ODR/range must be confirmed; do not assume suitable for swing capture until tested.
- Current probe uses 20Hz serial print for readability, not high-rate acquisition.
- Board was on desk, not mounted on racket; axis map is not yet calibrated to racket frame.
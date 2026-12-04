# BLE Spike (Phase 0)

**Status:** DRAFT (partial hardware evidence)  
**Related:** `docs/paddle.md` §3, §6, §10.E, `docs/hardware/ble-gatt-stub.md`

## Goal

Validate BLE stack choice and coexistence on XIAO nRF52840 Sense before full GATT sync implementation.

## Draft spike firmware (repo)

- Source: `src/ble_spike.cpp` (DRAFT/TBD, Bluefruit advert + notify counter, no IMU/PDM/flash integration)
- PlatformIO env: `seeed_xiao_nrf52840_sense_ble_spike`
- Build: `export PATH="$HOME/.platformio/penv/bin:$PATH" && pio run -e seeed_xiao_nrf52840_sense_ble_spike`
- Flash: `pio run -e seeed_xiao_nrf52840_sense_ble_spike -t upload`
- Expected serial: `BOOT:BLE_SPIKE_BLUEFRUIT` / `ADV_STARTED name=PaddleBLESpike`

## Hardware evidence (2026-12-04, DRAFT)

- Board: XIAO nRF52840 Sense (`/dev/cu.usbmodem2101`), flashed via PlatformIO.
- Serial capture (post-upload boot): observed `BOOT:BLE_SPIKE_BLUEFRUIT` and `ADV_STARTED name=PaddleBLESpike`.
- Result: **PASS (basic Bluefruit boot + advertising start)**.

## Not validated yet

- Phone discovery/connection from nRF Connect or Bluefruit Connect.
- Notify/MTU behavior and throughput.
- Coexistence with IMU 416Hz sampling, PDM feature extraction, and QSPI writes.
- ArduinoBLE comparison on same board/core.
- Security/pairing decision (TBD).
- Background/reconnect/long-session behavior.

## Next steps

1. Confirm `PaddleBLESpike` visible/connectable in nRF Connect and observe notify counter.
2. Run coexistence test: BLE notify + IMU sampling + (later) QSPI writes.
3. Compare Bluefruit vs ArduinoBLE only if Bluefruit blocks required GATT control.
4. Promote selected stack into real paddle GATT service env.

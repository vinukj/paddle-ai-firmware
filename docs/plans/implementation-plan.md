# Paddle Implementation Plan

## Source of truth
- Product/spec: `docs/paddle.md`
- Current baseline firmware: `src/main.cpp`, `platformio.ini`
- Hardware: Seeed Studio XIAO nRF52840 Sense (LSM6DS3TR-C IMU, PDM mic, nRF52840 BLE)

## Phase 0 — Hardware/Toolchain Spike (first)
**Goal:** verify real board capabilities before building product features.

- [ ] Record exact toolchain: PlatformIO version, Seeed platform package/version/commit, framework version, board, FQBN equivalent, compiler, libs.
- [ ] Confirm IMU reads (LSM6DS3TR-C) over I2C: whoami/id, accel/gyro raw+scaled, sample rate, range, timestamps.
- [ ] Axis/orientation test: physical axis mapping relative to racket mount; document in protocol/calibration notes.
- [ ] Saturation test: capture representative swings, log accel/gyro clipping flags.
- [ ] PDM microphone test: init, sample timing, feature extraction only; verify no raw audio stored in normal mode.
- [ ] Flash/storage test: identify actual flash/FS, usable bytes, append journal, CRC, power-loss recovery.
- [ ] Concurrency test: IMU + optional PDM + event detection + flash append + BLE active.
- [ ] Battery/runtime measurement with intended cell/enclosure.
- [ ] Pin/freeze toolchain versions in repo.

## Phase 1 — Protocol & Deterministic Recorder
- [ ] Define versioned binary schema (explicit endianness, no C struct dumps).
- [ ] Session header/trailer, event record, CRC, flags, units/scales.
- [ ] Golden test vectors shared by firmware and Flutter/Dart.
- [ ] Candidate event detector (recall-biased), pre-trigger ring buffer.
- [ ] Compact feature extraction per event.
- [ ] Append-only journal, checkpoint, overflow/truncation behavior, power-loss recovery.

## Phase 2 — BLE Transfer & Flutter Shell
- [ ] Freeze GATT service/characteristics/protocol doc.
- [ ] Device info, session index, chunked transfer, resume cursor, commit ACK.
- [ ] Flutter app shell: BLE scan/connect, sync center, local DB, integrity verification.
- [ ] Idempotent resume, dedupe by `(device_id, session_id, event_sequence)`.
- [ ] Physical Android+iOS BLE qualification. See [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md).

## Phase 3 — Sensor Features & First Report
- [ ] Quality gates, denominators, confidence/coverage.
- [ ] Swing count/intensity/timing proxies, simple session report.
- [ ] Three-hour soak/field recording within storage budget.

## Phase 4 — Labeled Pilot & Phone Model
- [ ] Debug capture mode (explicit opt-in, short raw windows).
- [ ] One sport, broad classes, unknown/reject, user correction.
- [ ] Player-held-out evaluation; model card.

## Phase 5+ — Trends, Coach Tools, Optional GenAI, Expansion
- See `docs/paddle.md` phases 5-7.

## Repo layout target (per spec)
```text
firmware/   # can evolve from current root PlatformIO project
mobile/     # Flutter app
protocol/   # binary schema, BLE GATT, versioning, golden vectors
ml/         # feature defs, training/eval, model artifacts
testdata/   # synthetic/consented anonymized fixtures
docs/       # hardware notes, calibration, releases
```

## Immediate next actions
1. Keep current root PlatformIO baseline building/flashing (done).
2. Add IMU read proof on XIAO nRF52840 Sense using selected IMU library.
3. Define protocol v0 schema document + golden vectors.
4. Scaffold Flutter app in `mobile/` behind repository boundaries.
5. Add CI for firmware build and Dart protocol tests.

## Status snapshot (2026-12-03, DRAFT)

- **Phase 0:** XIAO nRF52840 Sense IMU bring-up verified on hardware (WHO_AM_I `0x6A`, CTRL1_XL/CTRL2_G readback `416Hz/16g/2000dps`, saturation thresholds reconciled). PDM/QSPI/BLE coexistence/power-loss spikes still pending. Toolchain captured in `firmware/TOOLCHAIN.md`.
- **Phase 1:** Draft protocol v0 schemas/goldens for candidate event + session header/trailer; C/Dart codec parity tests pass; CRC/scale/layout remain **TBD/NOT FINAL**. Draft RAM journal, flash-journal backend skeleton, session file framing, detector/recorder skeletons, and host cc tests added.
- **Phase 2:** Draft BLE GATT/service/index/transfer stubs and host smoke tests added; real stack selection (Adafruit Bluefruit vs ArduinoBLE) and physical Android/iOS qualification pending.
- **Flutter:** `mobile/` scaffolded with repository boundaries, mock sync transport/orchestrator, sync center, deterministic session report (pending validation, no ML claims), artifact persistence boundary, Drift/SQLite-ready stubs/docs; `flutter analyze` clean, 61 tests passing.
- **Not yet validated:** on-device ODR capture >=400Hz, PDM feature path, QSPI JEDEC/usable-bytes/power-loss, real BLE resume/ACK on phones, durable DB, model/training.

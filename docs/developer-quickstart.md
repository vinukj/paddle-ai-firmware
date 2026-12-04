# Developer Quickstart

Concise setup for building, flashing, and running tests in this repo. Grounded in current repo state; see linked docs for authoritative detail.

## Prerequisites

- **PlatformIO Core / VS Code PlatformIO IDE** for firmware build/upload (`platformio.ini`, env `seeed_xiao_nrf52840_sense`).
- **C compiler (`cc`)** for host C tests (`scripts/test_host_cc.sh`).
- **Python 3** for protocol golden/vector checks.
- **Flutter/Dart** for `mobile/` (scaffold currently targets Flutter 3.x / Dart `^3.13.5`; see `mobile/pubspec.yaml`).

## Firmware build & flash

From repo root:

```bash
# Build (default env: seeed_xiao_nrf52840_sense)
pio run

# Upload / flash (double-tap RESET for UF2 bootloader if needed)
pio run -t upload

# Serial monitor
pio device monitor -b 115200

# Clean
pio run -t clean
```

Notes:
- Board/platform config: [`platformio.ini`](../platformio.ini). Toolchain record: [`firmware/TOOLCHAIN.md`](../firmware/TOOLCHAIN.md).
- Seeed platform is currently a floating git URL in `platformio.ini`; pin after Phase 0 validation.
- For USB issues/boot details, see [`README.md`](../README.md).

## Host tests (C, no hardware)

Run from repo root:

```bash
./scripts/test_host_cc.sh
```

What it covers (current script):
- BLE service smoke test (`firmware/ble/ble_service_smoke_test.c`).
- Firmware host tests under `firmware/tests/` (detector, ring buffer, feature window, journal, session file, flash journal backend/mock QSPI, recorder/manager, BLE GATT/index/transfer/sync/e2e, reboot/recovery, multi-session/backpressure integration cases).
- Native protocol parity tests under `test/native/` (`candidate_event_v0`, `session_header_v0`, `session_trailer_v0`, `session_file_v0`) against draft golden fixtures.

The script compiles with `cc -std=c11 -Wall -Wextra -Wpedantic/-Werror -I.` and exits non-zero on failure.

## Protocol golden/vector checks (Python)

From repo root:

```bash
# Draft candidate event golden
python3 protocol/tests/test_candidate_event_v0.py

# Draft session header/trailer golden
python3 protocol/tests/test_session_header_trailer_v0.py

# Draft composed session-file golden
python3 protocol/tests/test_session_file_v0.py

# Optional generator check mode
python3 protocol/golden/generate_v0_candidate_event.py --check
python3 protocol/golden/generate_v0_session_header_trailer.py --check
python3 protocol/golden/generate_v0_session_file.py --check
```

Protocol artifacts are **draft/TBD until frozen**; CRC/digest/units/layout finalization is tracked in protocol docs.

## Flutter / mobile tests

From `mobile/`:

```bash
cd mobile
flutter pub get
flutter analyze
flutter test
```

Current mobile state is a scaffold with protocol decode, mock sync/orchestrator, deterministic session report, and local artifact boundaries; physical BLE, durable production DB, and ML runtime are not release-ready.

## Key docs

| Area | Doc |
|---|---|
| Product/spec source of truth | [`docs/paddle.md`](./paddle.md) |
| Implementation status/plan | [`docs/plans/implementation-plan.md`](./plans/implementation-plan.md) |
| Firmware toolchain | [`firmware/TOOLCHAIN.md`](../firmware/TOOLCHAIN.md) |
| Protocol contract | [`protocol/README.md`](../protocol/README.md), [`protocol/golden/README.md`](../protocol/golden/README.md) |
| Mobile scaffold | [`mobile/README.md`](../mobile/README.md), [`docs/plans/flutter-mvp-plan.md`](./plans/flutter-mvp-plan.md) |
| Hardware spikes/evidence | [`docs/hardware/`](./hardware/), [`docs/plans/phase0-hardware-test-matrix.md`](./plans/phase0-hardware-test-matrix.md) |
| BLE qualification | [`docs/hardware/ble-physical-qualification-checklist.md`](./hardware/ble-physical-qualification-checklist.md), [`docs/hardware/ble-gatt-stub.md`](./hardware/ble-gatt-stub.md) |
| Release/readiness | [`docs/plans/mvp-release-readiness-checklist.md`](./plans/mvp-release-readiness-checklist.md) |
| Current test matrix summary | [`docs/test-matrix-summary.md`](./test-matrix-summary.md) |
| MVP demo walkthrough | [`docs/mvp-demo-walkthrough.md`](./mvp-demo-walkthrough.md) |

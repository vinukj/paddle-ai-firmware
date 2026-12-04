# MVP Demo / Walkthrough (Draft)

Concise walkthrough for demonstrating the current draft system in this repo. This is a **draft demo path**, not a release or field-validation claim. Protocol v0 artifacts, BLE behavior, and mobile persistence remain draft/TBD unless explicitly frozen/validated.

## Scope

This walkthrough covers:

1. **Firmware probe** - current IMU probe firmware on XIAO nRF52840 Sense.
2. **Host tests** - host-side C and protocol checks with no hardware.
3. **Flutter debug BLE sync demo** - fake BLE sync flow against a draft session-file golden artifact.
4. **Session report / detail** - deterministic session screens backed by local repository boundaries.

## Grounding (current repo state)

| Area | Current state | Key files |
|---|---|---|
| Firmware probe | `src/main.cpp` is an IMU probe (LSM6DS3TR-C, I2C `0x6A`), not the integrated recorder pipeline. Prints chip info, WHO_AM_I/config, CSV samples, and periodic `STATUS`. | [`../src/main.cpp`](../src/main.cpp), [`../README.md`](../README.md), [`./hardware/imu-spike.md`](./hardware/imu-spike.md) |
| Host tests | `scripts/test_host_cc.sh` compiles/runs host C tests with `cc -std=c11 -Wall -Wextra -Wpedantic/-Werror -I.`. | [`../scripts/test_host_cc.sh`](../scripts/test_host_cc.sh), [`../test/native/README.md`](../test/native/README.md) |
| Flutter debug BLE sync demo | Debug-only screen using `FakeBleGattClient` + `BleGattTransportAdapter` + `SessionSyncOrchestrator` with draft `session-file-v0` golden bytes. No real BLE. | [`../mobile/lib/presentation/screens/debug_ble_sync_demo_screen.dart`](../mobile/lib/presentation/screens/debug_ble_sync_demo_screen.dart), [`../mobile/test/presentation/screens/debug_ble_sync_demo_screen_test.dart`](../mobile/test/presentation/screens/debug_ble_sync_demo_screen_test.dart) |
| Session report/detail | Deterministic screens from committed session/event/artifact repository data; parsed draft session-file summary when raw bytes exist; explicit no-ML/pending-validation labels. | [`../mobile/lib/presentation/screens/session_report_screen.dart`](../mobile/lib/presentation/screens/session_report_screen.dart), [`../mobile/lib/presentation/screens/session_detail_screen.dart`](../mobile/lib/presentation/screens/session_detail_screen.dart), [`../mobile/lib/presentation/screens/sync_center_screen.dart`](../mobile/lib/presentation/screens/sync_center_screen.dart) |

## Prerequisites

- **Firmware probe demo:** Seeed XIAO nRF52840 Sense, USB data cable, PlatformIO (`pio`).
- **Host tests:** C compiler (`cc`), Python 3 for optional protocol golden checks.
- **Flutter demo:** Flutter/Dart matching `mobile/pubspec.yaml` (scaffold currently targets Flutter 3.x / Dart `^3.13.5`), plus a simulator/device/emulator for `flutter run`.

## 1) Firmware probe demo (hardware)

Purpose: show the board boots and the current IMU probe emits readable serial output.

From repo root:

```bash
# Build
pio run

# Upload (double-tap RESET for UF2 bootloader if needed)
pio run -t upload

# Serial monitor
pio device monitor -b 115200
```

What to show:

- Boot banner / chip info from the baseline firmware path.
- IMU probe startup: `IMU probe starting...`, device/WHO_AM_I, and config readback (`CTRL1_XL`, `CTRL2_G`, derived thresholds).
- CSV sample lines and periodic `STATUS` lines with `ms,ax,ay,az,gx,gy,gz,tempC,sampleHz,window_hz,...`.

Notes / caveats:

- The current firmware entry is an **IMU probe**, not the integrated session recorder/BLE sync pipeline. `docs/plans/phase1-on-device-integration-runbook.md` calls this out explicitly.
- If monitor opens after boot, single-tap RESET to capture the startup banner.
- `monitor_rts = 0` / `monitor_dtr = 0` are set in `platformio.ini` to avoid control-line toggles.

## 2) Host tests demo (no hardware)

Purpose: show fast local validation of draft protocol/firmware logic without a board.

From repo root:

```bash
./scripts/test_host_cc.sh
```

What to show:

- Script compiles and runs BLE smoke, firmware host tests under `firmware/tests/`, and native protocol parity tests under `test/native/`.
- Final pass/fail exit code. The script exits non-zero on failure.

Optional protocol golden checks (not wired into `test_host_cc.sh`):

```bash
python3 protocol/tests/test_candidate_event_v0.py
python3 protocol/tests/test_session_header_trailer_v0.py
python3 protocol/tests/test_session_file_v0.py
python3 protocol/golden/generate_v0_candidate_event.py --check
python3 protocol/golden/generate_v0_session_header_trailer.py --check
python3 protocol/golden/generate_v0_session_file.py --check
```

Notes / caveats:

- Host tests validate logic/parity; they do **not** validate on-device timing, power, real BLE stack behavior, or physical Android/iOS interop.
- Protocol vectors are draft/TBD until schema/CRC/digest/units are frozen.

## 3) Flutter debug BLE sync demo (fake BLE)

Purpose: demonstrate the draft sync path end-to-end inside the mobile scaffold using a fake BLE client and draft golden artifact.

From repo root:

```bash
cd mobile
flutter pub get
flutter run
```

In the app:

1. Open **Paddle MVP Scaffold**.
2. Tap **DEBUG / DEMO: BLE Sync**.
3. Review the draft artifact metadata (source: `protocol/golden/session-file-v0-example.bin`, session UUID, chunk size).
4. Optionally enable **Use file-backed SyncArtifactRepository (temp dir)** to prove temp-dir persistence across a fresh repo instance.
5. Tap **Run debug BLE sync demo**.

What to show:

- Demo result reports final sync state (after commit + device ACK, the orchestrator reaches `synced` in this flow), chunk count, committed event count, and artifact byte length.
- GATT transfer/control ops shown by the demo (e.g. `requestChunk`, `chunkAck`, `commitAck`; delete is a separate post-sync action, not run by this screen).
- Draft parsed session-file summary: session UUID, header/trailer event counts/statuses, frame payload CRC placeholder flags, checkpoint summary.
- Clear **DEBUG / DEMO ONLY — NOT FOR PRODUCTION** banner and draft/TBD labels.

Notes / caveats:

- This screen uses `FakeBleGattClient`; it does **not** prove physical BLE discovery, MTU negotiation, iOS/Android permissions/background behavior, or real device sync.
- The debug screen uses its own in-memory/file-backed demo repos inside the screen; it is a self-contained demo, not the production sync wiring.

## 4) Session report / detail demo (local deterministic UI)

Purpose: show deterministic session inspection surfaces with explicit caveats and no ML claims.

### Path A: Sync Center seeded demo

From the app home:

1. Tap **Sync Center**.
2. Observe seeded demo sessions (`session-001` committed, `session-002` transferred in the default demo).
3. Tap **Sync session** on `session-002` to run the demo sync flow (mock transport + orchestrator wired by the screen when using default demo dependencies).
4. Tap **View details** or **View report**.

### What to show in Session Detail

- Committed session metadata (UUID, device, firmware/protocol/schema, sync/integrity state).
- Raw sync artifact presence/ref/byte length/digest/verified+committed timestamps.
- Parsed draft session-file summary when raw artifact bytes are available.
- Local artifact cleanup controls and safety messaging where applicable.
- Draft/no-ML labels.

### What to show in Session Report

- Pending-validation banner and explicit **No ML claims** label.
- Session summary, raw sync artifact card, parsed draft session-file summary (when bytes available).
- Deterministic counts (candidate events, CRC-OK/failed, quality-flagged, coverage denominator).
- Deterministic metrics with units/evidence/sample/denominator/version fields.
- Quality caveats and local export-prep dialog (no cloud upload).

Notes / caveats:

- Sync Center default demo uses in-memory repositories and mock transport seeded by the screen; it is useful for UI/state walkthroughs, not physical BLE qualification.
- Report/detail screens are deterministic and draft-aware; classification/model outputs are intentionally not presented as validated claims.

## Suggested 5-minute demo flow

1. **Host tests (30-60s):** run `./scripts/test_host_cc.sh` to establish local confidence.
2. **Firmware probe (1-2m, if hardware available):** flash and show serial IMU probe output.
3. **Flutter debug BLE sync demo (1-2m):** run the fake BLE demo and point out commit/ACK/result summary.
4. **Sync Center + report/detail (1-2m):** sync seeded session, open detail/report, highlight deterministic counts, caveats, and no-ML labeling.

## What this demo does NOT prove

- Physical Android/iOS BLE compatibility, MTU behavior, reconnect/resume under real radio conditions.
- On-device integrated recorder/session-file/BLE sync path on hardware.
- Power-loss/reboot recovery on target hardware.
- Frozen protocol v0 semantics (CRC/digest/units/layout finalization).
- Durable production mobile DB/migrations or production-grade sync wiring.
- ML/classification quality or field accuracy.

## Related docs

- [`developer-quickstart.md`](./developer-quickstart.md)
- [`test-matrix-summary.md`](./test-matrix-summary.md)
- [`plans/mvp-release-readiness-checklist.md`](./plans/mvp-release-readiness-checklist.md)
- [`hardware/ble-physical-qualification-checklist.md`](./hardware/ble-physical-qualification-checklist.md)
- [`plans/phase1-on-device-integration-runbook.md`](./plans/phase1-on-device-integration-runbook.md)

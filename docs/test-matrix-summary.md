# Current Test Matrix Summary

Short snapshot of automated and hardware validation coverage. This is a summary, not a release claim; detailed matrices/checklists remain authoritative.

## Automated tests (current)

| Area | Command / location | Current coverage | Status / gaps |
|---|---|---|---|
| Firmware host C tests | `./scripts/test_host_cc.sh` | BLE smoke; detector/ring buffer/feature window; journal/session file/flash journal backend + mock QSPI; recorder/manager; BLE GATT/index/transfer/notify/outbox/sync/e2e; reboot recovery; multi-session/selective transfer; session-file/journal integrations. | Runs on host via `cc`; not on-device timing/power/BLE-stack validation. |
| Native protocol parity (C) | `scripts/test_host_cc.sh` (`test/native/*.c`) | Candidate event, session header, session trailer, session file decode/encode/CRC-corruption checks against draft goldens. | Draft v0 vectors; CRC/digest/units/layout not frozen. |
| Protocol golden checks (Python) | `python3 protocol/tests/test_*.py`, `python3 protocol/golden/generate_v0_* --check` | Candidate event, session header/trailer, composed session file draft vectors/parity. | Not all Python checks are wired into `test_host_cc.sh`; run explicitly when touching protocol/goldens. |
| Flutter/mobile | `cd mobile && flutter analyze && flutter test` | Protocol decode, sync state/orchestrator, session report, repositories, screens/widgets, export/sync artifact tests (scaffold-level). | No physical Android/iOS BLE qualification, no durable production DB migration evidence, no ML runtime/model validation. |
| Firmware PlatformIO build | `pio run` | Build for `seeed_xiao_nrf52840_sense`. | Build success is not hardware validation; no `pio test -e native` configured yet. |

## Hardware / system validation matrices (current)

| Matrix | Doc | Current state | Key open evidence |
|---|---|---|---|
| Phase 0 hardware spikes | [`plans/phase0-hardware-test-matrix.md`](./plans/phase0-hardware-test-matrix.md) | Draft matrix; most rows `TBD`. | IMU rate/range/axis/saturation/timing, PDM feature timing/load/privacy, QSPI ID/usable bytes/power-loss/latency, BLE MTU/throughput/soak, power/runtime, coexistence/fault injection. |
| BLE physical qualification | [`hardware/ble-physical-qualification-checklist.md`](./hardware/ble-physical-qualification-checklist.md) | Draft checklist; physical evidence not captured. | Android/iOS discovery/connect, MTU/chunking, resume/interruption, integrity/corruption, commit/ACK/delete safety, security decision, background/coexistence. |
| Phase 1-2 on-device integration | [`plans/phase1-2-on-device-integration-checklist.md`](./plans/phase1-2-on-device-integration-checklist.md) | Checklist exists; on-device evidence pending. | Recorder -> session file -> flash journal -> BLE sync path on hardware, power-loss/reboot recovery, real phone sync. |
| MVP release readiness | [`plans/mvp-release-readiness-checklist.md`](./plans/mvp-release-readiness-checklist.md) | Draft, not release-ready. | Pinned toolchain/build evidence, frozen protocol, physical BLE qualification, durable mobile persistence, 3-hour soak/field/interruption matrix. |

## Grounding notes

- Repo has active host-side C and Flutter test coverage, plus draft protocol golden checks.
- Major gaps are hardware-backed evidence: real IMU/PDM/QSPI/BLE behavior, power-loss/recovery on device, physical Android+iOS sync, and field/soak validation.
- Treat protocol v0 artifacts as draft until schema/CRC/digest/units are frozen and cross-implementation vectors pass on finalized parameters.

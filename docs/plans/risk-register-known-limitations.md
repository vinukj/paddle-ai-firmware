# Risk Register / Known Limitations (DRAFT)

**Status:** DRAFT / living document  
**Date:** 2026-12-04  
**Scope:** Concise MVP risk register and known limitations for the Paddle sensor-to-report loop. Grounded in current repository state; see linked docs for detailed gates and evidence requirements.

## How to use

- Keep entries short, factual, and tied to evidence or missing evidence.
- Status: `OPEN`, `MITIGATED`, `BLOCKED`, `ACCEPTED-FOR-MVP`, `CLOSED`.
- Do not close an item without evidence (commit/date/device/test/log/doc).
- Product boundary: MVP is the local-first record → sync → deterministic report loop. ML classification, GenAI, cloud, raw-audio capture in normal mode, and medical/ball-outcome claims are out of scope unless explicitly validated.

## Current baseline (repo-grounded)

- **Firmware:** PlatformIO baseline builds; XIAO nRF52840 Sense IMU bring-up verified on hardware. PDM, QSPI, BLE coexistence, power-loss recovery, and runtime capacity are not hardware-validated. See [`implementation-plan.md`](./implementation-plan.md), [`../paddle.md`](../paddle.md).
- **Protocol/storage:** Draft v0 schemas/goldens and C/Dart parity tests exist; CRC params, units/scales, digest coverage, and final layouts remain draft/TBD. See [`../protocol/v0-freeze-checklist.md`](../protocol/v0-freeze-checklist.md).
- **BLE/sync:** Draft GATT/index/transfer stubs and host smoke tests exist; no physical Android/iOS qualification evidence. See [`../hardware/ble-gatt-stub.md`](../hardware/ble-gatt-stub.md), [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md).
- **Mobile:** Flutter scaffold in `mobile/` has repository boundaries, mock sync transport/orchestrator, deterministic session report, and artifact persistence boundary; `flutter analyze` and local tests pass at last snapshot. No physical BLE integration, no durable production DB migration evidence. See [`flutter-mvp-plan.md`](./flutter-mvp-plan.md), [`../../mobile/README.md`](../../mobile/README.md).
- **CI:** No committed GitHub Actions workflow before this draft; host C tests run via [`../../scripts/test_host_cc.sh`](../../scripts/test_host_cc.sh).

## Risk register

| ID | Area | Risk / limitation | Impact | Mitigation / next evidence | Status |
|---|---|---|---|---|---|
| R1 | Firmware sampling | IMU ODR/range/axis mapping/saturation not fully validated on representative swings. | Invalid features, misleading quality flags, missed/clipped events. | Capture bench/field evidence: WHO_AM_I/readback, axis map, selected ODR/ranges, saturation/clipping on swings. | OPEN |
| R2 | Storage | QSPI identity, usable bytes, erase/program timing, power-loss recovery, wear/reserve policy unproven. | Data loss/corruption, false capacity claims, unsafe overwrite behavior. | Run flash spike and fault-injection recovery; document geometry, reserve, truncation, never-overwrite-unsynced rule. | OPEN |
| R3 | Audio/PDM | PDM concurrency and feature-extraction cost not measured; normal-mode privacy boundary must remain enforced. | Sample loss, CPU/RAM pressure, accidental raw-audio capture/transmit. | Measure IMU+PDM+BLE+flash concurrency; keep raw audio opt-in debug-only and excluded from normal sync/logs. | OPEN |
| R4 | Protocol | Draft v0 CRC/digest/units/scales/flags/framing not frozen; compatibility claims are premature. | Firmware/mobile incompatibility, silent decode errors, unreproducible analyses. | Freeze protocol docs, finalize CRC/digest/semantics, pass C/Dart/Python golden vectors including corrupt/truncated/unknown-version cases. | OPEN |
| R5 | BLE sync | Real BLE stack behavior, MTU/throughput, reconnect/resume, pairing/security, and background behavior unqualified on physical Android/iOS. | Sync failure, data loss, duplicate/partial commits, poor UX, security gaps. | Execute physical qualification matrix; prove idempotent resume, chunk+session integrity, commit ACK before delete, actionable error states. | OPEN |
| R6 | Mobile persistence | Durable DB/migrations and restart/process-death behavior not validated; scaffold uses in-memory/mock boundaries. | Lost sessions/analyses/sync state, false committed UI, migration regressions. | Implement/select SQLite stack after spike; add migration, restart/process-death, and partial-commit tests on physical devices. | OPEN |
| R7 | Validation | No three-hour/high-rate soak, interruption matrix, or field false-candidate/missed-event evidence. | Capacity/detector/reliability claims unproven; release may fail in real use. | Run soak and interruption matrix with denominators; record overflow, sample-loss, battery/runtime, recovery outcomes. | OPEN |
| R8 | ML/claims | No labeled pilot, held-out-player evaluation, or calibrated model; classifier/runtime not selected. | Overstated accuracy, misleading coaching, user trust/safety risk. | Keep model experimental/withheld until labeled pilot + player-held-out eval + model card; expose unknown/low-confidence paths. | OPEN |
| R9 | CI/reproducibility | CI workflow is a draft skeleton; toolchains/dependencies are not fully pinned for release reproducibility. | Regressions slip through; "works locally" builds; unreproducible release artifacts. | Expand CI with pinned toolchains, caches, protocol parity checks as needed, physical-device/manual gates clearly separated. | OPEN |

## Known limitations (current)

- **Not release-ready:** Items in this register and the MVP readiness checklist are incomplete; no physical end-to-end release evidence.
- **Draft protocol:** Do not treat draft v0 schemas/goldens as a frozen compatibility contract.
- **Mock/simulated paths:** Mobile sync and some persistence paths are scaffold/mock boundaries until physical BLE and durable DB are integrated.
- **No validated ML:** No stroke-classification accuracy claim; deterministic/proxy metrics must be labeled with units, denominators, evidence class, and confidence/coverage.
- **No raw audio in normal mode:** Any debug/raw capture must be explicit opt-in, scoped, retained, and deletable; excluded from normal logs/sync/exports.
- **Local-first only:** Cloud upload/training/GenAI metric invention is out of MVP scope unless separately validated and consented.

## References

- [`../paddle.md`](../paddle.md)
- [`implementation-plan.md`](./implementation-plan.md)
- [`mvp-release-readiness-checklist.md`](./mvp-release-readiness-checklist.md)
- [`phase1-2-on-device-integration-checklist.md`](./phase1-2-on-device-integration-checklist.md)
- [`../protocol/v0-freeze-checklist.md`](../protocol/v0-freeze-checklist.md)
- [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md)
- [`flutter-mvp-plan.md`](./flutter-mvp-plan.md)

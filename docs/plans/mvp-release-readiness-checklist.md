# MVP Release / Readiness Checklist (DRAFT)

**Status:** DRAFT / NOT RELEASE-READY  
**Date:** 2026-12-04  
**Scope:** Concise MVP readiness gate for the Paddle sensor-to-report loop. This checklist is grounded in [`../paddle.md`](../paddle.md) and the current repository state; it does not replace the detailed phase/protocol/hardware checklists it links.

## How to use

- Mark an item `[x]` only with evidence: date, firmware/app commit, board/device, command/procedure, and result.
- Use status labels in notes where helpful: `TBD`, `BLOCKED`, `IN-PROGRESS`, `PASS`, `FAIL`.
- MVP means the usable local-first loop in `docs/paddle.md` §11 Phases 0-3/M0-M3: record candidate events, sync safely, and produce a deterministic session report. ML classification, GenAI, cloud, and non-MVP claims remain out of scope unless explicitly validated.

## Current repo baseline (2026-12-04)

- **Firmware/toolchain:** PlatformIO baseline builds; XIAO nRF52840 Sense IMU bring-up verified on hardware (WHO_AM_I `0x6A`, readback evidence in Phase 0 notes). PDM, QSPI, BLE coexistence, power-loss, and runtime capacity are not yet hardware-validated.
- **Protocol/storage:** Draft v0 candidate event/session header-trailer/session-file schemas and goldens exist; C/Dart codec parity tests pass for draft artifacts. CRC parameters, units/scales, digest coverage, and final layouts remain `TBD/NOT FROZEN`.
- **BLE:** Draft GATT/index/transfer stubs and host smoke tests exist. No physical Android/iOS qualification evidence captured.
- **Mobile:** `mobile/` scaffold exists with repository boundaries, mock sync transport/orchestrator, sync center, deterministic session report, and artifact persistence boundary; `flutter analyze` clean and local tests passing at last snapshot. No physical BLE sync, no durable production DB migration evidence, no ML model.
- **Not ready:** on-device ODR capture >=400Hz proof, PDM feature path, QSPI usable-bytes/power-loss, real BLE resume/ACK on phones, durable DB, field soak, held-out-player model validation.

## 1. Firmware readiness

- [ ] **Pinned toolchain/build:** Exact board SKU/revision, PlatformIO/core/framework/compiler/lib versions, and build flags recorded; clean-machine build reproduces firmware artifact. Source: `firmware/TOOLCHAIN.md`, `docs/paddle.md` §3, §10B.
- [ ] **IMU acquisition validated:** LSM6DS3TR-C identity, axis mapping, selected ODR/ranges, timestamps/data-ready behavior, and saturation/clipping flags verified on representative swings. Current state: bring-up verified; full rate/range/saturation/orientation evidence still required.
- [ ] **PDM boundary enforced:** If mic enabled, local feature extraction only; no raw audio stored/transmitted in normal mode. PDM init/timing/CPU-RAM impact measured during concurrent operation, or mic path explicitly disabled/documented for MVP.
- [ ] **Candidate recorder stable:** Detector/recorder emits versioned compact feature records with monotonic sequence/time, quality flags, and explicit incomplete/torn-record handling. No C struct dumps on wire/storage.
- [ ] **Storage/journal safe:** QSPI/flash geometry, usable bytes, append-only journal, checkpoint/recovery, overflow/truncation behavior, and power-loss recovery validated on hardware. Never overwrite unsynced committed sessions.
- [ ] **Concurrency/power measured:** IMU + optional PDM + detector + flash append + BLE run concurrently at selected config; sample-loss, current draw, battery/runtime, and thermal/sweat/mount constraints recorded.
- [ ] **Debug mode gated:** Raw/debug capture is explicit opt-in, narrowly scoped, separate from normal-session storage/sync, and excluded from normal logs/diagnostics.

## 2. Protocol / data-contract readiness

- [ ] **Schema versions frozen for MVP:** Header, candidate event, trailer/checkpoint, session-file framing, and BLE payload versions/endian/field offsets/units/scales explicitly documented. No "draft/TBD" fields in released compatibility claims.
- [ ] **CRC/digest finalized:** CRC algorithm/parameters/coverage and session digest/commit identity are frozen and documented; corruption cases fail safely and visibly.
- [ ] **Golden vectors pass across implementations:** C and Dart (and Python where used) pass identical golden vectors for valid records, framing, and corrupted/truncated/unknown-version cases.
- [ ] **Compatibility rules documented:** Unknown major versions fail safely; migration/backward-compatibility policy defined; original session bytes/digest retained for reprocessing.
- [ ] **Quality/flag semantics frozen:** Clipping, sample-gap, audio-unavailable, overflow, incomplete-session, calibration-invalid, and sync-state flags have explicit producer/consumer meaning.

## 3. BLE / sync readiness

- [ ] **GATT contract frozen:** Service/characteristic UUIDs, properties, MTU/chunk behavior, command/response payloads, status/error codes, resume cursor, and version negotiation documented. See `docs/hardware/ble-gatt-stub.md`.
- [ ] **Physical Android+iOS qualification:** Discovery/connect, MTU/throughput, resume/interruption, integrity/corruption, commit/ACK/delete safety, pairing/security decision, background behavior, coexistence/load, and overflow UX pass on physical devices. Evidence captured per [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md).
- [ ] **Loss-safe sync invariant:** Transfer is idempotent; dedupe key is frozen; phone verifies chunk + whole-session integrity before durable commit; device retains source until explicit commit ACK.
- [ ] **User-visible sync states:** UI/logs distinguish transferred, verified, committed, and deleted; errors are actionable and do not silently drop data.
- [ ] **Destructive actions protected:** Delete/reset/control commands require the decided pairing/auth/confirmation model; CRC is treated as corruption detection, not authentication.

## 4. Mobile app readiness

- [ ] **Physical-device app baseline:** Android and iOS builds run on physical devices with pinned Flutter/Dart/dependency versions; `flutter analyze` and tests pass in CI/local release workflow.
- [ ] **Durable local persistence:** Sessions, immutable candidate events, recomputable analyses, sync state, and user feedback persist across app restart/process death; partial commits do not appear committed.
- [ ] **Session report is deterministic and evidence-labeled:** Report recomputes from synced event data; metrics show units, denominators, evidence class (measured/proxy/model), confidence/coverage, and quality caveats. No steps/calories/ball-outcome/medical claims.
- [ ] **Sync UX complete for MVP:** Onboarding/setup, session status/glanceable state, sync center, session report, history/trends basics, correction flow, and privacy/data controls are usable without hidden developer steps.
- [ ] **Correction/analysis separation:** User corrections are stored separately from immutable device observations and model outputs; reprocessing preserves original bytes/digests and analysis versions.
- [ ] **Offline/local-first behavior:** Core record-sync-report flow works without cloud; any optional network/AI capability is disabled or clearly gated.

## 5. Privacy / security / data handling

- [ ] **Normal-mode privacy:** No raw audio in normal session files, BLE sync, app logs, crash reports, or exports. Microphone use is visible, consented, and disableable.
- [ ] **Data minimization:** Collect only fields needed for MVP; optional personal fields are consented and purpose-limited. No silent cloud upload/training use.
- [ ] **Local data controls:** User can export, delete phone copy, and delete device copy separately; deletion behavior is clear and verified.
- [ ] **Debug data controls:** Opt-in debug/raw captures have explicit consent, retention period, scope, access path, and deletion path; excluded from default diagnostics.
- [ ] **Input validation / safe failure:** BLE payloads, lengths, offsets, counts, file paths, and schema versions are bounds-checked before allocation/write; malformed data cannot corrupt committed sessions or trigger destructive actions.

## 6. Validation / release evidence

- [ ] **Automated checks green:** Firmware host tests, protocol golden/parity tests, mobile analyzer/tests, and any integration smoke tests pass on pinned revisions.
- [ ] **On-device integration gate:** Recorder -> session file -> flash journal -> BLE sync path passes host and on-device checks per [`phase1-2-on-device-integration-checklist.md`](./phase1-2-on-device-integration-checklist.md).
- [ ] **Three-hour/high-rate soak:** Representative long session at measured high candidate rate stays within safe storage budget; overflow, sample-loss accounting, battery/runtime, and recovery behavior recorded.
- [ ] **Interruption matrix:** Power loss, app kill/process death, BLE disconnect/reconnect, duplicate/corrupted chunks, device reset, phone disk full, and schema mismatch scenarios pass with no data loss or false commit.
- [ ] **Field test coverage:** Multiple players, handedness, racket types, mount variations, and intended sport/court-noise contexts evaluated; false-candidate/rejection/unknown rates recorded. No accuracy percentage published without held-out-player evidence.
- [ ] **Release artifact audit:** Firmware/app versions, protocol/schema compatibility, known limitations, and rollback/recovery steps included in release notes; user-facing claims match validated evidence.

## Known TBDs / blockers

| Area | TBD / blocker | Why it blocks MVP readiness | Evidence needed to close |
|---|---|---|---|
| Firmware | Final IMU ODR/range/saturation/axis mapping on representative swings | Incorrect sampling/range/mapping invalidates event features and quality flags | Bench logs, axis-mapping doc, saturation report |
| Firmware/storage | QSPI identity, usable bytes, erase/program behavior, power-loss recovery, wear/reserve policy | Cannot claim safe durable logging or 3-hour capacity | Flash spike report, fault-injection/recovery runs, capacity calculation |
| Firmware/PDM | PDM concurrency, feature extraction cost, and privacy boundary on device | Mic path may affect timing/privacy or must be explicitly disabled | Concurrent IMU+PDM+BLE+flash measurements; privacy audit |
| Protocol | Final CRC/digest parameters, units/scales, flag bits, framing, version negotiation | Draft vectors cannot be treated as compatibility contract | Frozen protocol docs + passing C/Dart/Python golden vectors |
| BLE | Real stack selection, physical MTU/throughput, pairing/security decision, background behavior | Host smoke tests do not prove phone interoperability or safe sync | Physical Android+iOS qualification matrix with logs/traces |
| Mobile | Durable DB implementation/migrations, physical BLE integration, real-device permission/background handling | Mock transport/scaffold is not release evidence | App builds on physical devices, restart/process-death tests, sync matrix |
| Validation | Three-hour soak, measured candidate-rate distribution, field false-candidate/missed-event rates | Capacity and detector claims are currently unmeasured | Soak/field reports with denominators and quality flags |
| Product claims | Held-out-player model metrics and confidence calibration | Model predictions must not be presented as validated truth | Labeled pilot dataset, player-held-out eval, model card; until then keep model experimental/withheld |

## References

- [`../paddle.md`](../paddle.md) — product/spec source of truth.
- [`implementation-plan.md`](./implementation-plan.md) — phase plan and status snapshot.
- [`phase1-2-on-device-integration-checklist.md`](./phase1-2-on-device-integration-checklist.md) — recorder/session-file/journal/BLE integration gates.
- [`../protocol/v0-freeze-checklist.md`](../protocol/v0-freeze-checklist.md) — protocol freeze gates.
- [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md) — physical BLE qualification matrix.
- [`../hardware/phase0-evidence-log-template.md`](../hardware/phase0-evidence-log-template.md) — evidence capture template.
- [`flutter-mvp-plan.md`](./flutter-mvp-plan.md) — mobile architecture and MVP milestones.
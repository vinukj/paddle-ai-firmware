# Phase 1/2 On-Device Integration Checklist (DRAFT)

**Status:** DRAFT / NOT FROZEN / NOT HARDWARE-VALIDATED  
**Date:** 2026-12-04  
**Scope:** On-device integration path: `recorder -> session_file -> flash journal -> BLE sync`  
**Source of truth:** [`docs/paddle.md`](../paddle.md). This checklist is a working integration view; it does not override protocol/schema/field definitions in `docs/paddle.md` or protocol docs.

## Purpose

Track the minimum integration work and test gates needed to move Phase 1/2 draft components from host-tested skeletons toward a bench-verifiable on-device pipeline. All items are DRAFT unless explicitly marked verified with evidence.

## Pipeline Map

| Stage | Current draft artifacts | Integration intent | Status |
|---|---|---|---|
| Recorder | `firmware/recorder/`, `firmware/detector/`, [`firmware-phase1-recorder-skeleton.md`](./firmware-phase1-recorder-skeleton.md), [`firmware-phase1-session-recorder-manager.md`](./firmware-phase1-session-recorder-manager.md) | Feed IMU samples, segment candidate windows, emit draft `candidate_event_v0` records with quality flags. | DRAFT, host-tested |
| Session file | `firmware/storage/session_file.*`, `firmware/protocol/session_*_v0.*`, [`session-file-v0-golden.md`](../protocol/session-file-v0-golden.md) | Frame header/events/checkpoints/trailer as append-only session bytes with explicit lengths/CRCs. | DRAFT, host/golden-tested |
| Flash journal | `firmware/storage/journal.*`, `firmware/storage/flash_journal_backend.*`, [`on-flash-journal-format.md`](../hardware/on-flash-journal-format.md), [`flash-spike.md`](../hardware/flash-spike.md) | Persist committed records on QSPI with append-only, checkpoint, recovery, overflow-safe behavior. | DRAFT, RAM/mock-flash tested; hardware TBD |
| BLE sync | `firmware/ble/`, [`ble-gatt-stub.md`](../hardware/ble-gatt-stub.md), `docs/paddle.md` §6 | Expose session index and resumable, integrity-checked chunk transfer; delete only after phone commit ACK. | DRAFT stub, host smoke-tested |

## Cross-Cutting Prerequisites / TBD

- [ ] **Phase 0 evidence gates unresolved:** pin toolchain/board definition, validate IMU ODR/range/saturation/axis map, PDM coexistence, QSPI geometry/usable bytes, BLE stack/concurrency, power budget. Evidence in `firmware/TOOLCHAIN.md` and `docs/hardware/*`.
- [ ] **Protocol not frozen:** schema versions, byte layout, units/scales, CRC parameters/coverage, digest, framing, GATT UUIDs/payloads, error codes, version negotiation are TBD. Track in [`v0-freeze-checklist.md`](../protocol/v0-freeze-checklist.md).
- [ ] **No raw audio in normal mode:** normal path stores/transmits derived features only; debug capture is explicit opt-in and separate. TBD enforcement audit on device/log/BLE paths.
- [ ] **No overwrite of committed unsynced data:** flash/journal/BLE delete rules must enforce this invariant. TBD on real flash and real sync.
- [ ] **Time/base units:** monotonic timestamps, wrap policy, sample-rate config, and unit scaling are TBD pending Phase 0 measurements.

## Stage Checklist & Test Gates

### 1. Recorder -> Session File

**Goal:** A candidate event produced by the recorder can be appended as a valid draft session-file event record.

- [ ] Define/confirm draft recorder output contract: `candidate_event_v0` fields, quality flags, sequence/time rules, placeholder/sentinel behavior for unimplemented features.
- [ ] Confirm `session_file` accepts only valid framed records and preserves append-only ordering/counts.
- [ ] Validate detector/recorder configuration is explicit; reject invalid/unverified zero-threshold configs.
- [ ] Add/maintain host test: recorder feeds synthetic samples -> candidate ready -> feature placeholder/defaults -> `session_file_append_event` succeeds.
- [ ] Add/maintain host test: session start writes header, events append, checkpoint/trailer written with consistent counts/sequences.
- [ ] Add/maintain golden-vector parity: C encode/decode and Dart/Python checks for session-file v0 example.

**Test gates (minimum):**
- [ ] `test_recorder` host cc suite passes.
- [ ] `test_session_recorder_manager` host cc suite passes.
- [ ] `test_session_file_v0` / session-file golden check passes in C and Python/Dart as available.
- [ ] Negative cases: invalid config rejected; bad CRC/framing rejected; incomplete/torn tail does not look committed.

**TBD:** validated feature extraction, final quality-flag bits, real IMU timing/ODR, saturation/clipping thresholds, axis mapping/calibration IDs.

### 2. Session File -> Flash Journal

**Goal:** Committed session-file bytes/records survive power loss and are recoverable without corrupting previously committed data.

- [ ] Select authoritative persistence boundary: raw flash region vs filesystem-backed file; document decision after flash spike. **TBD.**
- [ ] Map session-file frames/records to flash-journal framing/checkpoint semantics; avoid duplicated incompatible formats.
- [ ] Implement/validate erase/program/write-align constraints from measured QSPI geometry.
- [ ] Implement/validate recovery scan: accept last good committed boundary; discard/treat torn tail as incomplete; never trust corrupt uncommitted tail.
- [ ] Implement/validate overflow behavior: compute max safe events from measured `usable_session_bytes - reserve`; stop safely; persist overflow/truncation flag if possible; never overwrite unsynced committed data.
- [ ] Define retention/delete authorization: device delete allowed only after phone verified+committed+ACK or explicit user-authorized retention policy. **TBD.**

**Test gates (minimum):**
- [ ] RAM journal / flash-journal backend host tests pass with mock flash.
- [ ] Power-loss fault injection matrix passes on hardware: during header, event payload, frame CRC, checkpoint, trailer/final commit.
- [ ] Recovery is idempotent: repeated boot/scan yields same committed state.
- [ ] Overflow test: when full, append fails safely; prior committed sessions readable; no wrap-overwrite.
- [ ] Capacity test: measured event-rate distribution and usable-byte calculation recorded; >=15-20% reserve enforced. **TBD values.**

**TBD:** QSPI JEDEC/capacity/erase/program geometry, CRC/digest finalization, checkpoint frequency/durability barrier, wear policy, multi-session layout/GC.

### 3. Flash Journal -> BLE Sync

**Goal:** Phone can discover sessions, resume interrupted transfers, verify integrity, commit locally, then ACK/delete safely.

- [ ] Freeze draft GATT contract: service/characteristics UUIDs, properties, MTU behavior, chunk/request/response encoding, status/error codes. **TBD.**
- [ ] Bind session index to committed journal/session metadata: session ID, counts, byte length, digest, completion/overflow/sync state.
- [ ] Implement chunk source over immutable committed readable range (`buf[0..committed_pos)` or journal-backed equivalent); validate all offsets/lengths/counts before copy.
- [ ] Implement idempotent resume cursor by `(device_id, session_id, event_sequence)` or frozen equivalent. **TBD exact key/cursor.**
- [ ] Implement commit ACK gate: device marks synced/deletable only after explicit phone commit ACK; delete command is bounds/auth-checked. **TBD auth/pairing.**
- [ ] Ensure BLE callbacks/poll are non-blocking and do not stall IMU sampling, detector, or flash commits.

**Test gates (minimum):**
- [ ] `test_ble_gatt_session_index`, `test_ble_transfer_control`, `test_ble_transfer_chunk_source`, `test_ble_notify_mtu_outbox`, `test_ble_sync_e2e` host cc suites pass.
- [ ] End-to-end host smoke: attach source -> request/build chunk -> notify/outbox/poll drain -> chunk ACK -> commit ACK -> delete guard.
- [ ] Negative/bounds cases: out-of-range cursor, oversize length, malformed request, CRC mismatch, disconnected notify/backpressure, delete before commit ACK all fail safely.
- [ ] Physical Android+iOS qualification: advertise/connect, MTU negotiation, full session sync, resume after disconnect/app death, duplicate chunk, corrupted chunk, schema mismatch, low battery/busy status. See [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md). **TBD hardware.**

**TBD:** selected BLE stack, real MTU/throughput, auth/pairing for destructive commands, background/reconnect behavior, digest coverage over transferred bytes.

## End-to-End Integration Gates (Phase 1/2 Exit)

- [ ] **Host pipeline gate:** synthetic IMU samples produce committed session-file/journal bytes that can be served through BLE stub transfer and decoded/verified by host tests/golden vectors.
- [ ] **On-device recorder gate:** IMU + recorder + session_file + flash journal run concurrently at selected config without unacceptable sample loss or storage corruption. Measured, not assumed.
- [ ] **Power-loss gate:** induced resets/power pulls during recording and checkpointing preserve previously committed data; recovery status is explicit.
- [ ] **Sync safety gate:** physical phone sync verifies CRC/count/digest before commit; device retains source until commit ACK; no silent overwrite/delete of unsynced data.
- [ ] **Field soak gate:** representative session length/rate (including 3-hour/high-candidate target from `docs/paddle.md`) stays within measured safe storage budget with overflow/truncation flags visible. **TBD measured rates/capacity.**
- [ ] **Privacy gate:** normal mode emits no raw audio in flash, BLE transfer, logs, or diagnostics; debug capture remains opt-in and scoped.

## Evidence / Artifacts to Capture

- [ ] Update `firmware/TOOLCHAIN.md` with pinned build/test environment used for evidence.
- [ ] Add spike/report notes under `docs/hardware/` for any new on-device measurements.
- [ ] Record golden vector/protocol compatibility decisions in `protocol/` and [`v0-freeze-checklist.md`](../protocol/v0-freeze-checklist.md).
- [ ] For each checked gate, record date, board/SKU/revision, firmware commit, test command/procedure, observed result, and unresolved TBDs.

## References

- [`docs/paddle.md`](../paddle.md) — product/spec source of truth, especially §4-§6, §10, §11.
- [`docs/plans/implementation-plan.md`](./implementation-plan.md) — phase status snapshot.
- [`docs/plans/firmware-phase0-1-plan.md`](./firmware-phase0-1-plan.md) — Phase 0/1 execution plan.
- [`docs/plans/firmware-phase1-recorder-skeleton.md`](./firmware-phase1-recorder-skeleton.md)
- [`docs/plans/firmware-phase1-session-recorder-manager.md`](./firmware-phase1-session-recorder-manager.md)
- [`docs/hardware/on-flash-journal-format.md`](../hardware/on-flash-journal-format.md)
- [`docs/hardware/ble-gatt-stub.md`](../hardware/ble-gatt-stub.md)
- [`docs/hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md)
- [`docs/protocol/session-file-v0-golden.md`](../protocol/session-file-v0-golden.md)
- [`docs/protocol/v0-freeze-checklist.md`](../protocol/v0-freeze-checklist.md)

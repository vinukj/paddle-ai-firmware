# BLE Physical Qualification Checklist (Android/iOS)

**Status:** DRAFT — working checklist; no physical qualification evidence captured yet  
**Date:** 2026-12-04  
**Scope:** Phase 0/2 BLE physical qualification for the XIAO nRF52840 Sense session-sync path. Normal mode sync only (compact session bytes/event records; no raw audio).  
**References:** [`../paddle.md`](../paddle.md) §6 (BLE protocol and loss-safe sync), §10.D (release/field-test checklist), §11 Phase 2; [`ble-gatt-stub.md`](./ble-gatt-stub.md); [`../plans/phase0-hardware-test-matrix.md`](../plans/phase0-hardware-test-matrix.md) BLE rows; [`../plans/phase1-2-on-device-integration-checklist.md`](../plans/phase1-2-on-device-integration-checklist.md).

## Rules

- Qualify on **physical Android and iOS devices**; emulator/simulator BLE is not acceptance evidence.
- Record exact evidence for every PASS: device model/OS, app build/commit, firmware commit, board SKU/revision, BLE stack/lib versions, logs/screenshots/traces.
- Status: `TBD` | `BLOCKED` | `IN-PROGRESS` | `PASS` | `FAIL`.
- Do not mark PASS if behavior is only partially observed or relies on unpinned toolchain/protocol fields.

## Qualification Matrix

| ID | Area | Procedure (Android + iOS unless noted) | Acceptance gate | Evidence | Status |
|---|---|---|---|---|---|
| BLE-PQ-01 | Discovery/connect baseline | Advertise, scan, connect, discover GATT, read device info/session index, disconnect, reconnect. Repeat cold boot/reflash and app restart. | Stable discovery/connect/reconnect on target OS versions; no main-loop stall; device info/protocol/schema versions visible. | Phone logs/screenshots, firmware serial log | TBD |
| BLE-PQ-02 | MTU/throughput | Negotiate MTU; transfer representative session payloads at small/default/max safe chunk sizes. Record effective MTU, ATT payload, chunk count, bytes/s, latency, retries, CPU/RAM symptoms. | Effective MTU/chunk limits measured and enforced by bounds checks; throughput/latency recorded for Phase 2 sync sizing; no corruption or buffer overrun at max negotiated chunk. | BLE trace, timing log, app/firmware counters | TBD |
| BLE-PQ-03 | Resume/interruption | Interrupt transfer at every boundary: radio drop, airplane mode, walk out of range, app background/kill, phone reboot, device reset/power pull, user cancel/pause. Resume from cursor. | Resume is idempotent; phone requests first missing chunk/record; duplicates deduped by `(device_id, session_id, event_sequence)` or frozen equivalent; no data loss or duplicate committed events. | Transfer logs, DB/event-count diff, trace | TBD |
| BLE-PQ-04 | Integrity/corruption | Inject/observe bad chunk CRC, bad record CRC, truncated chunk, duplicate chunk, out-of-range cursor/offset, malformed length/count, schema mismatch. | Invalid data rejected before commit; retries bounded; session not marked committed/deleted; UI distinguishes transferred/verified/committed/deleted. | Negative-test log, UI screenshots | TBD |
| BLE-PQ-05 | Commit/ACK/delete safety | Complete transfer, verify whole-session digest/count/CRC, commit to phone local store transaction, send phone ACK, then request device delete. Also test ACK loss and delete-before-commit. | Device retains source until explicit phone commit ACK; delete before verified commit is refused/fails safe; no silent overwrite of unsynced committed sessions. | App DB audit, device journal state, logs | TBD |
| BLE-PQ-06 | Pairing/security (TBD) | Evaluate OS pairing/bonding, encrypted link, unauthenticated access to destructive/control characteristics, and key recovery/provisioning implications. **Do not finalize security claims before threat model/protocol decision.** | Security decision documented: pairing/bonding required or explicitly deferred with rationale; destructive delete/control commands protected per decision; CRC treated as corruption detection only, not authentication. | Threat-model note, protocol decision, test log | TBD |
| BLE-PQ-07 | Background behavior | Test screen lock, app background, app termination, OS Bluetooth restrictions, reconnect after foreground return, and long transfer while phone is idle. Compare Android/iOS behavior. | Foreground sync behavior documented and reliable; background limitations explicitly captured per OS/version; no silent data loss; user-visible resume/retry path exists. If background transfer unsupported/fragile, MVP UX requires foreground sync. | OS-specific test matrix, logs, screenshots | TBD |
| BLE-PQ-08 | Coexistence/load | Run BLE sync while IMU acquisition, candidate detection, flash journal append/checkpoint, and optional PDM feature path (if enabled) are active. | BLE callbacks/poll do not stall IMU sampling or journal commits beyond measured acceptable limits; no unacceptable sample loss, journal corruption, or BLE deadlock. | Timing counters, soak log, power/current notes | TBD |
| BLE-PQ-09 | Capacity/overflow UX | Sync when device near/full, session incomplete/overflow flagged, low battery, and phone storage low/full. | Overflow/truncation/incomplete flags surfaced; transfer stops safely; phone handles disk-full without false commit; device keeps committed unsynced data. | UI screenshots, error/status logs | TBD |

## Required Coverage Checklist

- [ ] **Resume/interruption:** disconnect/reconnect, app kill/restart, device reset, partial chunk boundary, duplicate/corrupted chunk, idempotent resume cursor.
- [ ] **MTU/throughput:** negotiated MTU, effective payload, chunk sizing bounds, bytes/s, latency, retry rate, soak under representative session size.
- [ ] **Pairing/security TBD:** pairing/bonding decision, control-characteristic protection, destructive delete authorization, CRC-not-authentication note, key provisioning/recovery TBD.
- [ ] **Background behavior:** screen lock, background/foreground transitions, app termination, OS-specific reconnect limits, foreground-sync UX fallback.
- [ ] **Acceptance gates:** every row has pass/fail criteria, evidence, and explicit status; no PASS without physical Android+iOS evidence.

## Acceptance Gates (Exit)

Phase 2 BLE physical qualification is **PASS** only when:

1. BLE-PQ-01 through BLE-PQ-05 pass on at least one supported physical Android device and one supported physical iOS device, with pinned builds and captured evidence.
2. BLE-PQ-06 has a documented security decision (implemented or explicitly deferred TBD with risk/UX impact); no destructive action is exposed without the decided protection.
3. BLE-PQ-07 documents platform-specific background behavior; MVP sync UX matches observed OS limits (foreground-only if required).
4. BLE-PQ-08/09 show no data loss, no silent overwrite, no false commit, and no unacceptable acquisition/journal impact under measured load.
5. All failures/blockers have issue links, owner/TBD, and retest plan.

## Evidence Package

- [ ] Add per-run entries to [`phase0-evidence-log-template.md`](./phase0-evidence-log-template.md) or equivalent BLE spike log.
- [ ] Store BLE traces, app logs, firmware serial logs, screenshots, and timing/counter exports.
- [ ] Update [`../plans/phase0-hardware-test-matrix.md`](../plans/phase0-hardware-test-matrix.md) BLE rows with measured results.
- [ ] Update [`ble-gatt-stub.md`](./ble-gatt-stub.md) future hardware checks/TBDs with selected stack and protocol decisions.
- [ ] Record protocol-impacting decisions in `protocol/` docs before freezing GATT/schema fields.

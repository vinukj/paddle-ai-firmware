# Protocol v0 Freeze Checklist (DRAFT)

**Status:** DRAFT / NOT FROZEN  
**Related:** `docs/paddle.md` §5,6, `protocol/schema/v0.md`, `docs/hardware/on-flash-journal-format.md`

## Purpose

Checklist for freezing protocol/schema/CRC/units before claiming compatibility across firmware, mobile, and tools.

## Must freeze before v0 compatibility claims

- [ ] **Magic/version bytes:** header magic, schema version, protocol version semantics, backward/forward rules.
- [ ] **Byte order & alignment:** all multi-byte fields little-endian; no implicit struct padding in wire format.
- [ ] **Session header layout:** exact offsets/sizes for all fields; UUID encoding; string encoding/padding; reserved bytes zeroing.
- [ ] **Candidate event layout:** 64B field offsets; units/scales for gyro/accel/rms/jerk/attitude/audio; quality flags bits.
- [ ] **Session trailer/checkpoint layout:** digest field, final counts, sequence range, status flags, checkpoint index/offset.
- [ ] **CRC parameters:** algorithm (CRC-16/CCITT-FALSE? CRC-32?), polynomial, init, xorout, refin/refout, coverage ranges, field ordering, what bytes are zeroed during digest calc.
- [ ] **Session digest/CRC32:** algorithm/coverage/finalization; whether covers header+events+trailer or specific ranges.
- [ ] **Framing:** session file/journal frame type IDs, payload_len/seq_or_id semantics, frame CRC coverage, commit/checkpoint boundaries.
- [ ] **GATT protocol:** service/characteristic UUIDs, properties, MTU behavior, chunk command/request/response format, status/error codes, resume cursor semantics, commit ACK/delete gating.
- [ ] **Version negotiation:** device advertises supported versions; app rejects/handles unknown major versions safely.
- [ ] **Golden vectors:** C/Dart/Python parity for header, event, trailer, session-file, GATT payloads; corrupted-case vectors.

## Validation gates

- [ ] Golden vectors pass in C (host + firmware target build where applicable), Dart, Python.
- [ ] On-device recorded session decodes on mobile without ad-hoc patching.
- [ ] Resume/replay/idempotent dedupe verified across disconnects.
- [ ] CRC corruption is detected and surfaced as integrity failure.
- [ ] Unknown/unsupported versions fail safely with explicit user-visible state.

## Current draft status

- Candidate event/header/trailer/session-file goldens exist but are **DRAFT/NOT FINAL**.
- CRC-16/CCITT-FALSE and CRC-32/ISO-HDLC are **placeholder** uses only.
- Scales/units for physical quantities are **TBD** pending Phase 0 measurements.

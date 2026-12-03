# On-Flash Journal Format (Draft)

> **Status: DRAFT / TBD — NOT FROZEN, NOT VERIFIED ON HARDWARE.**  
> This document proposes an on-flash record framing format for Phase 0/1 durable
> event journaling. All field layouts, CRC parameters, checkpoint semantics,
> erase/program policies, and recovery behavior are **TBD** until validated on
> the actual XIAO nRF52840 Sense QSPI flash path and reviewed against the frozen
> protocol. Do not treat this as a stable ABI.

## 1. Purpose and scope

This document defines a **draft** append-only on-flash journal format for
candidate event records stored on the onboard QSPI flash of the Seeed Studio
XIAO nRF52840 Sense. It is aligned with the storage requirements in
`docs/paddle.md` §5 and the Phase 0 flash qualification plan in
`docs/hardware/flash-spike.md`.

Goals:

- **Append-only journal**: committed records are immutable; new records are
  appended at a write cursor.
- **Versioned framing**: every persisted structure carries an explicit schema/
  format version so future decoders can migrate or reject unknown formats.
- **CRC and checkpoint placeholders**: records and checkpoints include integrity
  fields; exact CRC algorithm/parameters are **TBD** (current code uses draft
  placeholders).
- **Power-loss recovery**: boot/reinit scans the journal, restores the last good
  committed state, and never trusts an incomplete/corrupt tail.
- **Never overwrite committed unsynced data**: committed session/event bytes that
  have not been confirmed synced by the phone must not be erased, overwritten,
  or reused. Overflow must stop safely.

Non-goals (this draft):

- Final BLE sync wire format (see `docs/paddle.md` §6).
- Final CRC polynomial/seed/reflection/bit-order (TBD).
- Wear leveling, compaction, or filesystem selection (TBD after flash spike).
- Encryption/authentication (TBD; CRC is not authentication).

## 2. Source requirements (paddle.md §5 alignment)

This draft is constrained by `docs/paddle.md` §5:

| Requirement | Draft response | Status |
|---|---|---|
| Append-only, versioned record | Framed records with version fields; append at write cursor only. | DRAFT |
| CRC/checkpoint | Per-record CRC placeholder + periodic checkpoint frame with CRC placeholder. | DRAFT/TBD |
| Recovery | Linear scan on init; accept last good checkpoint/records; truncate/discard corrupt tail. | DRAFT/TBD |
| Never overwrite committed unsynced data | Committed region is immutable; format/delete only by explicit authorized path after sync/retention policy. | DRAFT |
| Overflow: stop safely, set flag, never corrupt committed sessions | Return FULL/overflow; persist overflow flag when possible; no wrap-overwrite. | DRAFT |
| No native struct dumps | Explicit byte offsets, fixed endianness (little-endian), versioned units. | DRAFT |
| Session header/trailer/checkpoint metadata | Session header, event records, checkpoint records, session trailer proposed. | DRAFT/TBD |

## 3. Flash/storage assumptions (TBD)

These assumptions must be validated by the Phase 0 flash spike
(`docs/hardware/flash-spike.md`):

- **Device**: onboard QSPI NOR flash on XIAO nRF52840 Sense. Exact JEDEC ID,
  raw capacity, and geometry are **TBD**.
- **Erase-before-program**: NOR flash typically requires sector erase before
  programming bytes from `0xFF` to arbitrary values. The journal layout must
  respect erase unit boundaries.
- **Program granularity/alignment**: page/program size and alignment are **TBD**.
- **Endurance**: flash endurance and wear policy are **TBD**; append-only
  journaling should avoid rewrite hotspots where possible.
- **Usable bytes**: `usable_session_bytes` must be measured on the actual
  firmware image and reduced by >=15-20% safety margin before computing max
  event count (`docs/paddle.md` §5).

## 4. Journal layout (draft)

The journal occupies a dedicated flash region. Region base address, size, erase
unit, and alignment come from `paddle_flash_journal_config_t` / measured QSPI
info (**TBD**).

```text
+---------------------------+  region_addr
| Journal Region Header     |  fixed-size, versioned (TBD size)
+---------------------------+
| Session Header Record     |  versioned, CRC (TBD)
+---------------------------+
| Event/Checkpoint Records  |  append-only, framed, CRC
| ...                       |
+---------------------------+
| Session Trailer / Final   |  optional/final checkpoint (TBD)
+---------------------------+  region_addr + region_size_bytes
```

### 4.1 Region header (TBD)

A region header identifies the journal format and enables fast sanity checks.

| Offset | Bytes | Field | Encoding | Notes |
|---:|---:|---|---|---|
| 0 | 4 | magic | ASCII `"PDLJ"` | DRAFT; distinguishes empty/foreign region |
| 4 | 2 | format_version | u16 LE | Journal framing version, not event schema version |
| 6 | 2 | header_len | u16 LE | Allows forward-compatible extension |
| 8 | 4 | region_size_bytes | u32 LE | Configured/observed region size |
| 12 | 4 | erase_unit_bytes | u32 LE | Measured geometry |
| 16 | 4 | write_align_bytes | u32 LE | Measured geometry |
| 20 | 2 | flags | u16 LE | Reserved/TBD |
| 22 | 2 | header_crc | u16 LE | CRC placeholder (**TBD params**) |

All offsets/sizes are **DRAFT/TBD**. If the header is missing/invalid, recovery
treats the region as unformatted/corrupt per provisioning policy (TBD; do not
silently overwrite committed data).

## 5. Framed record envelope (draft)

Every append uses an explicit frame envelope. This is intentionally similar to
the existing RAM journal draft in `firmware/storage/journal.c`, but flash
constraints (erase, alignment, torn writes) require additional rules.

### 5.1 Generic frame

| Offset | Bytes | Field | Encoding | Notes |
|---:|---:|---|---|---|
| 0 | 2 | frame_type | u16 LE | See §5.2 |
| 2 | 2 | payload_len | u16 LE | Bytes in payload; max TBD |
| 4 | 4 | sequence_or_id | u32 LE | Event sequence or record ID; semantics by type |
| 8 | N | payload | bytes | Versioned payload |
| 8+N | 2 | payload_crc | u16 LE | CRC placeholder over payload (**TBD**) |
| 10+N | 2 | frame_crc | u16 LE | CRC placeholder over header+payload (**TBD**) |

**DRAFT/TBD:** The existing RAM journal uses `[u16 len][payload][u16 crc]`
with checkpoint magic `CP`. The flash format may keep a compatible logical model
but should include explicit `frame_type` and versioning. Exact envelope is TBD.

### 5.2 Frame types (draft)

| Value | Name | Purpose |
|---:|---|---|
| `0x0001` | SESSION_HEADER | Session metadata, schema/profile versions, scales, calibration, capability flags. |
| `0x0002` | EVENT_RECORD | Encoded candidate event record (e.g. `candidate_event_v0`, 64 bytes). |
| `0x0003` | CHECKPOINT | Commit boundary / durable progress marker. |
| `0x0004` | SESSION_TRAILER | Final session digest/count/completion status. |
| `0xFFFF` | ERASED/INVALID | Unprogrammed flash (all 0xFF) is not a valid frame. |

Values are **DRAFT/TBD**.

## 6. Checkpoint semantics (draft/TBD)

Checkpoints make append progress durable and define the recovery boundary.

Draft checkpoint payload:

| Offset | Bytes | Field | Encoding | Notes |
|---:|---:|---|---|---|
| 0 | 1 | checkpoint_version | u8 | DRAFT |
| 1 | 1 | flags | u8 | complete/overflow/truncated TBD |
| 2 | 4 | committed_event_count | u32 LE | Count of committed event records |
| 6 | 4 | next_sequence | u32 LE | Next event sequence |
| 10 | 4 | committed_write_pos | u32 LE | Region-relative byte offset of commit boundary |
| 14 | 4 | session_digest_partial | u32 LE | Placeholder/TBD; final digest may be in trailer |

**Commit rule (DRAFT):** bytes before `committed_write_pos` are immutable
committed journal data. Bytes after it may be an uncommitted/torn tail and must
be discarded by recovery. The exact durability barrier (`sync`, flash wait,
checkpoint write order) is **TBD** and must be validated in the flash spike.

## 7. Recovery scan (draft/TBD)

On init/reboot, recovery scans forward from the region header:

1. Validate region header magic/version/CRC. If invalid/empty, initialize as
   empty or report corrupt/unformatted (**TBD policy**).
2. Read frames sequentially until end-of-region, erased bytes, invalid length,
   CRC failure, or incomplete frame.
3. For valid `SESSION_HEADER`, record session metadata.
4. For valid `EVENT_RECORD`, increment recovered event count and advance scan
   cursor; do not treat as committed until checkpoint policy says so (**TBD**).
5. For valid `CHECKPOINT`, update committed cursor/count/sequence/digest state.
6. For valid `SESSION_TRAILER`, mark session complete/final (**TBD**).
7. On invalid/incomplete/torn tail, stop scanning. Preserve last good committed
   state; set `recovered_from_power_loss` or equivalent diagnostic flag if tail
   was discarded (**TBD**).

Recovery invariants:

- **Never overwrite committed unsynced data.** Recovery only advances or restores
  cursors; it must not erase/reuse committed records.
- **Never trust corrupt uncommitted tail.** CRC/length/bounds failures terminate
  scan at the last good boundary.
- **Idempotent scan.** Re-running recovery on unchanged flash yields same state.

## 8. Overflow and retention (draft)

Per `docs/paddle.md` §5:

- Compute max safe event count from **measured** `usable_session_bytes`, minus
  filesystem/metadata overhead and >=15-20% reserve.
- When full, append returns `PADDLE_JOURNAL_ERR_FULL`; backend sets
  `overflowed=true`.
- If possible, persist overflow/truncated-session flag in a checkpoint/trailer.
- **Never silently overwrite unsynced sessions.**
- **Never corrupt previously committed sessions.**
- Deletion/format is allowed only through an explicit, authorized path after
  sync/retention policy confirms data is no longer needed (**TBD**).

## 9. CRC and integrity (DRAFT/TBD)

CRC is an integrity check, not authentication.

Current placeholders in code:

- `firmware/storage/journal.c`: draft CRC-16 CCITT-FALSE-style placeholder over
  payload/checkpoint bytes.
- `firmware/protocol/candidate_event_v0.*`: CRC-16 placeholder, **NOT
  protocol-final**.

Before freezing this format, define:

- CRC algorithm (CRC-16/CRC-32?), polynomial, init, ref-in/out, xor-out.
- What bytes are covered by payload CRC vs frame CRC.
- Whether session digest uses CRC, hash, or both (**TBD**).
- Endianness of CRC fields (currently LE in draft code).

## 10. NOR flash program/erase constraints (DRAFT/TBD)

The implementation must respect NOR flash behavior:

- Erased state is typically all `0xFF`.
- Programming can usually clear bits (`1 -> 0`) but cannot set bits without
  erase.
- Erase is performed in sector/block units; erase size/alignment is **TBD**.
- Torn writes/power loss can leave partially programmed pages.

Design implications:

- Append cursor moves forward only within an erased/programmed-compatible region.
- Checkpoint/frame commit order must be chosen so a torn write is detectable.
- Reusing space requires erase; erase must never touch committed unsynced data.
- Journal compaction/garbage collection is **out of scope/TBD** for this draft.

## 11. Relationship to existing code

| File | Role | Status |
|---|---|---|
| `firmware/storage/journal.h/.c` | RAM-backed append-only journal draft with framing, CRC/checkpoint placeholders, recovery scan. | DRAFT, host-tested |
| `firmware/storage/flash_journal_backend.h/.c` | Flash-backed backend interface/skeleton for QSPI journal. | DRAFT skeleton |
| `firmware/drivers/qspi_flash/qspi_flash.h/.c` | Low-level QSPI flash abstraction. | DRAFT stub |
| `firmware/tests/test_journal.c` | Host tests for RAM journal invariants. | Existing |
| `firmware/tests/test_flash_journal_backend.c` | Host tests with mock flash array for flash backend skeleton/harness. | Added by this task (DRAFT) |
| `docs/hardware/flash-spike.md` | Hardware validation plan; measured values TBD. | DRAFT |

## 12. Open decisions (TBD)

- Final frame envelope and field sizes.
- Final CRC parameters and digest algorithm.
- Session header/trailer schema and minimum required metadata.
- Checkpoint frequency and durability barrier.
- How to represent unsynced vs synced sessions and deletion authorization.
- Whether to use raw flash region or filesystem-backed file.
- Multi-session layout, wrap policy, and compaction (if any).
- End-to-end compatibility with BLE session index/transfer (`docs/paddle.md` §6).

## 13. Validation checklist (before freezing)

- [ ] Measure QSPI JEDEC ID, capacity, erase/program geometry on hardware.
- [ ] Confirm append-only behavior with real erase/program constraints.
- [ ] Power-loss tests: during record write, checkpoint write, header/trailer write.
- [ ] Recovery scan yields correct committed state after each fault case.
- [ ] Overflow stops safely; committed unsynced data preserved.
- [ ] CRC parameters frozen and golden vectors added to `protocol/golden/`.
- [ ] Concurrency tested with IMU/BLE/PDM active.

# Session File v0 Golden (DRAFT)

**Status: DRAFT / TBD / NOT FINAL.** Do not treat as protocol-final or a frozen ABI.

**Real vs mock/synthetic:** this golden is a **synthetic parity fixture** for codec/framing checks only. It is not real user/session data and must not be used as real ingestion input. Real ingestion path = real device-captured `session_file_v0` bytes decoded/verified by contract (see `data-contracts-v0.md`). No synthetic/dummy data in real ingestion path.

## Purpose

`protocol/golden/session-file-v0-example.{bin,json}` is a draft composed session-file golden vector. It exercises the draft session framing in `firmware/storage/session_file.*` by composing existing draft codecs:

- `session_header_v0` (128 bytes, placeholder CRC-16/CCITT-FALSE)
- `candidate_event_v0` (64 bytes, placeholder CRC-16/CCITT-FALSE)
- `session_checkpoint_v0` payload (18 bytes, DRAFT/TBD)
- `session_trailer_v0` (64 bytes, placeholder CRC-16/CCITT-FALSE + placeholder digest)

## Frame sequence (draft)

| Offset | Type | Payload | Notes |
|---:|---|---:|---|
| 0 | `SESSION_HEADER` (0x0001) | 128 | seq_or_id=0 |
| 140 | `EVENT_RECORD` (0x0002) | 64 | seq_or_id=event_sequence (1) |
| 216 | `CHECKPOINT` (0x0003) | 18 | seq_or_id=committed_event_count (1), committed_write_pos=246 (DRAFT/TBD) |
| 246 | `SESSION_TRAILER` (0x0004) | 64 | seq_or_id=final_event_count (1) |

Total size: 322 bytes.

## Framing (DRAFT/TBD)

Envelope: `[u16 frame_type][u16 payload_len][u32 seq_or_id][payload][u16 payload_crc][u16 frame_crc]`.

- `payload_crc`: placeholder CRC-16/CCITT-FALSE over payload. **NOT protocol-final.**
- `frame_crc`: placeholder CRC-16/CCITT-FALSE over bytes `[0 .. header+payload+payload_crc)`. **NOT protocol-final.**

## Regenerate / verify

```sh
python3 protocol/golden/generate_v0_session_file.py --write
python3 protocol/golden/generate_v0_session_file.py --check
python3 protocol/tests/test_session_file_v0.py
cc -std=c11 -Wall -Wextra -Werror -I. \
  test/native/test_session_file_v0.c \
  firmware/protocol/candidate_event_v0.c \
  firmware/protocol/session_header_v0.c \
  firmware/protocol/session_trailer_v0.c \
  firmware/storage/session_file.c \
  -o /tmp/test_session_file_v0_native
/tmp/test_session_file_v0_native
```

## Caveats

- CRC parameters/coverage, digest algorithm/coverage, checkpoint semantics, and framing layout are **TBD**.
- Values are synthetic; no real user data.
- Regenerate and revalidate after any schema/framing/CRC freeze.

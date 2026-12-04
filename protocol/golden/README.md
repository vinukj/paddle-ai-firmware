# Golden Protocol Vectors (Planned)

Golden vectors are the shared cross-validation contract for protocol encoding/decoding. They prevent firmware and Flutter from drifting on offsets, endianness, CRC, units, and flag semantics.

**Status:** Draft — draft example vectors added for candidate event, session header, and session trailer/checkpoint. CRC/digest parameters are still **TBD / placeholder**; do not treat as protocol-final. Create finalized vectors when schema v0 fields/CRC parameters/layouts are fixed.

## Purpose

- Validate byte-for-byte encoding and decoding in firmware tests and Dart tests.
- Catch offset/endianness/sign/scaling regressions.
- Provide canonical CRC check cases.
- Support schema migration/reprocessing by preserving known-good fixtures.

## Planned vectors

| Vector | Description | Expected assertions | Status |
|---|---|---|---|
| `candidate-event-v0-example.bin` + `.json` | Draft 64-byte candidate event example with known field values | All fields decode/encode round-trip; offsets/sizes correct; placeholder CRC matches (NOT protocol-final) | Draft example |
| `session-header-v0-example.bin` + `.json` | Draft 128-byte session header example with placeholder scales/CRC | All fields decode/encode round-trip; offsets/sizes correct; placeholder CRC matches (NOT protocol-final) | Draft example |
| `session-trailer-v0-example.bin` + `.json` | Draft 64-byte session trailer/checkpoint example with placeholder digest/CRC | All fields decode/encode round-trip; offsets/sizes correct; placeholder CRC/digest match (NOT protocol-final) | Draft example |
| `session-file-v0-example.bin` + `.json` | Draft composed session-file example: header + 1 candidate event + checkpoint + trailer (framed) | Frame order/types/offsets, payload decode/encode round-trip, and placeholder frame/payload CRCs match; composes existing draft session_file APIs | Draft example (NOT protocol-final) |
| `event_valid_v0.bin` + `.json` | Canonical validated 64-byte event record with frozen CRC params | All fields decode; final CRC matches; offsets/sizes correct | Planned (after CRC freeze) |
| `event_audio_unavailable_v0.bin` | Audio fields reserved/sentinel, audio-unavailable flags set | Audio fields interpreted as unavailable; CRC matches | Planned |
| `event_clipped_v0.bin` | Accel/gyro clipping flags set, peak values at configured limits | Quality flags decode; clipping visible | Planned |
| `event_attitude_invalid_v0.bin` | Attitude delta invalid/fusion unreliable flag set | Attitude fields treated as invalid by readers | Planned |
| `event_crc_bad_v0.bin` | Valid layout with corrupted CRC/byte | Decoder rejects with CRC error; no silent acceptance | Planned |
| `session_header_v0.bin` + `.json` | Canonical finalized session header with frozen layout/CRC/scales | Header decodes; required metadata present; frozen CRC matches | Planned (after header layout/CRC freeze) |
| `session_trailer_complete_v0.bin` | Canonical finalized complete session trailer/checkpoint | Count/range/digest/status decode; frozen digest/CRC match | Planned (after trailer layout/digest freeze) |
| `session_trailer_incomplete_v0.bin` | Incomplete/truncated session trailer | Recovery status visible; prior records preserved | Planned |
| `session_journal_recovery/` | Sequence of records with simulated power-loss truncation | Last committed record recoverable; incomplete tail handled safely | Planned |

## File format convention (planned)

Each vector should include:

- **Binary file (`.bin`)**: raw bytes exactly as stored/transmitted.
- **Metadata file (`.json` or `.yaml`)**: human-readable field values, schema version, CRC parameters used, expected decode result, and notes.
- **Manifest entry**: optional `manifest.json` listing vectors, hashes, and expected pass/fail behavior.

## Validation rules

- Firmware and mobile decoders must pass the same vectors.
- Any schema change requires updating or versioning affected vectors.
- Do not hand-edit binary vectors without regenerating metadata and verifying checksums.
- Vectors must not contain real user data; use synthetic/anonymized fixtures only.

## Draft tooling

- `generate_v0_candidate_event.py` — documented draft encoder/decoder for the 64-byte candidate event record. Generates/validates `candidate-event-v0-example.bin` from the JSON fields.
  - `python3 protocol/golden/generate_v0_candidate_event.py --write`
  - `python3 protocol/golden/generate_v0_candidate_event.py --check`
- `generate_v0_session_header_trailer.py` — documented draft encoder/decoder for the 128-byte session header and 64-byte session trailer/checkpoint records. Generates/validates `session-header-v0-example.*` and `session-trailer-v0-example.*`.
  - `python3 protocol/golden/generate_v0_session_header_trailer.py --write`
  - `python3 protocol/golden/generate_v0_session_header_trailer.py --check`
- `generate_v0_session_file.py` — documented draft encoder for a composed framed session file (header + >=1 candidate event + checkpoint + trailer). Generates/validates `session-file-v0-example.*`. **DRAFT/TBD/NOT FINAL**.
  - `python3 protocol/golden/generate_v0_session_file.py --write`
  - `python3 protocol/golden/generate_v0_session_file.py --check`
- `../tests/test_candidate_event_v0.py` — Python draft codec test harness (golden round-trip, corruption check, placeholder CRC marked non-final).
  - `python3 protocol/tests/test_candidate_event_v0.py`
- `../tests/test_session_header_trailer_v0.py` — Python draft codec test harness for session header/trailer (golden round-trip, corruption checks, placeholder CRC/digest marked non-final).
  - `python3 protocol/tests/test_session_header_trailer_v0.py`
- `../tests/test_session_file_v0.py` — Python draft parity harness for the composed session-file golden (framing, payload codec composition, corruption checks, DRAFT/TBD markers).
  - `python3 protocol/tests/test_session_file_v0.py`
- `../tests/test_candidate_event_v0.c` — simple C draft codec test harness (explicit LE encode/decode, golden check, placeholder CRC).
  - `cc -std=c11 -Wall -Wextra -Werror protocol/tests/test_candidate_event_v0.c -o /tmp/test_candidate_event_v0 && /tmp/test_candidate_event_v0`
- `../../test/native/test_session_file_v0.c` — native C parity test that composes/verifies the session-file golden using `firmware/storage/session_file.*` + draft protocol codecs (DRAFT/TBD/NOT FINAL).
  - `cc -std=c11 -Wall -Wextra -Werror -I. test/native/test_session_file_v0.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c -o /tmp/test_session_file_v0_native && /tmp/test_session_file_v0_native`

## Dependencies before committing finalized vectors

- [ ] Fix CRC-16 parameters and canonical check value.
- [ ] Freeze/review event record field semantics and flag bit assignments.
- [ ] Finalize session header and trailer byte layouts.
- [ ] Decide vector file naming/versioning convention (`v0`, etc.).

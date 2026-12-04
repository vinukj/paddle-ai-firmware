#!/usr/bin/env python3
"""Draft v0 session-file golden/parity test harness.

DRAFT / NOT FROZEN.

Validates a composed draft session file golden vector:
  session header + candidate event + checkpoint + session trailer
using draft framing and placeholder CRC/digest params.

This composes existing draft codecs:
- generate_v0_session_header_trailer.py
- generate_v0_candidate_event.py
- generate_v0_session_file.py (framing + checkpoint)

CRC-16/digest values are PLACEHOLDERS (NOT protocol-final).

Run:
  python3 protocol/tests/test_session_file_v0.py
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
GOLDEN_DIR = HERE.parent / "golden"
sys.path.insert(0, str(GOLDEN_DIR))

from generate_v0_candidate_event import decode_candidate_event_v0, encode_candidate_event_v0  # noqa: E402
from generate_v0_session_file import (  # noqa: E402
    BIN_PATH,
    FRAME_CHECKPOINT,
    FRAME_EVENT_RECORD,
    FRAME_SESSION_HEADER,
    FRAME_SESSION_TRAILER,
    JSON_PATH,
    decode_checkpoint_payload_v0,
    decode_frame,
    encode_checkpoint_payload_v0,
    encode_example,
    encode_frame,
    verify_example,
)
from generate_v0_session_header_trailer import (  # noqa: E402
    decode_session_header_v0,
    decode_session_trailer_v0,
    encode_session_header_v0,
    encode_session_trailer_v0,
)


def assert_eq(actual, expected, msg: str) -> None:
    if actual != expected:
        raise AssertionError(f"{msg}: {actual!r} != {expected!r}")


def test_golden_bin_matches_json() -> None:
    example = json.loads(JSON_PATH.read_text())
    encoded = encode_example(example)
    bin_bytes = BIN_PATH.read_bytes()
    assert_eq(bin_bytes, encoded, "session file .bin matches encoded JSON")
    assert_eq(bin_bytes.hex(), example["bytes_hex"], "session file hex matches JSON")
    assert_eq(example["format_status"], "DRAFT/TBD/NOT FINAL", "format status marked draft")


def test_frame_sequence_and_payloads() -> None:
    example = json.loads(JSON_PATH.read_text())
    data = BIN_PATH.read_bytes()
    assert_eq(len(example["frames"]), 4, "frame count")
    off = 0
    types = []
    for fr in example["frames"]:
        dec = decode_frame(data, off)
        types.append(dec["frame_type"])
        assert_eq(dec["frame_type"], fr["frame_type_id"], f"frame {fr['index']} type")
        assert_eq(dec["seq_or_id"], fr["seq_or_id"], f"frame {fr['index']} seq_or_id")
        assert_eq(dec["payload_len"], fr["payload_size"], f"frame {fr['index']} payload_len")
        assert_eq(dec["payload_crc_valid_placeholder"], True, f"frame {fr['index']} payload CRC placeholder")
        assert_eq(dec["frame_crc_valid_placeholder"], True, f"frame {fr['index']} frame CRC placeholder")
        off += dec["frame_size"]
    assert_eq(off, len(data), "total consumed")
    assert_eq(types, [FRAME_SESSION_HEADER, FRAME_EVENT_RECORD, FRAME_CHECKPOINT, FRAME_SESSION_TRAILER], "frame type order")


def test_payload_round_trip_via_existing_codecs() -> None:
    example = json.loads(JSON_PATH.read_text())
    data = BIN_PATH.read_bytes()
    off = 0
    for fr in example["frames"]:
        dec = decode_frame(data, off)
        payload = bytes.fromhex(dec["payload_hex"])
        if fr["type"] == "SESSION_HEADER":
            got = decode_session_header_v0(payload)
            reenc = encode_session_header_v0(fr["fields"])
            assert_eq(reenc, payload, "header payload re-encode matches")
        elif fr["type"] == "EVENT_RECORD":
            got = decode_candidate_event_v0(payload)
            reenc = encode_candidate_event_v0(fr["fields"])
            assert_eq(reenc, payload, "event payload re-encode matches")
        elif fr["type"] == "CHECKPOINT":
            got = decode_checkpoint_payload_v0(payload)
            reenc = encode_checkpoint_payload_v0(fr["fields"])
            assert_eq(reenc, payload, "checkpoint payload re-encode matches")
        elif fr["type"] == "SESSION_TRAILER":
            got = decode_session_trailer_v0(payload)
            reenc = encode_session_trailer_v0(fr["fields"])
            assert_eq(reenc, payload, "trailer payload re-encode matches")
        else:
            raise AssertionError(f"unexpected frame type {fr['type']}")
        for k, v in fr["fields"].items():
            if k in ("header_crc16", "crc16", "trailer_crc16"):
                continue
            assert_eq(got[k], v, f"{fr['type']} field {k}")
        off += dec["frame_size"]


def test_frame_crc_detects_corruption() -> None:
    data = bytearray(BIN_PATH.read_bytes())
    # Corrupt first event payload byte (inside event frame payload)
    example = json.loads(JSON_PATH.read_text())
    event_off = example["frames"][1]["offset"]
    corrupt_at = event_off + 8  # first payload byte
    data[corrupt_at] ^= 0x01
    dec = decode_frame(bytes(data), event_off)
    assert_eq(dec["payload_crc_valid_placeholder"], False, "corrupted payload CRC should fail")
    assert_eq(dec["frame_crc_valid_placeholder"], False, "corrupted frame CRC should fail")


def test_verify_example_rejects_trailing_bytes() -> None:
    example = json.loads(JSON_PATH.read_text())
    data = BIN_PATH.read_bytes() + b"\x00"
    try:
        verify_example(example, data)
    except SystemExit:
        return
    raise AssertionError("verify_example should reject trailing bytes")


def main() -> int:
    tests = [
        test_golden_bin_matches_json,
        test_frame_sequence_and_payloads,
        test_payload_round_trip_via_existing_codecs,
        test_frame_crc_detects_corruption,
        test_verify_example_rejects_trailing_bytes,
    ]
    for t in tests:
        t()
        print(f"PASS {t.__name__}")
    print(f"ok ({len(tests)} tests)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

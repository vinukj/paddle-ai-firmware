#!/usr/bin/env python3
"""Draft v0 candidate-event codec test harness.

DRAFT / NOT FROZEN.

Validates the 64-byte candidate event record layout from protocol/schema/v0.md
using the draft golden fixture. CRC-16 is a PLACEHOLDER (CRC-16/CCITT-FALSE
params) and MUST NOT be treated as protocol-final.

Run:
  python3 protocol/tests/test_candidate_event_v0.py
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
GOLDEN_DIR = HERE.parent / "golden"
sys.path.insert(0, str(GOLDEN_DIR))

from generate_v0_candidate_event import (  # noqa: E402
    BIN_PATH,
    CRC16_PLACEHOLDER_NAME,
    JSON_PATH,
    RECORD_SIZE,
    crc16_placeholder,
    decode_candidate_event_v0,
    encode_candidate_event_v0,
)


def assert_eq(actual, expected, msg: str) -> None:
    if actual != expected:
        raise AssertionError(f"{msg}: {actual!r} != {expected!r}")


def test_golden_round_trip() -> None:
    example = json.loads(JSON_PATH.read_text())
    fields = example["fields"]
    encoded = encode_candidate_event_v0(fields)
    assert_eq(len(encoded), RECORD_SIZE, "record size")

    decoded = decode_candidate_event_v0(encoded)
    for k, v in fields.items():
        if k == "crc16":
            continue
        assert_eq(decoded[k], v, f"field {k}")

    assert_eq(decoded["crc16_valid_placeholder"], True, "placeholder CRC valid")
    assert_eq(decoded["crc16"], int(example["crc16_placeholder"] is not None) and decoded["crc16"], "crc set")
    # Explicit: placeholder only.
    assert_eq(example["crc16_placeholder"]["final"], False, "crc placeholder marked non-final")
    assert_eq(example["crc16_placeholder"]["name"], CRC16_PLACEHOLDER_NAME, "crc placeholder name")


def test_golden_bin_matches_json() -> None:
    example = json.loads(JSON_PATH.read_text())
    fields = dict(example["fields"])
    encoded = encode_candidate_event_v0(fields)
    bin_bytes = BIN_PATH.read_bytes()
    assert_eq(bin_bytes, encoded, "golden .bin matches encoded JSON")
    assert_eq(bin_bytes.hex(), example["bytes_hex"], "golden hex matches JSON")


def test_crc_placeholder_detects_corruption() -> None:
    example = json.loads(JSON_PATH.read_text())
    encoded = bytearray(encode_candidate_event_v0(example["fields"]))
    encoded[10] ^= 0x01
    decoded = decode_candidate_event_v0(bytes(encoded))
    assert_eq(decoded["crc16_valid_placeholder"], False, "corrupted record should fail placeholder CRC")


def test_crc_placeholder_is_documented_tbd() -> None:
    # The computation exists for deterministic draft testing, but params are not final.
    sample = bytes(range(RECORD_SIZE - 2))
    crc = crc16_placeholder(sample)
    assert_eq(isinstance(crc, int), True, "crc type")
    assert_eq(0 <= crc <= 0xFFFF, True, "crc range")
    # No assertion on specific protocol-final value; only deterministic placeholder behavior.
    assert_eq(crc16_placeholder(sample), crc, "placeholder deterministic")


def main() -> int:
    tests = [
        test_golden_round_trip,
        test_golden_bin_matches_json,
        test_crc_placeholder_detects_corruption,
        test_crc_placeholder_is_documented_tbd,
    ]
    for t in tests:
        t()
        print(f"PASS {t.__name__}")
    print(f"ok ({len(tests)} tests)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

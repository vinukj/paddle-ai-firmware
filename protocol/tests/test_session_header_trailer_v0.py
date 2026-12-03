#!/usr/bin/env python3
"""Draft v0 session header/trailer codec test harness.

DRAFT / NOT FROZEN.

Validates the draft 128-byte session header and 64-byte session trailer/checkpoint
layouts from protocol/schema/v0.md using draft golden fixtures.

CRC-16 and session digest values are PLACEHOLDERS (NOT protocol-final). These
tests verify deterministic draft behavior, not frozen protocol parameters.

Run:
  python3 protocol/tests/test_session_header_trailer_v0.py
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
GOLDEN_DIR = HERE.parent / "golden"
sys.path.insert(0, str(GOLDEN_DIR))

from generate_v0_session_header_trailer import (  # noqa: E402
    CRC16_PLACEHOLDER_NAME,
    CRC32_PLACEHOLDER_NAME,
    HEADER_BIN_PATH,
    HEADER_JSON_PATH,
    HEADER_SIZE,
    TRAILER_BIN_PATH,
    TRAILER_JSON_PATH,
    TRAILER_SIZE,
    crc16_placeholder,
    crc32_placeholder,
    decode_session_header_v0,
    decode_session_trailer_v0,
    encode_session_header_v0,
    encode_session_trailer_v0,
)


def assert_eq(actual, expected, msg: str) -> None:
    if actual != expected:
        raise AssertionError(f"{msg}: {actual!r} != {expected!r}")


def test_header_golden_round_trip() -> None:
    example = json.loads(HEADER_JSON_PATH.read_text())
    fields = example["fields"]
    encoded = encode_session_header_v0(fields)
    assert_eq(len(encoded), HEADER_SIZE, "header size")

    decoded = decode_session_header_v0(encoded)
    for k, v in fields.items():
        if k == "header_crc16":
            continue
        assert_eq(decoded[k], v, f"header field {k}")

    assert_eq(decoded["crc16_valid_placeholder"], True, "header placeholder CRC valid")
    assert_eq(decoded["reserved0_hex"], "000000", "header reserved0 zeroed")
    assert_eq(decoded["reserved1_hex"], "000000", "header reserved1 zeroed")
    assert_eq(decoded["reserved2_hex"], "0000", "header reserved2 zeroed")
    assert_eq(example["crc16_placeholder"]["final"], False, "header CRC marked non-final")
    assert_eq(example["crc16_placeholder"]["name"], CRC16_PLACEHOLDER_NAME, "header CRC placeholder name")


def test_header_golden_bin_matches_json() -> None:
    example = json.loads(HEADER_JSON_PATH.read_text())
    encoded = encode_session_header_v0(dict(example["fields"]))
    bin_bytes = HEADER_BIN_PATH.read_bytes()
    assert_eq(bin_bytes, encoded, "header .bin matches encoded JSON")
    assert_eq(bin_bytes.hex(), example["bytes_hex"], "header hex matches JSON")


def test_header_crc_placeholder_detects_corruption() -> None:
    example = json.loads(HEADER_JSON_PATH.read_text())
    encoded = bytearray(encode_session_header_v0(example["fields"]))
    encoded[20] ^= 0x01
    decoded = decode_session_header_v0(bytes(encoded))
    assert_eq(decoded["crc16_valid_placeholder"], False, "corrupted header should fail placeholder CRC")


def test_trailer_golden_round_trip() -> None:
    example = json.loads(TRAILER_JSON_PATH.read_text())
    fields = example["fields"]
    encoded = encode_session_trailer_v0(fields)
    assert_eq(len(encoded), TRAILER_SIZE, "trailer size")

    decoded = decode_session_trailer_v0(encoded)
    for k, v in fields.items():
        if k == "trailer_crc16":
            continue
        assert_eq(decoded[k], v, f"trailer field {k}")

    assert_eq(decoded["crc16_valid_placeholder"], True, "trailer placeholder CRC valid")
    assert_eq(decoded["reserved0_hex"], "0000", "trailer reserved0 zeroed")
    assert_eq(decoded["reserved1_hex"], "00000000", "trailer reserved1 zeroed")
    assert_eq(decoded["reserved2_hex"], "0000", "trailer reserved2 zeroed")
    assert_eq(example["crc16_placeholder"]["final"], False, "trailer CRC marked non-final")
    assert_eq(example["crc16_placeholder"]["name"], CRC16_PLACEHOLDER_NAME, "trailer CRC placeholder name")
    assert_eq(example["session_digest_placeholder"]["final"], False, "session digest marked non-final")
    assert_eq(example["session_digest_placeholder"]["name"], CRC32_PLACEHOLDER_NAME, "session digest placeholder name")


def test_trailer_golden_bin_matches_json() -> None:
    example = json.loads(TRAILER_JSON_PATH.read_text())
    encoded = encode_session_trailer_v0(dict(example["fields"]))
    bin_bytes = TRAILER_BIN_PATH.read_bytes()
    assert_eq(bin_bytes, encoded, "trailer .bin matches encoded JSON")
    assert_eq(bin_bytes.hex(), example["bytes_hex"], "trailer hex matches JSON")


def test_trailer_crc_placeholder_detects_corruption() -> None:
    example = json.loads(TRAILER_JSON_PATH.read_text())
    encoded = bytearray(encode_session_trailer_v0(example["fields"]))
    encoded[24] ^= 0x01
    decoded = decode_session_trailer_v0(bytes(encoded))
    assert_eq(decoded["crc16_valid_placeholder"], False, "corrupted trailer should fail placeholder CRC")


def test_placeholders_are_deterministic_and_documented_tbd() -> None:
    sample = bytes(range(64))
    crc16 = crc16_placeholder(sample)
    crc32 = crc32_placeholder(sample)
    assert_eq(isinstance(crc16, int), True, "crc16 type")
    assert_eq(0 <= crc16 <= 0xFFFF, True, "crc16 range")
    assert_eq(crc16_placeholder(sample), crc16, "crc16 deterministic")
    assert_eq(isinstance(crc32, int), True, "crc32 type")
    assert_eq(0 <= crc32 <= 0xFFFFFFFF, True, "crc32 range")
    assert_eq(crc32_placeholder(sample), crc32, "crc32 deterministic")

    header_example = json.loads(HEADER_JSON_PATH.read_text())
    trailer_example = json.loads(TRAILER_JSON_PATH.read_text())
    assert_eq(header_example["crc16_placeholder"]["final"], False, "header placeholder final flag")
    assert_eq(trailer_example["crc16_placeholder"]["final"], False, "trailer placeholder final flag")
    assert_eq(trailer_example["session_digest_placeholder"]["final"], False, "digest placeholder final flag")


def main() -> int:
    tests = [
        test_header_golden_round_trip,
        test_header_golden_bin_matches_json,
        test_header_crc_placeholder_detects_corruption,
        test_trailer_golden_round_trip,
        test_trailer_golden_bin_matches_json,
        test_trailer_crc_placeholder_detects_corruption,
        test_placeholders_are_deterministic_and_documented_tbd,
    ]
    for t in tests:
        t()
        print(f"PASS {t.__name__}")
    print(f"ok ({len(tests)} tests)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

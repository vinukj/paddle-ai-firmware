#!/usr/bin/env python3
"""Generate draft v0 session header and trailer/checkpoint golden bytes.

DRAFT / NOT FROZEN.

This script encodes the draft 128-byte session header and 64-byte session
trailer/checkpoint records from protocol/schema/v0.md using explicit
little-endian field layout.

CRC/DIGEST PARAMETERS ARE PLACEHOLDERS (TBD). Do not treat them as final.
Before Phase 1 release, fix all CRC/digest parameters, coverage, and canonical
check values in the protocol spec and regenerate golden vectors.

Placeholder CRC-16 params (same as candidate event draft, NOT protocol-final):
  name: CRC-16/CCITT-FALSE
  poly: 0x1021 init: 0xFFFF refin: False refout: False xorout: 0x0000

Placeholder session digest (NOT protocol-final):
  name: CRC-32/ISO-HDLC
  poly: 0x04C11DB7 (reflected 0xEDB88320)
  init: 0xFFFFFFFF refin: True refout: True xorout: 0xFFFFFFFF

Usage:
  python3 protocol/golden/generate_v0_session_header_trailer.py --write
  python3 protocol/golden/generate_v0_session_header_trailer.py --check
"""

from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
HEADER_JSON_PATH = HERE / "session-header-v0-example.json"
HEADER_BIN_PATH = HERE / "session-header-v0-example.bin"
TRAILER_JSON_PATH = HERE / "session-trailer-v0-example.json"
TRAILER_BIN_PATH = HERE / "session-trailer-v0-example.bin"

HEADER_SIZE = 128
HEADER_CRC_COVER_END = 124
HEADER_CRC_OFFSET = 124

TRAILER_SIZE = 64
TRAILER_CRC_COVER_END = 60
TRAILER_CRC_OFFSET = 60

# PLACEHOLDER ONLY - NOT PROTOCOL-FINAL.
CRC16_PLACEHOLDER_NAME = "CRC-16/CCITT-FALSE"
CRC16_PLACEHOLDER_POLY = 0x1021
CRC16_PLACEHOLDER_INIT = 0xFFFF
CRC16_PLACEHOLDER_REFIN = False
CRC16_PLACEHOLDER_REFOUT = False
CRC16_PLACEHOLDER_XOROUT = 0x0000

# PLACEHOLDER ONLY - NOT PROTOCOL-FINAL.
CRC32_PLACEHOLDER_NAME = "CRC-32/ISO-HDLC"
CRC32_PLACEHOLDER_POLY_REFLECTED = 0xEDB88320
CRC32_PLACEHOLDER_INIT = 0xFFFFFFFF
CRC32_PLACEHOLDER_XOROUT = 0xFFFFFFFF


def crc16_placeholder(data: bytes) -> int:
    """Compute placeholder CRC-16. NOT protocol-final."""
    if CRC16_PLACEHOLDER_REFIN or CRC16_PLACEHOLDER_REFOUT:
        raise NotImplementedError("Reflected placeholder CRC not implemented")
    crc = CRC16_PLACEHOLDER_INIT
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ CRC16_PLACEHOLDER_POLY) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc ^ CRC16_PLACEHOLDER_XOROUT


def crc32_placeholder(data: bytes) -> int:
    """Compute placeholder CRC-32/ISO-HDLC. NOT protocol-final."""
    crc = CRC32_PLACEHOLDER_INIT
    for b in data:
        crc ^= b
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ CRC32_PLACEHOLDER_POLY_REFLECTED
            else:
                crc >>= 1
    return (crc ^ CRC32_PLACEHOLDER_XOROUT) & 0xFFFFFFFF


def _pack_fixed_ascii(buf: bytearray, off: int, size: int, value: str) -> None:
    raw = value.encode("utf-8")
    if len(raw) > size:
        raise ValueError(f"fixed field at {off} too long: {len(raw)} > {size}")
    buf[off : off + size] = raw.ljust(size, b"\x00")


def _unpack_fixed_ascii(data: bytes, off: int, size: int) -> str:
    return data[off : off + size].rstrip(b"\x00").decode("utf-8")


def _pack_uuid16(buf: bytearray, off: int, value: str) -> None:
    raw = bytes.fromhex(value.replace("-", ""))
    if len(raw) != 16:
        raise ValueError(f"UUID must be 16 bytes, got {len(raw)}")
    buf[off : off + 16] = raw


def _unpack_uuid16(data: bytes, off: int) -> str:
    raw = data[off : off + 16]
    h = raw.hex()
    return f"{h[0:8]}-{h[8:12]}-{h[12:16]}-{h[16:20]}-{h[20:32]}"


def encode_session_header_v0(fields: dict) -> bytes:
    buf = bytearray(HEADER_SIZE)
    mv = memoryview(buf)

    def u8(off: int, val: int) -> None:
        struct.pack_into("<B", mv, off, val)

    def u16(off: int, val: int) -> None:
        struct.pack_into("<H", mv, off, val)

    def u32(off: int, val: int) -> None:
        struct.pack_into("<I", mv, off, val)

    def u64(off: int, val: int) -> None:
        struct.pack_into("<Q", mv, off, val)

    _pack_fixed_ascii(buf, 0, 4, fields["header_magic"])
    u16(4, fields["header_version"])
    u8(6, fields["schema_version"])
    u8(7, fields["protocol_version"])
    _pack_fixed_ascii(buf, 8, 16, fields["firmware_version"])
    u16(24, fields["feature_algo_version"])
    u16(26, fields["sensor_profile_id"])
    u16(28, fields["imu_accel_range_g"])
    u16(30, fields["imu_gyro_range_dps"])
    u16(32, fields["imu_odr_hz"])
    u32(34, fields["accel_scale_q16"])
    u32(38, fields["gyro_scale_q16"])
    u32(42, fields["accel_rms_scale_q16"])
    u32(46, fields["gyro_rms_scale_q16"])
    u32(50, fields["jerk_scale_q16"])
    u32(54, fields["attitude_delta_scale_q16"])
    u16(58, fields["audio_env_scale_q8"])
    u16(60, fields["audio_transient_scale_q8"])
    u16(62, fields["audio_ringdown_scale_q8"])
    u16(64, fields["audio_noise_scale_q8"])
    u16(66, fields["axis_map_id"])
    _pack_fixed_ascii(buf, 68, 16, fields["calibration_id"])
    u8(84, fields["sport_selected"])
    # bytes 85-87 reserved0
    u64(88, fields["session_start_unix_ms"])
    _pack_uuid16(buf, 96, fields["device_session_uuid"])
    u32(112, fields["event_count"])
    u16(116, fields["record_size_bytes"])
    u16(118, fields["supported_flags_mask"])
    u8(120, fields["session_status"])
    # bytes 121-123 reserved1
    crc = crc16_placeholder(bytes(buf[:HEADER_CRC_COVER_END]))
    u16(HEADER_CRC_OFFSET, crc)
    # bytes 126-127 reserved2
    return bytes(buf)


def decode_session_header_v0(data: bytes) -> dict:
    if len(data) != HEADER_SIZE:
        raise ValueError(f"invalid header length {len(data)} != {HEADER_SIZE}")
    mv = memoryview(data)

    def u8(off: int) -> int:
        return struct.unpack_from("<B", mv, off)[0]

    def u16(off: int) -> int:
        return struct.unpack_from("<H", mv, off)[0]

    def u32(off: int) -> int:
        return struct.unpack_from("<I", mv, off)[0]

    def u64(off: int) -> int:
        return struct.unpack_from("<Q", mv, off)[0]

    stored_crc = u16(HEADER_CRC_OFFSET)
    computed_crc = crc16_placeholder(bytes(data[:HEADER_CRC_COVER_END]))
    return {
        "header_magic": _unpack_fixed_ascii(data, 0, 4),
        "header_version": u16(4),
        "schema_version": u8(6),
        "protocol_version": u8(7),
        "firmware_version": _unpack_fixed_ascii(data, 8, 16),
        "feature_algo_version": u16(24),
        "sensor_profile_id": u16(26),
        "imu_accel_range_g": u16(28),
        "imu_gyro_range_dps": u16(30),
        "imu_odr_hz": u16(32),
        "accel_scale_q16": u32(34),
        "gyro_scale_q16": u32(38),
        "accel_rms_scale_q16": u32(42),
        "gyro_rms_scale_q16": u32(46),
        "jerk_scale_q16": u32(50),
        "attitude_delta_scale_q16": u32(54),
        "audio_env_scale_q8": u16(58),
        "audio_transient_scale_q8": u16(60),
        "audio_ringdown_scale_q8": u16(62),
        "audio_noise_scale_q8": u16(64),
        "axis_map_id": u16(66),
        "calibration_id": _unpack_fixed_ascii(data, 68, 16),
        "sport_selected": u8(84),
        "reserved0_hex": data[85:88].hex(),
        "session_start_unix_ms": u64(88),
        "device_session_uuid": _unpack_uuid16(data, 96),
        "event_count": u32(112),
        "record_size_bytes": u16(116),
        "supported_flags_mask": u16(118),
        "session_status": u8(120),
        "reserved1_hex": data[121:124].hex(),
        "header_crc16": stored_crc,
        "reserved2_hex": data[126:128].hex(),
        "crc16_computed_placeholder": computed_crc,
        "crc16_valid_placeholder": stored_crc == computed_crc,
    }


def encode_session_trailer_v0(fields: dict) -> bytes:
    buf = bytearray(TRAILER_SIZE)
    mv = memoryview(buf)

    def u8(off: int, val: int) -> None:
        struct.pack_into("<B", mv, off, val)

    def u16(off: int, val: int) -> None:
        struct.pack_into("<H", mv, off, val)

    def u32(off: int, val: int) -> None:
        struct.pack_into("<I", mv, off, val)

    _pack_fixed_ascii(buf, 0, 4, fields["trailer_magic"])
    u16(4, fields["trailer_version"])
    u8(6, fields["schema_version"])
    u8(7, fields["session_status"])
    _pack_uuid16(buf, 8, fields["device_session_uuid"])
    u32(24, fields["final_event_count"])
    u32(28, fields["first_event_seq"])
    u32(32, fields["last_event_seq"])
    u32(36, fields["session_bytes"])
    u32(40, fields["session_crc32_placeholder"])
    u32(44, fields["checkpoint_index"])
    u32(48, fields["checkpoint_offset"])
    u16(52, fields["flags"])
    # 54-55 reserved0, 56-59 reserved1
    crc = crc16_placeholder(bytes(buf[:TRAILER_CRC_COVER_END]))
    u16(TRAILER_CRC_OFFSET, crc)
    # 62-63 reserved2
    return bytes(buf)


def decode_session_trailer_v0(data: bytes) -> dict:
    if len(data) != TRAILER_SIZE:
        raise ValueError(f"invalid trailer length {len(data)} != {TRAILER_SIZE}")
    mv = memoryview(data)

    def u8(off: int) -> int:
        return struct.unpack_from("<B", mv, off)[0]

    def u16(off: int) -> int:
        return struct.unpack_from("<H", mv, off)[0]

    def u32(off: int) -> int:
        return struct.unpack_from("<I", mv, off)[0]

    stored_crc = u16(TRAILER_CRC_OFFSET)
    computed_crc = crc16_placeholder(bytes(data[:TRAILER_CRC_COVER_END]))
    return {
        "trailer_magic": _unpack_fixed_ascii(data, 0, 4),
        "trailer_version": u16(4),
        "schema_version": u8(6),
        "session_status": u8(7),
        "device_session_uuid": _unpack_uuid16(data, 8),
        "final_event_count": u32(24),
        "first_event_seq": u32(28),
        "last_event_seq": u32(32),
        "session_bytes": u32(36),
        "session_crc32_placeholder": u32(40),
        "checkpoint_index": u32(44),
        "checkpoint_offset": u32(48),
        "flags": u16(52),
        "reserved0_hex": data[54:56].hex(),
        "reserved1_hex": data[56:60].hex(),
        "trailer_crc16": stored_crc,
        "reserved2_hex": data[62:64].hex(),
        "crc16_computed_placeholder": computed_crc,
        "crc16_valid_placeholder": stored_crc == computed_crc,
    }


def _load_json(path: Path) -> dict:
    return json.loads(path.read_text())


def _crc16_meta() -> dict:
    return {
        "name": CRC16_PLACEHOLDER_NAME,
        "poly": hex(CRC16_PLACEHOLDER_POLY),
        "init": hex(CRC16_PLACEHOLDER_INIT),
        "refin": CRC16_PLACEHOLDER_REFIN,
        "refout": CRC16_PLACEHOLDER_REFOUT,
        "xorout": hex(CRC16_PLACEHOLDER_XOROUT),
        "final": False,
        "note": "DRAFT placeholder only. Replace when protocol CRC params are frozen.",
    }


def _crc32_meta() -> dict:
    return {
        "name": CRC32_PLACEHOLDER_NAME,
        "poly_reflected": hex(CRC32_PLACEHOLDER_POLY_REFLECTED),
        "init": hex(CRC32_PLACEHOLDER_INIT),
        "refin": True,
        "refout": True,
        "xorout": hex(CRC32_PLACEHOLDER_XOROUT),
        "final": False,
        "note": "DRAFT placeholder only. Replace when session digest params/coverage are frozen.",
    }


def _write_header() -> tuple[bytes, dict]:
    example = _load_json(HEADER_JSON_PATH)
    fields = dict(example["fields"])
    encoded = encode_session_header_v0(fields)
    decoded = decode_session_header_v0(encoded)
    for k, v in fields.items():
        if k == "header_crc16":
            continue
        if decoded[k] != v:
            raise SystemExit(f"header round-trip mismatch for {k}: {decoded[k]!r} != {v!r}")
    HEADER_BIN_PATH.write_bytes(encoded)
    example["bytes_hex"] = encoded.hex()
    example["fields"]["header_crc16"] = decoded["header_crc16"]
    example["crc16_placeholder"] = {**_crc16_meta(), "coverage": "bytes 0-123", "stored_as": "u16 little-endian at bytes 124-125"}
    HEADER_JSON_PATH.write_text(json.dumps(example, indent=2) + "\n")
    return encoded, decoded


def _check_header() -> None:
    example = _load_json(HEADER_JSON_PATH)
    encoded = encode_session_header_v0(example["fields"])
    if not HEADER_BIN_PATH.exists():
        raise SystemExit(f"missing {HEADER_BIN_PATH}; run with --write")
    bin_data = HEADER_BIN_PATH.read_bytes()
    if bin_data != encoded:
        raise SystemExit("header bin does not match encoded JSON fields")
    decoded = decode_session_header_v0(bin_data)
    if not decoded["crc16_valid_placeholder"]:
        raise SystemExit("header placeholder CRC invalid")


def _write_trailer() -> tuple[bytes, dict]:
    example = _load_json(TRAILER_JSON_PATH)
    fields = dict(example["fields"])
    # session_crc32_placeholder is a field in this draft - compute a deterministic
    # placeholder over trailer bytes 0-39 to make the example self-consistent.
    tmp = bytearray(encode_session_trailer_v0(fields))
    # Zero digest field and CRC before computing placeholder digest.
    struct.pack_into("<I", tmp, 40, 0)
    struct.pack_into("<H", tmp, TRAILER_CRC_OFFSET, 0)
    digest = crc32_placeholder(bytes(tmp[:40]))
    fields["session_crc32_placeholder"] = digest
    encoded = encode_session_trailer_v0(fields)
    decoded = decode_session_trailer_v0(encoded)
    for k, v in fields.items():
        if k == "trailer_crc16":
            continue
        if decoded[k] != v:
            raise SystemExit(f"trailer round-trip mismatch for {k}: {decoded[k]!r} != {v!r}")
    TRAILER_BIN_PATH.write_bytes(encoded)
    example["bytes_hex"] = encoded.hex()
    example["fields"]["session_crc32_placeholder"] = decoded["session_crc32_placeholder"]
    example["fields"]["trailer_crc16"] = decoded["trailer_crc16"]
    example["crc16_placeholder"] = {**_crc16_meta(), "coverage": "bytes 0-59", "stored_as": "u16 little-endian at bytes 60-61"}
    example["session_digest_placeholder"] = {
        **_crc32_meta(),
        "coverage": "draft example only: bytes 0-39 with digest+CRC zeroed; NOT protocol-final",
        "stored_as": "u32 little-endian at bytes 40-43",
    }
    TRAILER_JSON_PATH.write_text(json.dumps(example, indent=2) + "\n")
    return encoded, decoded


def _check_trailer() -> None:
    example = _load_json(TRAILER_JSON_PATH)
    fields = dict(example["fields"])
    encoded = encode_session_trailer_v0(fields)
    if not TRAILER_BIN_PATH.exists():
        raise SystemExit(f"missing {TRAILER_BIN_PATH}; run with --write")
    bin_data = TRAILER_BIN_PATH.read_bytes()
    if bin_data != encoded:
        raise SystemExit("trailer bin does not match encoded JSON fields")
    decoded = decode_session_trailer_v0(bin_data)
    if not decoded["crc16_valid_placeholder"]:
        raise SystemExit("trailer placeholder CRC invalid")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--write", action="store_true", help="Write .bin files and update .json bytes_hex/CRCs")
    parser.add_argument("--check", action="store_true", help="Check .bin files match JSON fields")
    args = parser.parse_args()
    if not args.write and not args.check:
        parser.error("specify --write or --check")

    if args.write:
        _, hdec = _write_header()
        _, tdec = _write_trailer()
        print(f"wrote {HEADER_BIN_PATH}")
        print(f"wrote {TRAILER_BIN_PATH}")
        print(f"header_crc16_placeholder={hex(hdec['header_crc16'])}")
        print(f"trailer_crc16_placeholder={hex(tdec['trailer_crc16'])}")
        print(f"session_crc32_placeholder={hex(tdec['session_crc32_placeholder'])}")

    if args.check:
        _check_header()
        _check_trailer()
        print("ok")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Generate draft v0 candidate-event golden bytes.

DRAFT / NOT FROZEN.

This script encodes the draft 64-byte candidate event record from
protocol/schema/v0.md using explicit little-endian field layout.

CRC-16 PARAMETERS ARE PLACEHOLDERS (TBD). Do not treat this CRC as final.
Before Phase 1 release, fix polynomial/init/refin/refout/xorout/check in the
protocol spec and regenerate golden vectors.

Placeholder CRC params used here (documented only for reproducibility):
  name: CRC-16/CCITT-FALSE (placeholder, NOT protocol-final)
  poly: 0x1021
  init: 0xFFFF
  refin: False
  refout: False
  xorout: 0x0000

Usage:
  python3 protocol/golden/generate_v0_candidate_event.py --write
  python3 protocol/golden/generate_v0_candidate_event.py --check
"""

from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
JSON_PATH = HERE / "candidate-event-v0-example.json"
BIN_PATH = HERE / "candidate-event-v0-example.bin"

RECORD_SIZE = 64
CRC_COVER_START = 0
CRC_COVER_END_EXCLUSIVE = 62
CRC_OFFSET = 62

# PLACEHOLDER ONLY - NOT PROTOCOL-FINAL. See module docstring.
CRC16_PLACEHOLDER_NAME = "CRC-16/CCITT-FALSE"
CRC16_PLACEHOLDER_POLY = 0x1021
CRC16_PLACEHOLDER_INIT = 0xFFFF
CRC16_PLACEHOLDER_REFIN = False
CRC16_PLACEHOLDER_REFOUT = False
CRC16_PLACEHOLDER_XOROUT = 0x0000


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


def encode_candidate_event_v0(fields: dict) -> bytes:
    buf = bytearray(RECORD_SIZE)
    mv = memoryview(buf)

    def u8(off: int, val: int) -> None:
        struct.pack_into("<B", mv, off, val)

    def u16(off: int, val: int) -> None:
        struct.pack_into("<H", mv, off, val)

    def i16(off: int, val: int) -> None:
        struct.pack_into("<h", mv, off, val)

    def u32(off: int, val: int) -> None:
        struct.pack_into("<I", mv, off, val)

    def i16x3(off: int, vals: list[int]) -> None:
        for i, v in enumerate(vals):
            i16(off + i * 2, v)

    def u16x3(off: int, vals: list[int]) -> None:
        for i, v in enumerate(vals):
            u16(off + i * 2, v)

    u8(0, fields["schema_version"])
    u8(1, fields["event_flags"])
    u32(2, fields["event_sequence"])
    u32(6, fields["event_start_ms"])
    u16(10, fields["total_event_duration_ms"])
    u16(12, fields["preparation_duration_ms"])
    u16(14, fields["forward_phase_duration_ms"])
    u16(16, fields["follow_through_duration_ms"])
    i16x3(18, fields["peak_gyro_xyz_raw"])
    i16x3(24, fields["peak_accel_xyz_raw"])
    u16x3(30, fields["gyro_rms_xyz_raw"])
    u16x3(36, fields["accel_rms_xyz_raw"])
    u16(42, fields["peak_jerk_proxy_raw"])
    i16x3(44, fields["attitude_delta_xyz_raw"])
    u16(50, fields["audio_envelope_peak_raw"])
    u16(52, fields["audio_transient_band_energy_raw"])
    i16(54, fields["audio_imu_transient_offset_ms"])
    u16(56, fields["post_transient_ringdown_raw"])
    u16(58, fields["pre_event_noise_energy_raw"])
    u16(60, fields["quality_flags"])

    crc = crc16_placeholder(bytes(buf[CRC_COVER_START:CRC_COVER_END_EXCLUSIVE]))
    u16(CRC_OFFSET, crc)
    return bytes(buf)


def decode_candidate_event_v0(data: bytes) -> dict:
    if len(data) != RECORD_SIZE:
        raise ValueError(f"invalid length {len(data)} != {RECORD_SIZE}")
    mv = memoryview(data)

    def u8(off: int) -> int:
        return struct.unpack_from("<B", mv, off)[0]

    def u16(off: int) -> int:
        return struct.unpack_from("<H", mv, off)[0]

    def i16(off: int) -> int:
        return struct.unpack_from("<h", mv, off)[0]

    def u32(off: int) -> int:
        return struct.unpack_from("<I", mv, off)[0]

    def i16x3(off: int) -> list[int]:
        return [i16(off + i * 2) for i in range(3)]

    def u16x3(off: int) -> list[int]:
        return [u16(off + i * 2) for i in range(3)]

    stored_crc = u16(CRC_OFFSET)
    computed_crc = crc16_placeholder(bytes(data[CRC_COVER_START:CRC_COVER_END_EXCLUSIVE]))
    return {
        "schema_version": u8(0),
        "event_flags": u8(1),
        "event_sequence": u32(2),
        "event_start_ms": u32(6),
        "total_event_duration_ms": u16(10),
        "preparation_duration_ms": u16(12),
        "forward_phase_duration_ms": u16(14),
        "follow_through_duration_ms": u16(16),
        "peak_gyro_xyz_raw": i16x3(18),
        "peak_accel_xyz_raw": i16x3(24),
        "gyro_rms_xyz_raw": u16x3(30),
        "accel_rms_xyz_raw": u16x3(36),
        "peak_jerk_proxy_raw": u16(42),
        "attitude_delta_xyz_raw": i16x3(44),
        "audio_envelope_peak_raw": u16(50),
        "audio_transient_band_energy_raw": u16(52),
        "audio_imu_transient_offset_ms": i16(54),
        "post_transient_ringdown_raw": u16(56),
        "pre_event_noise_energy_raw": u16(58),
        "quality_flags": u16(60),
        "crc16": stored_crc,
        "crc16_computed_placeholder": computed_crc,
        "crc16_valid_placeholder": stored_crc == computed_crc,
    }


def load_example() -> dict:
    return json.loads(JSON_PATH.read_text())


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--write", action="store_true", help="Write .bin and update .json bytes_hex/crc16")
    parser.add_argument("--check", action="store_true", help="Check .bin matches JSON fields")
    args = parser.parse_args()
    if not args.write and not args.check:
        parser.error("specify --write or --check")

    example = load_example()
    fields = dict(example["fields"])
    # CRC is computed over bytes 0-61; field in JSON is placeholder.
    encoded = encode_candidate_event_v0(fields)
    decoded = decode_candidate_event_v0(encoded)

    # Sanity: decoded fields (except computed CRC helpers) match input fields.
    for k, v in fields.items():
        if k == "crc16":
            continue
        if decoded[k] != v:
            raise SystemExit(f"round-trip mismatch for {k}: {decoded[k]!r} != {v!r}")

    if args.write:
        BIN_PATH.write_bytes(encoded)
        example["bytes_hex"] = encoded.hex()
        example["fields"]["crc16"] = decoded["crc16"]
        example["crc16_placeholder"] = {
            "name": CRC16_PLACEHOLDER_NAME,
            "poly": hex(CRC16_PLACEHOLDER_POLY),
            "init": hex(CRC16_PLACEHOLDER_INIT),
            "refin": CRC16_PLACEHOLDER_REFIN,
            "refout": CRC16_PLACEHOLDER_REFOUT,
            "xorout": hex(CRC16_PLACEHOLDER_XOROUT),
            "coverage": "bytes 0-61",
            "stored_as": "u16 little-endian at bytes 62-63",
            "final": False,
            "note": "DRAFT placeholder only. Replace when protocol CRC params are frozen.",
        }
        JSON_PATH.write_text(json.dumps(example, indent=2) + "\n")
        print(f"wrote {BIN_PATH}")
        print(f"updated {JSON_PATH}")
        print(f"crc16_placeholder={hex(decoded['crc16'])}")

    if args.check:
        if not BIN_PATH.exists():
            raise SystemExit(f"missing {BIN_PATH}; run with --write")
        bin_data = BIN_PATH.read_bytes()
        if bin_data != encoded:
            raise SystemExit("bin does not match encoded JSON fields")
        decoded_bin = decode_candidate_event_v0(bin_data)
        if not decoded_bin["crc16_valid_placeholder"]:
            raise SystemExit("bin CRC placeholder invalid")
        print("ok")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

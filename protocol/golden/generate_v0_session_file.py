#!/usr/bin/env python3
"""Generate draft v0 session-file golden bytes.

DRAFT / NOT FROZEN.

Composes a draft framed session file using existing draft v0 codecs:
- session_header_v0 (128 bytes, placeholder CRC-16)
- candidate_event_v0 (64 bytes, placeholder CRC-16)
- session_trailer_v0 (64 bytes, placeholder CRC-16/digest)
- checkpoint frame payload (18 bytes, DRAFT/TBD)

Framing matches firmware/storage/session_file.c (DRAFT/TBD):
  [u16 frame_type][u16 payload_len][u32 seq_or_id][payload][u16 payload_crc][u16 frame_crc]
All CRC-16 values are placeholder CRC-16/CCITT-FALSE (NOT protocol-final).
Session digest in trailer is placeholder CRC-32/ISO-HDLC (NOT protocol-final).

Usage:
  python3 protocol/golden/generate_v0_session_file.py --write
  python3 protocol/golden/generate_v0_session_file.py --check
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
JSON_PATH = HERE / "session-file-v0-example.json"
BIN_PATH = HERE / "session-file-v0-example.bin"

# Reuse existing draft codec helpers (DRAFT/TBD, NOT protocol-final).
sys.path.insert(0, str(HERE))
from generate_v0_candidate_event import (  # noqa: E402
    RECORD_SIZE as EVENT_SIZE,
    crc16_placeholder,
    decode_candidate_event_v0,
    encode_candidate_event_v0,
)
from generate_v0_session_header_trailer import (  # noqa: E402
    HEADER_SIZE,
    TRAILER_SIZE,
    crc32_placeholder,
    decode_session_header_v0,
    decode_session_trailer_v0,
    encode_session_header_v0,
    encode_session_trailer_v0,
)

# DRAFT/TBD frame envelope constants (firmware/storage/session_file.h)
FRAME_HEADER_SIZE = 8
FRAME_FOOTER_SIZE = 4
FRAME_OVERHEAD = FRAME_HEADER_SIZE + FRAME_FOOTER_SIZE

FRAME_SESSION_HEADER = 0x0001
FRAME_EVENT_RECORD = 0x0002
FRAME_CHECKPOINT = 0x0003
FRAME_SESSION_TRAILER = 0x0004

CHECKPOINT_PAYLOAD_SIZE = 18


def encode_checkpoint_payload_v0(fields: dict) -> bytes:
    buf = bytearray(CHECKPOINT_PAYLOAD_SIZE)
    struct.pack_into("<B", buf, 0, fields["checkpoint_version"])
    struct.pack_into("<B", buf, 1, fields["flags"])
    struct.pack_into("<I", buf, 2, fields["committed_event_count"])
    struct.pack_into("<I", buf, 6, fields["next_sequence"])
    struct.pack_into("<I", buf, 10, fields["committed_write_pos"])
    struct.pack_into("<I", buf, 14, fields["session_digest_partial"])
    return bytes(buf)


def decode_checkpoint_payload_v0(data: bytes) -> dict:
    if len(data) != CHECKPOINT_PAYLOAD_SIZE:
        raise ValueError(f"invalid checkpoint payload length {len(data)}")
    return {
        "checkpoint_version": struct.unpack_from("<B", data, 0)[0],
        "flags": struct.unpack_from("<B", data, 1)[0],
        "committed_event_count": struct.unpack_from("<I", data, 2)[0],
        "next_sequence": struct.unpack_from("<I", data, 6)[0],
        "committed_write_pos": struct.unpack_from("<I", data, 10)[0],
        "session_digest_partial": struct.unpack_from("<I", data, 14)[0],
    }


def encode_frame(frame_type: int, seq_or_id: int, payload: bytes) -> bytes:
    payload_len = len(payload)
    p = bytearray(FRAME_HEADER_SIZE + payload_len + FRAME_FOOTER_SIZE)
    struct.pack_into("<H", p, 0, frame_type)
    struct.pack_into("<H", p, 2, payload_len)
    struct.pack_into("<I", p, 4, seq_or_id)
    p[FRAME_HEADER_SIZE : FRAME_HEADER_SIZE + payload_len] = payload
    payload_crc = crc16_placeholder(payload)
    struct.pack_into("<H", p, FRAME_HEADER_SIZE + payload_len, payload_crc)
    frame_crc = crc16_placeholder(bytes(p[: FRAME_HEADER_SIZE + payload_len + 2]))
    struct.pack_into("<H", p, FRAME_HEADER_SIZE + payload_len + 2, frame_crc)
    return bytes(p)


def decode_frame(data: bytes, offset: int = 0) -> dict:
    if offset + FRAME_OVERHEAD > len(data):
        raise ValueError("frame too short")
    frame_type = struct.unpack_from("<H", data, offset + 0)[0]
    payload_len = struct.unpack_from("<H", data, offset + 2)[0]
    seq_or_id = struct.unpack_from("<I", data, offset + 4)[0]
    frame_size = FRAME_HEADER_SIZE + payload_len + FRAME_FOOTER_SIZE
    if offset + frame_size > len(data):
        raise ValueError("frame truncated")
    payload = bytes(data[offset + FRAME_HEADER_SIZE : offset + FRAME_HEADER_SIZE + payload_len])
    payload_crc = struct.unpack_from("<H", data, offset + FRAME_HEADER_SIZE + payload_len)[0]
    frame_crc = struct.unpack_from("<H", data, offset + FRAME_HEADER_SIZE + payload_len + 2)[0]
    computed_payload_crc = crc16_placeholder(payload)
    computed_frame_crc = crc16_placeholder(bytes(data[offset : offset + FRAME_HEADER_SIZE + payload_len + 2]))
    return {
        "frame_type": frame_type,
        "payload_len": payload_len,
        "seq_or_id": seq_or_id,
        "payload_hex": payload.hex(),
        "payload_crc": payload_crc,
        "frame_crc": frame_crc,
        "frame_size": frame_size,
        "payload_crc_valid_placeholder": payload_crc == computed_payload_crc,
        "frame_crc_valid_placeholder": frame_crc == computed_frame_crc,
    }


def build_example() -> dict:
    # Consistent 1-event draft session. Values based on existing golden examples
    # where possible; counts/seq adjusted for a single-event session.
    header_fields = {
        "header_magic": "PDSH",
        "header_version": 0,
        "schema_version": 0,
        "protocol_version": 0,
        "firmware_version": "fw0.0.0-draft",
        "feature_algo_version": 1,
        "sensor_profile_id": 1,
        "imu_accel_range_g": 16,
        "imu_gyro_range_dps": 2000,
        "imu_odr_hz": 200,
        "accel_scale_q16": 1048576,
        "gyro_scale_q16": 1048576,
        "accel_rms_scale_q16": 1048576,
        "gyro_rms_scale_q16": 1048576,
        "jerk_scale_q16": 1048576,
        "attitude_delta_scale_q16": 1048576,
        "audio_env_scale_q8": 256,
        "audio_transient_scale_q8": 256,
        "audio_ringdown_scale_q8": 256,
        "audio_noise_scale_q8": 256,
        "axis_map_id": 1,
        "calibration_id": "cal-draft-001",
        "sport_selected": 0,
        "reserved0_hex": "000000",
        "session_start_unix_ms": 1735689600000,
        "device_session_uuid": "01234567-89ab-cdef-0123-456789abcdef",
        "event_count": 1,
        "record_size_bytes": 64,
        "supported_flags_mask": 0,
        "session_status": 1,
        "reserved1_hex": "000000",
        "header_crc16": 0,
        "reserved2_hex": "0000",
    }

    event_fields = {
        "schema_version": 0,
        "event_flags": 0,
        "event_sequence": 1,
        "event_start_ms": 12345,
        "total_event_duration_ms": 420,
        "preparation_duration_ms": 120,
        "forward_phase_duration_ms": 140,
        "follow_through_duration_ms": 160,
        "peak_gyro_xyz_raw": [1000, -200, 300],
        "peak_accel_xyz_raw": [4000, 100, -800],
        "gyro_rms_xyz_raw": [300, 120, 90],
        "accel_rms_xyz_raw": [900, 200, 300],
        "peak_jerk_proxy_raw": 450,
        "attitude_delta_xyz_raw": [10, -5, 20],
        "audio_envelope_peak_raw": 0,
        "audio_transient_band_energy_raw": 0,
        "audio_imu_transient_offset_ms": -32768,
        "post_transient_ringdown_raw": 0,
        "pre_event_noise_energy_raw": 0,
        "quality_flags": 0,
        "crc16": 0,
    }

    trailer_fields = {
        "trailer_magic": "PDST",
        "trailer_version": 0,
        "schema_version": 0,
        "session_status": 1,
        "device_session_uuid": "01234567-89ab-cdef-0123-456789abcdef",
        "final_event_count": 1,
        "first_event_seq": 1,
        "last_event_seq": 1,
        "session_bytes": 0,  # DRAFT/TBD: coverage not protocol-final
        "session_crc32_placeholder": 0,
        "checkpoint_index": 0,
        "checkpoint_offset": 0,
        "flags": 0,
        "reserved0_hex": "0000",
        "reserved1_hex": "00000000",
        "trailer_crc16": 0,
        "reserved2_hex": "0000",
    }

    # Compute frame layout. Checkpoint committed_write_pos is after checkpoint frame.
    header_payload = encode_session_header_v0(header_fields)
    event_payload = encode_candidate_event_v0(event_fields)

    header_frame = encode_frame(FRAME_SESSION_HEADER, 0, header_payload)
    event_frame = encode_frame(FRAME_EVENT_RECORD, event_fields["event_sequence"], event_payload)

    checkpoint_offset = len(header_frame) + len(event_frame)
    checkpoint_frame_size = FRAME_OVERHEAD + CHECKPOINT_PAYLOAD_SIZE
    checkpoint_fields = {
        "checkpoint_version": 0,
        "flags": 0,
        "committed_event_count": 1,
        "next_sequence": 2,
        "committed_write_pos": checkpoint_offset + checkpoint_frame_size,
        "session_digest_partial": 0,
    }
    checkpoint_payload = encode_checkpoint_payload_v0(checkpoint_fields)
    checkpoint_frame = encode_frame(FRAME_CHECKPOINT, checkpoint_fields["committed_event_count"], checkpoint_payload)

    trailer_offset = checkpoint_offset + len(checkpoint_frame)
    trailer_fields["session_bytes"] = trailer_offset + FRAME_OVERHEAD + TRAILER_SIZE  # DRAFT/TBD example
    # Compute draft trailer digest placeholder (same deterministic method as existing trailer generator).
    tmp_trailer = bytearray(encode_session_trailer_v0(trailer_fields))
    struct.pack_into("<I", tmp_trailer, 40, 0)
    struct.pack_into("<H", tmp_trailer, 60, 0)
    trailer_fields["session_crc32_placeholder"] = crc32_placeholder(bytes(tmp_trailer[:40]))
    trailer_payload = encode_session_trailer_v0(trailer_fields)
    trailer_frame = encode_frame(FRAME_SESSION_TRAILER, trailer_fields["final_event_count"], trailer_payload)

    session_bytes = header_frame + event_frame + checkpoint_frame + trailer_frame

    # Refresh decoded CRCs for JSON.
    header_dec = decode_session_header_v0(header_payload)
    event_dec = decode_candidate_event_v0(event_payload)
    trailer_dec = decode_session_trailer_v0(trailer_payload)
    header_fields["header_crc16"] = header_dec["header_crc16"]
    event_fields["crc16"] = event_dec["crc16"]
    trailer_fields["trailer_crc16"] = trailer_dec["trailer_crc16"]

    return {
        "description": "DRAFT example only - NOT a validated/frozen golden vector. Composed session file: header + 1 candidate event + checkpoint + trailer using draft framing and placeholder CRC/digest params. Do not treat as protocol-final.",
        "schema_version": 0,
        "record_type": "session_file",
        "format_status": "DRAFT/TBD/NOT FINAL",
        "bytes_hex": session_bytes.hex(),
        "total_size_bytes": len(session_bytes),
        "frames": [
            {
                "index": 0,
                "type": "SESSION_HEADER",
                "frame_type_id": FRAME_SESSION_HEADER,
                "offset": 0,
                "frame_size": len(header_frame),
                "seq_or_id": 0,
                "payload_size": HEADER_SIZE,
                "payload_record_type": "session_header_v0",
                "fields": header_fields,
            },
            {
                "index": 1,
                "type": "EVENT_RECORD",
                "frame_type_id": FRAME_EVENT_RECORD,
                "offset": len(header_frame),
                "frame_size": len(event_frame),
                "seq_or_id": event_fields["event_sequence"],
                "payload_size": EVENT_SIZE,
                "payload_record_type": "candidate_event_v0",
                "fields": event_fields,
            },
            {
                "index": 2,
                "type": "CHECKPOINT",
                "frame_type_id": FRAME_CHECKPOINT,
                "offset": checkpoint_offset,
                "frame_size": len(checkpoint_frame),
                "seq_or_id": checkpoint_fields["committed_event_count"],
                "payload_size": CHECKPOINT_PAYLOAD_SIZE,
                "payload_record_type": "session_checkpoint_v0",
                "fields": checkpoint_fields,
            },
            {
                "index": 3,
                "type": "SESSION_TRAILER",
                "frame_type_id": FRAME_SESSION_TRAILER,
                "offset": trailer_offset,
                "frame_size": len(trailer_frame),
                "seq_or_id": trailer_fields["final_event_count"],
                "payload_size": TRAILER_SIZE,
                "payload_record_type": "session_trailer_v0",
                "fields": trailer_fields,
            },
        ],
        "notes": [
            "DRAFT/TBD/NOT FINAL: framing, CRC params, digest coverage, and checkpoint semantics are placeholders.",
            "Frame CRC/payload CRC use placeholder CRC-16/CCITT-FALSE, NOT protocol-final.",
            "Session trailer digest uses placeholder CRC-32/ISO-HDLC over draft example coverage, NOT protocol-final.",
            "Composes existing draft codecs/session_file framing; regenerate after any format/CRC freeze.",
        ],
    }


def encode_example(example: dict) -> bytes:
    out = bytearray()
    for fr in example["frames"]:
        if fr["type"] == "SESSION_HEADER":
            payload = encode_session_header_v0(fr["fields"])
        elif fr["type"] == "EVENT_RECORD":
            payload = encode_candidate_event_v0(fr["fields"])
        elif fr["type"] == "CHECKPOINT":
            payload = encode_checkpoint_payload_v0(fr["fields"])
        elif fr["type"] == "SESSION_TRAILER":
            payload = encode_session_trailer_v0(fr["fields"])
        else:
            raise ValueError(f"unknown frame type {fr['type']}")
        out.extend(encode_frame(fr["frame_type_id"], fr["seq_or_id"], payload))
    return bytes(out)


def verify_example(example: dict, data: bytes) -> None:
    if data.hex() != example["bytes_hex"]:
        raise SystemExit("bytes_hex mismatch")
    off = 0
    for fr in example["frames"]:
        dec = decode_frame(data, off)
        if dec["frame_type"] != fr["frame_type_id"]:
            raise SystemExit(f"frame type mismatch at index {fr['index']}")
        if dec["seq_or_id"] != fr["seq_or_id"]:
            raise SystemExit(f"seq_or_id mismatch at index {fr['index']}")
        if dec["frame_size"] != fr["frame_size"]:
            raise SystemExit(f"frame_size mismatch at index {fr['index']}")
        if not dec["payload_crc_valid_placeholder"] or not dec["frame_crc_valid_placeholder"]:
            raise SystemExit(f"CRC placeholder invalid at index {fr['index']}")
        payload = bytes.fromhex(dec["payload_hex"])
        if fr["type"] == "SESSION_HEADER":
            got = decode_session_header_v0(payload)
        elif fr["type"] == "EVENT_RECORD":
            got = decode_candidate_event_v0(payload)
        elif fr["type"] == "CHECKPOINT":
            got = decode_checkpoint_payload_v0(payload)
        elif fr["type"] == "SESSION_TRAILER":
            got = decode_session_trailer_v0(payload)
        else:
            raise SystemExit(f"unknown frame type {fr['type']}")
        for k, v in fr["fields"].items():
            if k in ("header_crc16", "crc16", "trailer_crc16"):
                continue
            if k not in got:
                raise SystemExit(f"missing decoded field {k} at index {fr['index']}")
            if got[k] != v:
                raise SystemExit(f"field mismatch {k} at index {fr['index']}: {got[k]!r} != {v!r}")
        off += dec["frame_size"]
    if off != len(data):
        raise SystemExit(f"trailing bytes: {len(data) - off}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--write", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if not args.write and not args.check:
        parser.error("specify --write or --check")

    example = build_example()
    encoded = encode_example(example)
    example["bytes_hex"] = encoded.hex()
    example["total_size_bytes"] = len(encoded)
    # Update frame sizes/offsets from actual encoding.
    off = 0
    for fr in example["frames"]:
        if fr["type"] == "SESSION_HEADER":
            payload = encode_session_header_v0(fr["fields"])
        elif fr["type"] == "EVENT_RECORD":
            payload = encode_candidate_event_v0(fr["fields"])
        elif fr["type"] == "CHECKPOINT":
            payload = encode_checkpoint_payload_v0(fr["fields"])
        else:
            payload = encode_session_trailer_v0(fr["fields"])
        frame = encode_frame(fr["frame_type_id"], fr["seq_or_id"], payload)
        fr["offset"] = off
        fr["frame_size"] = len(frame)
        off += len(frame)

    verify_example(example, encoded)

    if args.write:
        BIN_PATH.write_bytes(encoded)
        JSON_PATH.write_text(json.dumps(example, indent=2) + "\n")
        print(f"wrote {BIN_PATH}")
        print(f"updated {JSON_PATH}")
        print(f"total_size_bytes={len(encoded)}")
    if args.check:
        if not BIN_PATH.exists():
            raise SystemExit(f"missing {BIN_PATH}; run with --write")
        bin_data = BIN_PATH.read_bytes()
        if bin_data != encoded:
            raise SystemExit("bin does not match encoded example")
        verify_example(example, bin_data)
        print("ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

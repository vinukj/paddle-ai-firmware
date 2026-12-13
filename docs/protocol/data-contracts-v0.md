# Data Contracts v0 — Real Device/App Paths vs Demo Scaffolding (DRAFT)

**Status:** DRAFT / NOT FROZEN / NOT PROTOCOL-FINAL.  
**Scope:** protocol/docs audit for device->phone ingestion and analytics contracts.  
**Rule:** No synthetic/dummy data in the real ingestion path. Synthetic fixtures exist only as draft golden/parity vectors and must be labeled as such.

## 1) Real device data path (source-of-truth contracts)

The real device data path is the append-only session record persisted by firmware and later synced/decoded by phone/tooling:

`session header (session_header_v0, 128B)` + `N x candidate event (candidate_event_v0, 64B)` + `checkpoint frame(s) (18B payload, DRAFT)` + `session trailer (session_trailer_v0, 64B)`, wrapped in session-file frames.

Authoritative draft contract sources (must agree):
- Schema/semantics: `protocol/schema/v0.md`
- Golden fixtures (synthetic parity fixtures only): `protocol/golden/session-file-v0-example.{bin,json}`, `session-header-v0-example.*`, `session-trailer-v0-example.*`, `candidate-event-v0-example.*`
- Firmware codec/storage framing: `firmware/protocol/session_header_v0.{h,c}`, `firmware/protocol/session_trailer_v0.{h,c}`, `firmware/protocol/candidate_event_v0.{h,c}`, `firmware/storage/session_file.{h,c}`
- Cross-check harnesses: `protocol/tests/test_session_file_v0.py`, `protocol/tests/test_session_header_trailer_v0.py`, `protocol/tests/test_candidate_event_v0.py`, `test/native/test_session_file_v0.c`

### 1.1 Common encoding rules (DRAFT)
- Endianness: little-endian for all multi-byte integers.
- No native struct dumps / no implicit padding.
- CRC/digest parameters are **DRAFT placeholders (NOT protocol-final)**:
  - CRC-16 placeholder: CRC-16/CCITT-FALSE (`poly=0x1021, init=0xFFFF, refin/refout=false, xorout=0x0000`) used for header/event/trailer/frame payload/frame CRC fields in draft fixtures/code.
  - Session digest placeholder: CRC-32/ISO-HDLC over draft trailer bytes `0..39` with digest+trailer CRC field zeroed (DRAFT/TBD coverage).
- Unknown/unsupported versions or invalid CRC must fail safely (reject/corrupt path), never silently accepted.

### 1.2 `candidate_event_v0` (64 bytes, DRAFT)
Grounded in `protocol/schema/v0.md` and `firmware/protocol/candidate_event_v0.h`.

| Off | Bytes | Field | Type/enc | Unit/scale | Notes |
|---:|---:|---|---|---|---|
| 0 | 1 | schema_version | u8 | — | DRAFT (`0` in fixtures). |
| 1 | 1 | event_flags | u8 | bitset | DRAFT/TBD meanings. |
| 2 | 4 | event_sequence | u32 LE | sequence | Monotonic per session; dedupe key component. |
| 6 | 4 | event_start_ms | u32 LE | ms since session start | Monotonic session-relative; wrap policy TBD. |
| 10 | 2 | total_event_duration_ms | u16 LE | ms | |
| 12 | 2 | preparation_duration_ms | u16 LE | ms | Semantics/name TBD (`t_peak_or_prep_ms` in schema table). |
| 14 | 2 | forward_phase_duration_ms | u16 LE | ms | Algorithm-defined. |
| 16 | 2 | follow_through_duration_ms | u16 LE | ms | Algorithm-defined. |
| 18 | 6 | peak_gyro_xyz[3] | 3xi16 LE | TBD / declared in session header | Raw sensor-domain units per header scales (NOT frozen). |
| 24 | 6 | peak_accel_xyz[3] | 3xi16 LE | TBD / declared in session header | |
| 30 | 6 | gyro_rms_xyz[3] | 3xu16 LE | TBD / declared in session header | |
| 36 | 6 | accel_rms_xyz[3] | 3xu16 LE | TBD / declared in session header | |
| 42 | 2 | peak_jerk_proxy_raw | u16 LE | TBD / declared in session header | |
| 44 | 6 | attitude_delta_xyz[3] | 3xi16 LE | TBD / declared in session header | Relative delta; invalid when fusion unreliable (flag TBD). |
| 50 | 2 | audio_envelope_peak_raw | u16 LE | TBD / declared in session header | Reserved/zero with flag when unavailable. |
| 52 | 2 | audio_transient_band_energy_raw | u16 LE | TBD / declared in session header | Reserved/zero with flag when unavailable. |
| 54 | 2 | audio_imu_transient_offset_ms | i16 LE | ms relative to event start | Sentinel TBD. |
| 56 | 2 | post_transient_ringdown_raw | u16 LE | TBD / declared in session header | |
| 58 | 2 | pre_event_noise_energy_raw | u16 LE | TBD / declared in session header | |
| 60 | 2 | quality_flags | u16 LE | bitset | DRAFT/TBD meanings. |
| 62 | 2 | crc16 | u16 LE | — | CRC-16 placeholder over bytes 0..61 (NOT protocol-final). |

Semantics/invariants:
- Record is a device observation (candidate event), not ground-truth stroke label.
- `event_sequence` unique within `(device_session_uuid, session)`; used for resume/dedupe.
- Unknown flag bits preserved/ignored unless marked critical in a future frozen revision.

### 1.3 `session_header_v0` (128 bytes, DRAFT)
Grounded in `protocol/schema/v0.md` and `firmware/protocol/session_header_v0.h`.

Key fields (offsets/sizes per schema/header struct):
- `0..3` magic `PDSH` (4 ASCII), `4..5` header_version u16, `6` schema_version u8, `7` protocol_version u8 (DRAFT/TBD).
- `8..23` firmware_version (16B fixed UTF-8, null-padded).
- `24..25` feature_algo_version u16, `26..27` sensor_profile_id u16.
- `28..33` imu ranges/ODR: accel_range_g u16, gyro_range_dps u16, imu_odr_hz u16 (TBD/declared by measurement).
- `34..57` scale fields (u32 Q16.16 placeholders for accel/gyro/rms/jerk/attitude; DRAFT/TBD).
- `58..65` audio scale fields (u16 Q8.8 placeholders; DRAFT/TBD).
- `66..67` axis_map_id u16, `68..83` calibration_id (16B UTF-8 null-padded).
- `84` sport_selected u8, `85..87` reserved0 zero.
- `88..95` session_start_unix_ms u64 LE (DRAFT/TBD; device wall clock not authoritative).
- `96..111` device_session_uuid (16 raw bytes).
- `112..115` event_count u32, `116..117` record_size_bytes u16 (64 expected), `118..119` supported_flags_mask u16.
- `120` session_status u8 (draft enum), `121..123` reserved1 zero.
- `124..125` header_crc16 u16 LE placeholder over bytes 0..123.
- `126..127` reserved2 zero.

Semantics/invariants:
- Header identifies schema/firmware/profile/scale metadata needed to interpret event records.
- Physical scales/units are DRAFT placeholders until Phase 0 measurements freeze them.
- Readers must reject unknown magic/version/layout incompatibility.

### 1.4 `session_trailer_v0` (64 bytes, DRAFT)
Grounded in `protocol/schema/v0.md` and `firmware/protocol/session_trailer_v0.h`.

- `0..3` magic `PDST`, `4..5` trailer_version u16, `6` schema_version u8, `7` session_status u8.
- `8..23` device_session_uuid (16 raw bytes) — must match header.
- `24..27` final_event_count u32, `28..31` first_event_seq u32, `32..35` last_event_seq u32.
- `36..39` session_bytes u32 (DRAFT/TBD coverage meaning).
- `40..43` session_crc32_placeholder u32 (DRAFT/NOT FINAL digest field).
- `44..47` checkpoint_index u32, `48..51` checkpoint_offset u32 (DRAFT/TBD).
- `52..53` flags u16, `54..55` reserved0, `56..59` reserved1.
- `60..61` trailer_crc16 u16 LE placeholder over bytes 0..59.
- `62..63` reserved2.

Semantics/invariants:
- Trailer/checkpoint supports recovery/complete-incomplete status; missing/invalid trailer means incomplete/truncated session must be surfaced.
- `session_crc32_placeholder` and coverage are NOT FINAL; do not treat as security/authentication.

### 1.5 `session_file_v0` framing (DRAFT)
Grounded in `firmware/storage/session_file.h/.c`, `protocol/golden/generate_v0_session_file.py`, `docs/protocol/session-file-v0-golden.md`.

Frame envelope (little-endian):
`[u16 frame_type][u16 payload_len][u32 seq_or_id][payload bytes][u16 payload_crc16_placeholder][u16 frame_crc16_placeholder]`

- `frame_crc16_placeholder` covers bytes `[frame_type .. payload_crc]` (header+payload+payload_crc), i.e. all frame bytes except trailing frame_crc field.
- `payload_crc16_placeholder` covers payload bytes only.
- Frame types (DRAFT): `0x0001 SESSION_HEADER`, `0x0002 EVENT_RECORD`, `0x0003 CHECKPOINT`, `0x0004 SESSION_TRAILER`.
- `seq_or_id` semantics (DRAFT, per golden/code): header=0, event=event_sequence, checkpoint=committed_event_count, trailer=final_event_count.

Checkpoint payload (18 bytes, DRAFT/TBD, per `session_file.h`/generator):
- `0` u8 checkpoint_version
- `1` u8 flags
- `2..5` u32 committed_event_count
- `6..9` u32 next_sequence
- `10..13` u32 committed_write_pos (region/file-relative commit boundary, DRAFT/TBD)
- `14..17` u32 session_digest_partial (placeholder)

Recovery semantics (DRAFT, code-observed): linear scan validates frame/payload CRC; stops on erased/invalid/torn tail; restores committed checkpoint/trailer state; never overwrites committed data.

## 2) Mock/demo transport scaffolding (NOT real ingestion path)

These paths exist for debug/demo/bring-up. They must not be treated as real session ingestion, analytics source-of-truth, or protocol-final contracts.

### 2.1 Mobile debug BLE sync demo (mock transport)
- `mobile` debug screen uses `FakeBleGattClient` + draft `session-file-v0` golden bytes (`docs/mvp-demo-walkthrough.md`).
- Purpose: exercise UI/sync orchestration logic only.
- Not evidence of physical BLE, MTU, permissions, real device sync, or real captured data.

### 2.2 Live BLE demo notify packets (real radio packets, demo contract)
Source: `src/ble_gatt_demo.cpp` (device) and `mobile/lib/presentation/screens/live_ble_screen.dart` (app consumer).  
Transport: BLE GATT notify on `PADDLE_BLE_UUID_CHAR_DATA_CHUNK` (`00000005-...`) with fixed 20-byte payloads.  
This is **demo/scaffolding**, not session-file transfer and not the durable ingestion path.

#### Type 1 — Live IMU + mic RMS (20 bytes, DRAFT demo)
Emitted every ~20 ms when connected (code: `delay(2)` loop, sample gated by `now-last>=20`).

| Off | Bytes | Field | Type/LE | Unit | Notes |
|---:|---:|---|---|---|---|
| 0 | 1 | packet_type | u8 | — | `1` = live IMU+mic sample. |
| 1 | 4 | timestamp_ms | u32 LE | ms | `millis()` at sample. |
| 5 | 2 | accel_x_mg | i16 LE | milli-g | `readFloatAccelX()*1000` truncated to int16. |
| 7 | 2 | accel_y_mg | i16 LE | milli-g | same. |
| 9 | 2 | accel_z_mg | i16 LE | milli-g | same. |
| 11 | 2 | gyro_x_mdps | i16 LE | milli-deg/s | `readFloatGyroX()*1000` truncated to int16. |
| 13 | 2 | gyro_y_mdps | i16 LE | milli-deg/s | same. |
| 15 | 2 | gyro_z_mdps | i16 LE | milli-deg/s | same. |
| 17 | 2 | seq | u16 LE | counter | Demo packet counter (`g_seq++`), wraps u16. |
| 19 | 1 | mic_rms_u8 | u8 | scaled 0..255 | RMS of last PDM window scaled by `/64`, clamped to 255; `0` when mic unavailable/silence. |

No CRC/version field; receiver should treat as best-effort live telemetry only.

#### Type 2 — Event metric demo packet (20 bytes, DRAFT demo)
Emitted when connected and `session_file` committed event count increases (`info.event_count != g_lastEventCount`).

| Off | Bytes | Field | Type/LE | Unit | Notes |
|---:|---:|---|---|---|---|
| 0 | 1 | packet_type | u8 | — | `2` = event metric demo packet. |
| 1 | 4 | timestamp_ms | u32 LE | ms | `millis()` at emit. |
| 5 | 2 | event_count_lo16 | u16 LE | count | `info.event_count & 0xFFFF` (truncated). |
| 7 | 2 | peak_ax_abs_mg_snapshot | u16 LE | milli-g (abs) | `abs(ax)` of current sample at emit, **not** persisted event peak. |
| 9 | 2 | peak_ay_abs_mg_snapshot | u16 LE | milli-g (abs) | same. |
| 11 | 2 | peak_az_abs_mg_snapshot | u16 LE | milli-g (abs) | same. |
| 13 | 2 | peak_gx_abs_mdps_snapshot | u16 LE | milli-deg/s (abs) | `abs(gx)` of current sample at emit. |
| 15 | 2 | mic_peak_u16 | u16 LE | PCM16 abs units | Max abs PCM16 sample in last PDM window. |
| 17 | 1 | mic_rms_u8 | u8 | scaled 0..255 | Same scaling as type 1. |
| 18 | 1 | flags | u8 bitset | — | bit0=`imu_hit` (always set in code), bit1=`mic_confirmed` (`micPeak>=1200 || micRms>=25`, DRAFT/TBD threshold), others 0. |
| 19 | 1 | reserved | u8 | — | Set to `1` in code (DRAFT). |

No CRC/version field; not idempotent sync record; not a substitute for `candidate_event_v0` session-file record.

## 3) Explicit no-synthetic/dummy-data rule

- Real ingestion path (session file -> decode/verify -> app analytics): must use real device-captured records/sessions. No synthetic/dummy event payloads may be injected as real data.
- Synthetic data is allowed only for labeled draft golden/parity fixtures and tests (`protocol/golden/*`, test harnesses). These fixtures are not real user sessions and not field evidence.
- Demo/live BLE packets are telemetry scaffolding for bring-up UI; they are not persisted analytics truth and must not be promoted to real ingestion without frozen contract + integrity rules.

## 4) Contract mismatches / risks (for firmware/mobile lanes)

1. **BLE characteristic contract collision (high):** `src/ble_gatt_demo.cpp` reuses `PADDLE_BLE_UUID_CHAR_DATA_CHUNK` (`...0005`) for live demo type 1/2 notify packets (fixed 20B, no framing), while `docs/hardware/ble-gatt-stub.md` / BLE stub define DATA_CHUNK for draft session-file chunk transfer (`paddle_ble_data_chunk_t`, CRC/header semantics). Same UUID, incompatible payload contract. Mobile/firmware must not assume one parser fits both.
2. **Type 2 "peak" semantics are snapshot-at-emit (medium):** `src/ble_gatt_demo.cpp` populates type 2 accel/gyro "peak" fields from current sample absolute values at emit time, not from the persisted candidate event record/window peak. Field names in code/comments can mislead analytics/UI.
3. **Event count truncation (medium):** type 2 sends `event_count & 0xFFFF` (u16) while session_file uses u32 counts.
4. **No integrity/versioning on live demo packets (medium):** type 1/2 have no schema version, no CRC, no session/device identity, no dedupe cursor. Acceptable only for demo telemetry; unsafe for ingestion.
5. **Demo mic threshold is hardcoded DRAFT (low/medium):** `mic_confirmed` uses hardcoded `micPeak>=1200 || micRms>=25` in demo code; not a frozen/calibrated contract.
6. **Docs gap before this audit (doc):** live type 1/2 packet layouts were not documented in protocol/docs; BLE stub doc did not distinguish live demo stream from session-file sync. This file + ble-gatt-stub update addresses documentation; code/protocol freeze still TBD.

## 5) Freeze gates (still required)

Before claiming v0 compatibility: freeze CRC/digest params+coverage, freeze header/trailer/checkpoint/frame byte layouts, freeze unit/scales/flag semantics, add finalized golden vectors (including corrupt cases), and separate/demo-version live telemetry contract or move it to a dedicated characteristic with explicit versioning.

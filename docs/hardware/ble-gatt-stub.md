# BLE GATT Stub — Phase 2 Prep (Draft)

**Date:** 2026-12-03  
**Status:** Draft stub only; no real BLE stack integrated  
**Scope:** `firmware/ble/`  
**References:** `docs/paddle.md` §6 (BLE protocol and loss-safe sync), §5, §10; `docs/plans/firmware-phase0-1-plan.md` Phase 0 BLE/concurrency spike and Phase 2 awareness.

## Real data path vs demo/scaffolding (READ FIRST)

- **Real device data path (target ingestion/analytics):** on-device session persistence as framed `session_file_v0` bytes (`session_header_v0` + `candidate_event_v0` records + checkpoint + `session_trailer_v0`) synced/decoded with integrity checks. This is the only path that may feed real analytics. **No synthetic/dummy data is allowed in real ingestion path.** See [`../protocol/data-contracts-v0.md`](../protocol/data-contracts-v0.md).
- **Mock/demo transport scaffolding:** (a) mobile debug sync demo uses `FakeBleGattClient` + draft session-file golden bytes (UI/orchestration only, not physical BLE/real data); (b) `src/ble_gatt_demo.cpp` live notify stream emits fixed 20-byte type 1/2 packets on the DATA_CHUNK characteristic for bring-up UI (no CRC/version/session identity; not durable ingestion). Do not treat demo packets as session-file sync or analytics truth.
- **Contract collision to resolve before freeze:** the demo live stream reuses `PADDLE_BLE_UUID_CHAR_DATA_CHUNK` for type 1/2 telemetry while this stub reserves DATA_CHUNK for draft session-file chunk transfer. Same UUID, incompatible payload contract (DRAFT/TBD).

## Files

- `firmware/ble/ble_gatt.h` — draft GATT UUID placeholders, GATT service/characteristic descriptor placeholders, device info skeleton, session index entry/query/page structs, transfer/status enums, draft session index serialization/deserialization placeholders, DRAFT/TBD Phase 2 transfer control/data chunk request-response structures + validation helpers, DRAFT/TBD transfer source kind metadata (`RAM`/`session_file`), and DRAFT/TBD helper to populate a session index entry from `session_file`/recorder metadata (RAM-backed).
- `firmware/ble/ble_service.h` — non-blocking BLE service interface: init/advertise/poll/status, device info/session index/transfer snapshots, DRAFT/TBD session index paging over the in-RAM snapshot, non-blocking GATT service placeholders, draft GATT read/notify/write handler stubs, DRAFT/TBD transfer control/data chunk handlers, DRAFT/TBD non-blocking chunk-source attach/detach/validate APIs for RAM and `session_file` committed-byte buffers, and DRAFT/TBD session index upsert/find helpers (`upsert_entry`, `upsert_from_session_file`, `find_entry` by `session_id`).
- `firmware/ble/ble_service.c` — stub implementation with placeholder state, draft GATT service descriptor table, bounds-checked session index serialize/deserialize placeholders, non-blocking GATT read/notify/write handler stubs, DRAFT/TBD MTU-aware chunk sizing, draft notify outbox/backpressure state, bounded non-blocking poll pacing, DRAFT/TBD transfer control/chunk handlers with bounds-checked non-blocking state transitions, DRAFT/TBD RAM/session_file-backed source attachment, resume-cursor bounds validation, draft CRC-16 chunk serving, and DRAFT/TBD bounded session index entry upsert into the RAM-backed BLE service snapshot. No radio/stack dependency.
- `firmware/ble/ble_session_index.c` — DRAFT/TBD helpers that populate BLE session index entries from `session_file`/recorder metadata (RAM-backed): reads header/info/trailer metadata, maps draft state/digest/sequence fields with bounds checks, and can upsert into the BLE service snapshot via `paddle_ble_session_index_upsert_entry`.
- `firmware/storage/session_file.h` — DRAFT/TBD session file struct tag named (`struct paddle_session_file`) for forward-declaration compatibility with BLE source attach APIs.
- `firmware/ble/ble_service_smoke_test.c` — host C smoke test for stub API, GATT descriptor placeholders, and DRAFT/TBD session index paging.
- `firmware/tests/test_ble_gatt_session_index.c` — host cc smoke tests for draft session index serialization/deserialization bounds and GATT read/notify/write handler stub behavior.
- `firmware/tests/test_ble_transfer_control.c` — host cc smoke tests for DRAFT/TBD transfer control/data chunk structures, bounds-checked handlers, and non-blocking resume/chunk/ack/delete state transitions.
- `firmware/tests/test_ble_transfer_chunk_source.c` — host cc smoke tests for DRAFT/TBD RAM/session_file-backed chunk source attach, bounds/resume-cursor validation, and draft CRC chunk serving.
- `firmware/tests/test_ble_notify_mtu_outbox.c` — host cc smoke tests for DRAFT/TBD MTU-aware max chunk sizing, notify queue/outbox placeholder, backpressure/error status, and bounded non-blocking poll behavior.
- `firmware/tests/test_ble_sync_e2e.c` — host cc end-to-end smoke test for DRAFT/TBD BLE sync stub flow: attach RAM/session_file source, request chunk, build chunk, enqueue notify/outbox, poll drain, chunk ack through commit, commit ack, and delete guard.
- `firmware/tests/test_ble_session_index_from_session_file.c` — host cc smoke tests for DRAFT/TBD BLE session index population from session_file/recorder metadata (RAM-backed): bounds/invalid args, header/info/trailer mapping, and bounded upsert into BLE service snapshot.
- `firmware/tests/test_ble_session_index_paging.c` — host cc smoke tests for DRAFT/TBD session index paging over the in-RAM snapshot: bounds/invalid args, offset/entry_count/has_more behavior, and include_synced filtering semantics.
- `firmware/tests/test_ble_session_index_find.c` — host cc smoke tests for DRAFT/TBD session index lookup by `session_id` in the in-RAM BLE service snapshot (bounds-checked; invalid args/uninitialized/zero-id/not-found/found-copy cases).

## Live demo BLE notify packets (DRAFT demo transport scaffolding, NOT session sync)

Grounded in `src/ble_gatt_demo.cpp` (device emitter) and `mobile/lib/presentation/screens/live_ble_screen.dart` (consumer). These packets are **not** `session_file_v0` frames/chunks and have **no CRC, no schema version, no device/session identity, no dedupe cursor**. Best-effort telemetry only; no synthetic/dummy data is injected into real ingestion path by this contract.

- Characteristic: `PADDLE_BLE_UUID_CHAR_DATA_CHUNK` (`00000005-5044-4c45-8000-000000000000`) notify, fixed 20-byte payload.
- Endianness: little-endian.

### Type 1 — live IMU + mic RMS (packet_type=0x01, 20 bytes)
Emitted ~50 Hz when connected (`now-last>=20ms`).

| Off | Bytes | Field | Type | Unit | Notes |
|---:|---:|---|---|---|---|
| 0 | 1 | packet_type | u8 | — | `1`. |
| 1 | 4 | timestamp_ms | u32 LE | ms | `millis()`. |
| 5 | 2 | accel_x_mg | i16 LE | milli-g | `readFloatAccelX()*1000` (int16 truncation). |
| 7 | 2 | accel_y_mg | i16 LE | milli-g | same. |
| 9 | 2 | accel_z_mg | i16 LE | milli-g | same. |
| 11 | 2 | gyro_x_mdps | i16 LE | milli-deg/s | `readFloatGyroX()*1000`. |
| 13 | 2 | gyro_y_mdps | i16 LE | milli-deg/s | same. |
| 15 | 2 | gyro_z_mdps | i16 LE | milli-deg/s | same. |
| 17 | 2 | seq | u16 LE | counter | demo packet counter; wraps. |
| 19 | 1 | mic_rms_u8 | u8 | 0..255 scaled | PDM RMS scaled (`rms/64`, clamped 255); 0 if unavailable/silence. |

### Type 2 — event metric demo packet (packet_type=0x02, 20 bytes)
Emitted when `session_file` committed event count increases.

| Off | Bytes | Field | Type | Unit | Notes |
|---:|---:|---|---|---|---|
| 0 | 1 | packet_type | u8 | — | `2`. |
| 1 | 4 | timestamp_ms | u32 LE | ms | `millis()` at emit. |
| 5 | 2 | event_count_lo16 | u16 LE | count | `event_count & 0xFFFF` (truncated from u32). |
| 7 | 2 | peak_ax_abs_mg_snapshot | u16 LE | abs milli-g | `abs(ax)` current sample at emit; **NOT** persisted candidate-event peak. |
| 9 | 2 | peak_ay_abs_mg_snapshot | u16 LE | abs milli-g | same. |
| 11 | 2 | peak_az_abs_mg_snapshot | u16 LE | abs milli-g | same. |
| 13 | 2 | peak_gx_abs_mdps_snapshot | u16 LE | abs milli-deg/s | `abs(gx)` current sample at emit. |
| 15 | 2 | mic_peak_u16 | u16 LE | PCM16 abs units | max abs PCM16 in last PDM window. |
| 17 | 1 | mic_rms_u8 | u8 | 0..255 scaled | same scaling as type 1. |
| 18 | 1 | flags | u8 bitset | — | bit0=`imu_hit` (set), bit1=`mic_confirmed` (DRAFT threshold `micPeak>=1200 || micRms>=25`), others 0. |
| 19 | 1 | reserved | u8 | — | `1` in code (DRAFT). |

**Mismatches/risk:** reuses DATA_CHUNK UUID (conflicts with session-file transfer contract); type 2 fields are snapshot values named as "peak"; event_count truncated to u16; no integrity/dedupe. Keep isolated from real ingestion path.

## GATT Capabilities Mapped (draft)

Per `docs/paddle.md` §6 required capabilities:

| Capability | Stub representation | TODO |
|---|---|---|
| Device information | `paddle_ble_device_info_t`, capability flag placeholders, `PADDLE_BLE_UUID_CHAR_DEVICE_INFO` | Populate from build/board/battery/capabilities; freeze fixed-byte encoding and endianness. |
| Session index | `paddle_ble_session_index_entry_t`, `paddle_ble_session_index_t`, `paddle_ble_session_index_query_t`, `paddle_ble_session_index_page_t`, `PADDLE_BLE_UUID_CHAR_SESSION_INDEX` | DRAFT/TBD paging implemented over in-RAM snapshot (`paddle_ble_get_session_index_page`): bounds-checked, echoes offset into full stored list, copies matching entries, reports `has_more`; `include_synced==false` skips synced entries (filter/cursor semantics TBD). TODO(Phase 2/protocol): back by journal metadata, freeze paging/filter/cursor semantics, immutable digest, serialization/version/CRC. |
| Session index serialization/deserialization | `paddle_ble_session_index_entry_serialize/deserialize`, `paddle_ble_session_index_page_serialize/deserialize`, `paddle_ble_session_index_query_validate` | DRAFT/TBD layout, version tags, and checksum placeholder; freeze byte layout/endianness/checksum in protocol/ before sync. |
| Session index population (RAM-backed) | `paddle_ble_session_index_entry_from_session_file`, `paddle_ble_session_index_upsert_entry`, `paddle_ble_session_index_upsert_from_session_file` | DRAFT/TBD: populate BLE session index entries from `session_file`/recorder metadata (RAM-backed session_file buffer). Reads header/info/trailer metadata; maps session_id/start_ms/event_count/byte_length/sequence/state/digest placeholders with bounds checks. Upsert is bounded by `PADDLE_BLE_MAX_SESSION_INDEX` and replaces by session_id. TODO(protocol/storage): freeze session_id/digest/time/state semantics and back by journal/recorder metadata. |
| Session index lookup (RAM-backed) | `paddle_ble_session_index_find_entry` | DRAFT/TBD: bounds-checked linear lookup by `session_id` in the in-RAM BLE service snapshot; copies matching entry to caller-provided out. Returns not-found/invalid without blocking. TODO(protocol/storage): back by journal metadata and define lookup/index semantics. |
| Transfer control | `paddle_ble_transfer_status_t`, `paddle_ble_transfer_control_request_t`, `paddle_ble_transfer_control_response_t`, `paddle_ble_transfer_handle_control`, `PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL` | DRAFT/TBD command/response structures and bounds-checked non-blocking handlers for select/resume/chunk request/chunk ack/phone commit ACK/delete/pause/cancel. TODO(protocol): freeze layout, auth, cursor semantics, retry/backoff, and error mapping. |
| Chunk source attach (RAM/session_file) | `paddle_ble_transfer_attach_ram_source`, `paddle_ble_transfer_attach_session_file_source`, `paddle_ble_transfer_detach_source`, `paddle_ble_transfer_validate_resume_cursor` | DRAFT/TBD non-blocking source attachment for immutable RAM buffers and `session_file` committed-byte buffers (`buf[0..committed_pos)`). No copy/ownership; pointers must remain valid while attached. TODO(protocol/storage): define authoritative readable range, session digest coverage, and journal-backed source binding. |
| Data characteristic(s) | `paddle_ble_data_chunk_header_t`, `paddle_ble_data_chunk_t`, `paddle_ble_transfer_build_chunk`, `PADDLE_BLE_UUID_CHAR_DATA_CHUNK` | DRAFT/TBD chunk header/payload/CRC request-response structures and bounds-checked non-blocking chunk builder. MTU-aware effective chunk sizing clamps requested/default chunk payload by negotiated ATT MTU-3 (or permissive stub cap when MTU unknown). Serves from explicit source or attached RAM/session_file source; validates bounds/resume cursor against servable range; computes draft CRC-16/CCITT-FALSE placeholder per chunk payload. TODO(protocol): freeze chunk header, per-chunk CRC coverage, whole-session digest, MTU-derived size, and idempotent resume by `(device_id, session_id, event_sequence)`. |
| Status/errors | `paddle_ble_error_t`, `PADDLE_BLE_UUID_CHAR_STATUS_ERROR` | DRAFT/TBD includes `PADDLE_BLE_ERR_BACKPRESSURE` for notify outbox backpressure; map to protocol error codes and GATT behavior. |
| GATT read/notify/write handlers | `paddle_ble_gatt_handle_read`, `paddle_ble_gatt_handle_notify`, `paddle_ble_gatt_handle_write` | DRAFT non-blocking stubs; notify validates MTU-aware payload bounds and enqueues into bounded draft outbox (backpressure returns `PADDLE_BLE_GATT_STATUS_QUEUE_FULL`). TRANSFER_CONTROL write decodes draft fixed-layout request when payload matches and dispatches to transfer handler. TODO(Phase 2): bind to selected stack callbacks, enforce CCCD/auth/MTU, and map ATT errors after Phase 0 spike. |
| Notify outbox / pacing / backpressure | `paddle_ble_notify_outbox_status_t`, `paddle_ble_notify_outbox_get_status`, `paddle_ble_notify_outbox_peek/pop`, `paddle_ble_gatt_poll`, `paddle_ble_poll` | DRAFT/TBD bounded notify queue/outbox placeholder. `paddle_ble_gatt_poll` drains at most one queued item per poll when connected (placeholder pacing) and clears backpressure error when space is available. Disconnected retention/drop policy is TBD and must be frozen in protocol/. |

## BLE Stack Selection (TODO, Phase 0 gate)

Do **not** pick a final stack in this stub. Phase 0 must bench:

- **Adafruit Bluefruit nRF52** — likely good nRF52 GATT server support; verify compatibility with selected Seeed platform package, TinyUSB, IMU/PDM, and flash logging.
- **ArduinoBLE** — portable API; verify nRF52 support, MTU/notify behavior, memory/CPU, and coexistence on the exact core.

Record selected stack, pinned library version, MTU/throughput, Android/iOS behavior, and concurrency measurements in `docs/hardware/ble-spike.md` and `firmware/TOOLCHAIN.md`.

## Non-blocking / Safety Constraints

- `paddle_ble_init/start_advertising/stop_advertising/poll` must be non-blocking.
- BLE callbacks/poll must not stall IMU acquisition or journal commits.
- Sync must be idempotent and resumable; device must not delete source data until phone verifies, commits, and ACKs.
- Validate all lengths/offsets/counts before allocation/copy; reject malformed requests.
- CRC is for accidental corruption, not authentication; evaluate pairing/bonding before destructive delete.

## Verification

Host smoke compile/check (no PlatformIO config changes required):

```sh
# Existing BLE service/GATT descriptor smoke test
cc -std=c11 -Wall -Wextra -Wpedantic -I. -Ifirmware/ble \
  firmware/ble/ble_service.c firmware/ble/ble_service_smoke_test.c \
  -o /tmp/paddle_ble_smoke_test && /tmp/paddle_ble_smoke_test

# Phase 2 prep: session index serialization + GATT read/notify handler stubs
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c firmware/tests/test_ble_gatt_session_index.c \
  -o /tmp/test_ble_gatt_session_index && /tmp/test_ble_gatt_session_index

# Phase 2 prep: transfer control/data chunk structures + resume/chunk/ack/delete handlers
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c firmware/tests/test_ble_transfer_control.c \
  -o /tmp/test_ble_transfer_control && /tmp/test_ble_transfer_control

# Phase 2 prep: RAM/session_file-backed chunk source attach + bounds/resume validation
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c \
  firmware/storage/session_file.c \
  firmware/protocol/session_header_v0.c \
  firmware/protocol/candidate_event_v0.c \
  firmware/protocol/session_trailer_v0.c \
  firmware/tests/test_ble_transfer_chunk_source.c \
  -o /tmp/test_ble_transfer_chunk_source && /tmp/test_ble_transfer_chunk_source

# Phase 2 prep: MTU-aware chunk sizing, notify outbox/backpressure, non-blocking poll
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c \
  firmware/tests/test_ble_notify_mtu_outbox.c \
  -o /tmp/test_ble_notify_mtu_outbox && /tmp/test_ble_notify_mtu_outbox

# Phase 2 prep: end-to-end draft sync stub flow (RAM/session_file source,
# request/build chunk, notify enqueue/outbox, poll drain, commit ack, delete guard)
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c \
  firmware/storage/session_file.c \
  firmware/protocol/session_header_v0.c \
  firmware/protocol/candidate_event_v0.c \
  firmware/protocol/session_trailer_v0.c \
  firmware/tests/test_ble_sync_e2e.c \
  -o /tmp/test_ble_sync_e2e && /tmp/test_ble_sync_e2e

# Phase 2 prep: populate BLE session index entries from session_file/recorder metadata (RAM-backed)
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c \
  firmware/ble/ble_session_index.c \
  firmware/storage/session_file.c \
  firmware/protocol/session_header_v0.c \
  firmware/protocol/candidate_event_v0.c \
  firmware/protocol/session_trailer_v0.c \
  firmware/tests/test_ble_session_index_from_session_file.c \
  -o /tmp/test_ble_session_index_from_session_file && \
  /tmp/test_ble_session_index_from_session_file

# Phase 2 prep: session index paging (DRAFT/TBD, RAM-backed snapshot)
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c \
  firmware/tests/test_ble_session_index_paging.c \
  -o /tmp/test_ble_session_index_paging && /tmp/test_ble_session_index_paging

# Phase 2 prep: session index find-by-session_id (DRAFT/TBD, RAM-backed snapshot)
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c \
  firmware/tests/test_ble_session_index_find.c \
  -o /tmp/test_ble_session_index_find && /tmp/test_ble_session_index_find
```

Expected output:

- `ble_service_smoke_test: PASS`
- `test_ble_gatt_session_index: PASS`
- `test_ble_transfer_control: PASS`
- `test_ble_transfer_chunk_source: PASS`
- `test_ble_notify_mtu_outbox: PASS`
- `test_ble_sync_e2e: PASS`
- `test_ble_session_index_from_session_file: PASS`
- `test_ble_session_index_paging: PASS`
- `test_ble_session_index_find: PASS`

Future hardware checks (Phase 0/2): BLE advertise/connect on Android+iOS, MTU negotiation, GATT read/notify under IMU+PDM+flash load, disconnect/resume/corruption/duplicate transfer tests. See [`ble-physical-qualification-checklist.md`](./ble-physical-qualification-checklist.md) for the Android/iOS physical qualification matrix and acceptance gates.

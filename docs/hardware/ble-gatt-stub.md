# BLE GATT Stub — Phase 2 Prep (Draft)

**Date:** 2026-12-03  
**Status:** Draft stub only; no real BLE stack integrated  
**Scope:** `firmware/ble/`  
**References:** `docs/paddle.md` §6 (BLE protocol and loss-safe sync), §5, §10; `docs/plans/firmware-phase0-1-plan.md` Phase 0 BLE/concurrency spike and Phase 2 awareness.

## Files

- `firmware/ble/ble_gatt.h` — draft GATT UUID placeholders, GATT service/characteristic descriptor placeholders, device info skeleton, session index entry/query/page structs, transfer/status enums, and draft session index serialization/deserialization placeholders.
- `firmware/ble/ble_service.h` — non-blocking BLE service interface: init/advertise/poll/status, device info/session index/transfer snapshots, session index page placeholder, non-blocking GATT service placeholders, and draft GATT read/notify/write handler stubs.
- `firmware/ble/ble_service.c` — stub implementation with placeholder state, draft GATT service descriptor table, bounds-checked session index serialize/deserialize placeholders, and non-blocking GATT read/notify/write handler stubs; no radio/stack dependency.
- `firmware/ble/ble_service_smoke_test.c` — host C smoke test for stub API, GATT descriptor placeholders, and session index paging placeholder.
- `firmware/tests/test_ble_gatt_session_index.c` — host cc smoke tests for draft session index serialization/deserialization bounds and GATT read/notify/write handler stub behavior.

## GATT Capabilities Mapped (draft)

Per `docs/paddle.md` §6 required capabilities:

| Capability | Stub representation | TODO |
|---|---|---|
| Device information | `paddle_ble_device_info_t`, capability flag placeholders, `PADDLE_BLE_UUID_CHAR_DEVICE_INFO` | Populate from build/board/battery/capabilities; freeze fixed-byte encoding and endianness. |
| Session index | `paddle_ble_session_index_entry_t`, `paddle_ble_session_index_t`, `paddle_ble_session_index_query_t`, `paddle_ble_session_index_page_t`, `PADDLE_BLE_UUID_CHAR_SESSION_INDEX` | Back by journal metadata; paging/range; immutable digest; define serialization/version/CRC. |
| Session index serialization/deserialization | `paddle_ble_session_index_entry_serialize/deserialize`, `paddle_ble_session_index_page_serialize/deserialize`, `paddle_ble_session_index_query_validate` | DRAFT/TBD layout, version tags, and checksum placeholder; freeze byte layout/endianness/checksum in protocol/ before sync. |
| Transfer control | `paddle_ble_transfer_status_t`, `PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL` | Define commands, resume cursor semantics, commit ACK. |
| Data characteristic(s) | `PADDLE_BLE_UUID_CHAR_DATA_CHUNK` | Chunk header, per-chunk CRC, idempotent resume by `(device_id, session_id, event_sequence)`. |
| Status/errors | `paddle_ble_error_t`, `PADDLE_BLE_UUID_CHAR_STATUS_ERROR` | Map to protocol error codes and GATT behavior. |
| GATT read/notify/write handlers | `paddle_ble_gatt_handle_read`, `paddle_ble_gatt_handle_notify`, `paddle_ble_gatt_handle_write` | DRAFT non-blocking stubs; bind to selected stack callbacks, enforce CCCD/auth/MTU, and map ATT errors after Phase 0 spike. |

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
cc -std=c11 -Wall -Wextra -Wpedantic -Ifirmware/ble \
  firmware/ble/ble_service.c firmware/ble/ble_service_smoke_test.c \
  -o /tmp/paddle_ble_smoke_test && /tmp/paddle_ble_smoke_test

# Phase 2 prep: session index serialization + GATT read/notify handler stubs
cc -std=c11 -Wall -Wextra -Wpedantic -I. \
  firmware/ble/ble_service.c firmware/tests/test_ble_gatt_session_index.c \
  -o /tmp/test_ble_gatt_session_index && /tmp/test_ble_gatt_session_index
```

Expected output:

- `ble_service_smoke_test: PASS`
- `test_ble_gatt_session_index: PASS`

Future hardware checks (Phase 0/2): BLE advertise/connect on Android+iOS, MTU negotiation, GATT read/notify under IMU+PDM+flash load, disconnect/resume/corruption/duplicate transfer tests.

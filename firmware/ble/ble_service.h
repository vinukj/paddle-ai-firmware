#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ble_gatt.h"

#ifdef __cplusplus
extern "C" {
#endif

// DRAFT BLE GATT service interface (Phase 2 prep, Phase 0/1 awareness).
// Must not block IMU acquisition or journal commits. See docs/paddle.md §6.
//
// TODO(Phase 0 BLE spike): select BLE stack after bench validation:
//   - Adafruit Bluefruit nRF52: often strong on nRF52/Adafruit cores, GATT server
//     APIs and examples; verify compatibility with selected Seeed package/TinyUSB.
//   - ArduinoBLE: portable API but verify nRF52 support, MTU/notify behavior, and
//     coexistence on this exact core before committing.
// Record the decision, pinned library/version, and coexistence measurements in
// docs/hardware/ble-spike.md and firmware/TOOLCHAIN.md.
//
// TODO(Phase 2): replace stubs with real GATT service/characteristics from
// ble_gatt.h, enforce protocol version checks, and implement loss-safe sync.

typedef struct {
    bool initialized;
    bool advertising;
    bool connected;
    uint16_t mtu;                 // negotiated ATT MTU; 0 when unknown/disconnected
    paddle_ble_error_t last_error;
    // DRAFT/TBD: notify outbox/backpressure snapshot (docs/paddle.md §6).
    paddle_ble_notify_outbox_status_t notify_outbox;
} paddle_ble_status_t;

// Non-blocking lifecycle/control. Safe to call from loop/task context; must not
// stall sensor sampling or flash journal commits.
int paddle_ble_init(void);
int paddle_ble_start_advertising(void);
int paddle_ble_stop_advertising(void);
int paddle_ble_poll(void); // non-blocking; service BLE stack and transfer state

// Snapshot accessors. Out pointers must be non-NULL.
void paddle_ble_get_status(paddle_ble_status_t *out);
void paddle_ble_get_device_info(paddle_ble_device_info_t *out);
void paddle_ble_get_session_index(paddle_ble_session_index_t *out);
void paddle_ble_get_transfer_status(paddle_ble_transfer_status_t *out);

// Session index paging (DRAFT/TBD, non-blocking). Returns 0 on success, -1 on
// invalid args/uninitialized state. Page is zeroed on error.
// DRAFT/TBD: serves from in-RAM g_ble.session_index snapshot; requested_offset
// indexes into the full stored list and include_synced==false skips synced
// entries. TODO(Phase 2/protocol): back by journal metadata; freeze offset/
// filter/cursor semantics and stable ordering.
int paddle_ble_get_session_index_page(const paddle_ble_session_index_query_t *query,
                                      paddle_ble_session_index_page_t *out);

// DRAFT/TBD: upsert a pre-populated BLE session index entry into the BLE service
// snapshot (RAM-backed, bounded by PADDLE_BLE_MAX_SESSION_INDEX). Upserts by
// session_id when non-zero; otherwise appends if space. Non-blocking; bounds-checked;
// no allocation. Returns 0 on success, -1 on invalid args, uninitialized BLE service,
// or full index with no matching session_id.
int paddle_ble_session_index_upsert_entry(const paddle_ble_session_index_entry_t *entry);

// DRAFT/TBD: upsert a BLE session index snapshot entry from session_file/recorder
// metadata (RAM-backed). Populates an entry via
// paddle_ble_session_index_entry_from_session_file() and inserts/replaces by session_id
// in the bounded g_ble.session_index snapshot (capacity PADDLE_BLE_MAX_SESSION_INDEX).
// Non-blocking; bounds-checked; no allocation. Returns 0 on success, -1 on invalid
// args, uninitialized BLE service, or full index with no matching session_id.
int paddle_ble_session_index_upsert_from_session_file(const struct paddle_session_file *sf,
                                                      bool synced);

// DRAFT/TBD: find a BLE session index entry by session_id in the BLE service
// snapshot (RAM-backed). Bounds-checked; non-blocking; no allocation; no radio/
// flash/sensor I/O. Copies the matching entry into out on success.
// Returns 0 if found, -1 on invalid args, uninitialized BLE service, or not found.
int paddle_ble_session_index_find_entry(const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
                                        paddle_ble_session_index_entry_t *out);

// Non-blocking GATT service placeholders. Real stack registration/callback
// dispatch must not block IMU acquisition or journal commits.
// TODO(Phase 0 BLE spike): bind these to selected stack's GATT server.
const paddle_ble_gatt_service_desc_t *paddle_ble_gatt_get_service_desc(void);
int paddle_ble_gatt_service_init(void); // idempotent; may be called by paddle_ble_init
int paddle_ble_gatt_poll(void);         // non-blocking GATT event/notify placeholder

// ---------------------------------------------------------------------------
// DRAFT/TBD: MTU-aware sizing, notify queue/outbox, and backpressure
// (docs/paddle.md §6). Non-blocking; bounds-checked; no radio/flash/sensor I/O.
// ---------------------------------------------------------------------------

// Set negotiated ATT MTU (DRAFT/TBD test/stack hook). 0 means unknown; effective
// MTU falls back to PADDLE_BLE_ATT_MTU_DEFAULT. Values are clamped to
// [PADDLE_BLE_ATT_MTU_DEFAULT, PADDLE_BLE_ATT_MTU_MAX].
void paddle_ble_gatt_set_negotiated_mtu(uint16_t mtu);
uint16_t paddle_ble_gatt_get_negotiated_mtu(void);

// DRAFT/TBD test/stack hook: set connection state for stub poll/backpressure behavior.
void paddle_ble_gatt_set_connected(bool connected);

// Max notify payload bytes for current effective MTU (ATT MTU - 3), capped to
// PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX. DRAFT/TBD.
uint16_t paddle_ble_gatt_max_notify_payload(void);

// MTU-aware max chunk payload for DATA_CHUNK. Uses negotiated MTU when known,
// otherwise PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES. DRAFT/TBD: finalize with frozen
// chunk header/MTU semantics in protocol/.
uint16_t paddle_ble_transfer_effective_chunk_size(uint16_t requested);

// Snapshot notify outbox/backpressure status. out must be non-NULL.
void paddle_ble_notify_outbox_get_status(paddle_ble_notify_outbox_status_t *out);

// Peek oldest queued notify without removing it. Returns 0 on success, -1 if empty/invalid.
int paddle_ble_notify_outbox_peek(paddle_ble_notify_outbox_entry_t *out);

// Pop oldest queued notify (non-blocking). Returns 0 on success, -1 if empty/invalid.
int paddle_ble_notify_outbox_pop(paddle_ble_notify_outbox_entry_t *out);

// ---------------------------------------------------------------------------
// DRAFT: GATT characteristic read/notify handler stubs (non-blocking).
// These are stack-agnostic placeholders for Phase 2 prep; they validate bounds,
// never block, and never access flash/sensors directly.
// TODO(Phase 2): bind to selected BLE stack callbacks; enforce auth/MTU/ATT MTU.
// ---------------------------------------------------------------------------

typedef enum {
    PADDLE_BLE_GATT_STATUS_OK = 0,
    PADDLE_BLE_GATT_STATUS_INVALID_ARG = -1,
    PADDLE_BLE_GATT_STATUS_NOT_FOUND = -2,
    PADDLE_BLE_GATT_STATUS_NOT_PERMITTED = -3,
    PADDLE_BLE_GATT_STATUS_NO_MEM = -4,
    PADDLE_BLE_GATT_STATUS_BUSY = -5,
    PADDLE_BLE_GATT_STATUS_UNSUPPORTED = -6,
    PADDLE_BLE_GATT_STATUS_QUEUE_FULL = -7, // DRAFT/TBD: notify outbox backpressure
} paddle_ble_gatt_status_t;

// Read handler stub: fills out with serialized characteristic value (DRAFT/TBD).
// att_offset supports bounded long-read style offset; returns bytes written in out_len.
// Returns PADDLE_BLE_GATT_STATUS_OK on success.
paddle_ble_gatt_status_t paddle_ble_gatt_handle_read(const char *char_uuid,
                                                     uint16_t att_offset,
                                                     uint8_t *out,
                                                     size_t out_cap,
                                                     size_t *out_len);

// Notify handler stub: validates payload bounds and records a draft notification
// intent. Non-blocking; does not perform radio I/O.
// TODO(Phase 2): enqueue into stack notify buffer / check CCCD / MTU.
paddle_ble_gatt_status_t paddle_ble_gatt_handle_notify(const char *char_uuid,
                                                       const uint8_t *payload,
                                                       size_t payload_len);

// Write handler stub (transfer control placeholder). Validates bounds only.
// TODO(Phase 2): decode commands, enforce state machine and auth.
paddle_ble_gatt_status_t paddle_ble_gatt_handle_write(const char *char_uuid,
                                                      const uint8_t *payload,
                                                      size_t payload_len);

// ---------------------------------------------------------------------------
// DRAFT/TBD: Phase 2 transfer control + data chunk handlers (non-blocking).
// All handlers are bounds-checked, do not block, and do not touch radio/flash/
// sensors directly. They operate on in-memory draft state for Phase 2 prep.
// TODO(protocol): freeze command/chunk layouts, CRC, MTU, auth, and error codes.
// ---------------------------------------------------------------------------

// Handles a transfer control request and produces a response. Non-blocking.
// Covers draft state transitions for select/resume/chunk request/ack/commit/delete/pause/cancel.
paddle_ble_gatt_status_t paddle_ble_transfer_handle_control(
    const paddle_ble_transfer_control_request_t *req,
    paddle_ble_transfer_control_response_t *rsp);

// Builds a draft data chunk response for the selected session. Non-blocking.
// `source`/`source_len` represent immutable session bytes (journal-backed in Phase 2).
// Validates bounds/cursors; returns OUT_OF_RANGE/INVALID_ARG on bad requests.
paddle_ble_gatt_status_t paddle_ble_transfer_build_chunk(
    const paddle_ble_transfer_control_request_t *req,
    const uint8_t *source,
    size_t source_len,
    paddle_ble_data_chunk_t *out_chunk);

// DRAFT/TBD: forward declaration for session_file-backed source attach.
// Full definition: firmware/storage/session_file.h
struct paddle_session_file;

// DRAFT/TBD: attach an immutable RAM buffer as chunk-read source for the given
// session. Non-blocking; no copy; pointer must remain valid while attached.
// `source_len` is bounded by protocol/implementation limits (uint32_t).
paddle_ble_gatt_status_t paddle_ble_transfer_attach_ram_source(
    const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
    const uint8_t *source,
    size_t source_len);

// DRAFT/TBD: attach a session_file's committed bytes as chunk-read source.
// Non-blocking; no copy; session_file must remain valid while attached.
// Readable range is buf[0..committed_pos) (DRAFT/TBD: committed boundary).
paddle_ble_gatt_status_t paddle_ble_transfer_attach_session_file_source(
    const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
    const struct paddle_session_file *session_file);

// DRAFT/TBD: detach any attached chunk-read source. Non-blocking.
void paddle_ble_transfer_detach_source(void);

// DRAFT/TBD: validate resume cursor/chunk request bounds against the attached
// source and/or selected transfer state. Non-blocking; no I/O.
// Returns PADDLE_BLE_GATT_STATUS_OK when the cursor/chunk is servable.
paddle_ble_gatt_status_t paddle_ble_transfer_validate_resume_cursor(
    const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
    uint32_t resume_cursor,
    uint32_t chunk_index,
    uint16_t chunk_size);

// DRAFT/TBD test/helper hook: alias for RAM source attach (backward compat).
// Does not copy source bytes; pointer must remain valid while attached.
paddle_ble_gatt_status_t paddle_ble_transfer_set_test_source(const uint8_t *session_id,
                                                            const uint8_t *source,
                                                            size_t source_len);

#ifdef __cplusplus
}
#endif

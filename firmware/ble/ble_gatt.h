#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// DRAFT GATT contract for Phase 2 prep (see docs/paddle.md §6).
// UUIDs are placeholders and MUST be frozen in protocol/ before any real sync
// implementation. Do not treat BLE connection as proof of successful sync.
//
// TODO(Phase 0 BLE spike): choose Adafruit Bluefruit nRF52 vs ArduinoBLE based
// on GATT server control, MTU/chunk behavior, notify/indicate support,
// TinyUSB + IMU/PDM coexistence, and Android/iOS behavior. Record decision in
// docs/hardware/ble-spike.md and firmware/TOOLCHAIN.md before implementing real
// GATT handlers.

// ---------------------------------------------------------------------------
// UUID placeholders (128-bit, string form for documentation; binary form TBD
// when stack is selected and protocol is frozen).
// ---------------------------------------------------------------------------

#define PADDLE_BLE_UUID_SERVICE_PADDLE            "00000001-5044-4c45-8000-000000000000" // "PDLE" placeholder namespace
#define PADDLE_BLE_UUID_CHAR_DEVICE_INFO          "00000002-5044-4c45-8000-000000000000" // read
#define PADDLE_BLE_UUID_CHAR_SESSION_INDEX        "00000003-5044-4c45-8000-000000000000" // read/notify
#define PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL     "00000004-5044-4c45-8000-000000000000" // write/notify
#define PADDLE_BLE_UUID_CHAR_DATA_CHUNK           "00000005-5044-4c45-8000-000000000000" // notify/read range TBD
#define PADDLE_BLE_UUID_CHAR_STATUS_ERROR         "00000006-5044-4c45-8000-000000000000" // read/notify

// TODO(protocol): freeze final 128-bit UUIDs, characteristic properties,
// security requirements, MTU/chunk behavior, and error codes in protocol/.

// ---------------------------------------------------------------------------
// Device information skeleton (§6: hardware/firmware/protocol/schema versions,
// battery and capabilities).
// ---------------------------------------------------------------------------

#define PADDLE_BLE_DEVICE_ID_LEN       8
#define PADDLE_BLE_FW_VERSION_LEN      16
#define PADDLE_BLE_HW_REV_LEN          16

typedef struct {
    uint8_t device_id[PADDLE_BLE_DEVICE_ID_LEN]; // stable device identifier (TBD source)
    char firmware_version[PADDLE_BLE_FW_VERSION_LEN];
    char hardware_revision[PADDLE_BLE_HW_REV_LEN];
    uint16_t protocol_version;
    uint16_t schema_version;
    uint8_t battery_percent;      // 0-100, 0xFF = unknown
    uint32_t capability_flags;    // bitset TBD (IMU/PDM/flash/BLE/resume/etc.)
} paddle_ble_device_info_t;

// TODO(Phase 1/2): populate from build metadata, board identity, measured
// capabilities, and battery monitor (if present). Keep encoding explicit/fixed.

// ---------------------------------------------------------------------------
// Session index skeleton (§6: session ID, start/end status, record count,
// byte length, completion/overflow flags and content digest).
// ---------------------------------------------------------------------------

#define PADDLE_BLE_SESSION_ID_LEN      16  // UUID/opaque ID bytes, TBD
#define PADDLE_BLE_SESSION_DIGEST_LEN  16  // truncated digest/CRC placeholder, TBD
#define PADDLE_BLE_MAX_SESSION_INDEX   8   // small fixed stub limit; real value TBD

typedef enum {
    PADDLE_BLE_SESSION_STATE_UNKNOWN = 0,
    PADDLE_BLE_SESSION_STATE_RECORDING,
    PADDLE_BLE_SESSION_STATE_COMPLETE,
    PADDLE_BLE_SESSION_STATE_INCOMPLETE,
    PADDLE_BLE_SESSION_STATE_OVERFLOWED,
} paddle_ble_session_state_t;

typedef struct {
    uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN];
    uint32_t start_ms;            // monotonic/session-relative metadata TBD
    uint32_t end_ms;              // 0 if active/unknown
    uint32_t event_count;
    uint32_t byte_length;
    uint32_t first_sequence;
    uint32_t last_sequence;
    paddle_ble_session_state_t state;
    bool synced;                  // device-local sync marker; source retained until ACK
    uint8_t content_digest[PADDLE_BLE_SESSION_DIGEST_LEN];
} paddle_ble_session_index_entry_t;

typedef struct {
    uint16_t total_sessions;
    uint16_t entry_count;         // entries populated in this snapshot
    paddle_ble_session_index_entry_t entries[PADDLE_BLE_MAX_SESSION_INDEX];
} paddle_ble_session_index_t;

// TODO(Phase 1/2): back session index by journal metadata; support paging/range
// requests; define digest algorithm and immutable session byte layout.

// ---------------------------------------------------------------------------
// Transfer/status skeletons (§6: transfer control, chunked data, status/errors).
// ---------------------------------------------------------------------------

typedef enum {
    PADDLE_BLE_SYNC_IDLE = 0,
    PADDLE_BLE_SYNC_LISTING,
    PADDLE_BLE_SYNC_TRANSFERRING,
    PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK,
    PADDLE_BLE_SYNC_COMPLETE,
    PADDLE_BLE_SYNC_ERROR,
} paddle_ble_sync_state_t;

typedef enum {
    PADDLE_BLE_ERR_NONE = 0,
    PADDLE_BLE_ERR_BUSY,
    PADDLE_BLE_ERR_UNSUPPORTED_VERSION,
    PADDLE_BLE_ERR_OUT_OF_RANGE,
    PADDLE_BLE_ERR_CRC,
    PADDLE_BLE_ERR_STORAGE_READ,
    PADDLE_BLE_ERR_LOW_BATTERY,
    PADDLE_BLE_ERR_SESSION_INCOMPLETE,
    PADDLE_BLE_ERR_INVALID_REQUEST,
} paddle_ble_error_t;

typedef struct {
    paddle_ble_sync_state_t sync_state;
    paddle_ble_error_t last_error;
    uint32_t resume_cursor;       // chunk/offset/sequence TBD; idempotent resume
    uint32_t expected_bytes;
    uint32_t transferred_bytes;
} paddle_ble_transfer_status_t;

// TODO(Phase 2): define transfer control commands, chunk header format,
// per-chunk CRC, whole-session verification, phone commit ACK semantics,
// and bounded retries/backoff. Never delete unsynced source data.

#ifdef __cplusplus
}
#endif

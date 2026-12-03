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
// GATT service placeholders (non-blocking, stack-agnostic).
// ---------------------------------------------------------------------------

typedef enum {
    PADDLE_BLE_GATT_PROP_READ   = 1u << 0,
    PADDLE_BLE_GATT_PROP_WRITE  = 1u << 1,
    PADDLE_BLE_GATT_PROP_NOTIFY = 1u << 2,
    PADDLE_BLE_GATT_PROP_INDICATE = 1u << 3,
} paddle_ble_gatt_prop_t;

typedef struct {
    const char *uuid;       // draft UUID string placeholder; binary UUID TBD
    uint32_t properties;    // bitset of paddle_ble_gatt_prop_t
    uint16_t max_len;       // max encoded payload size; 0 = TBD
} paddle_ble_gatt_char_desc_t;

typedef struct {
    const char *service_uuid;
    const paddle_ble_gatt_char_desc_t *chars;
    size_t char_count;
} paddle_ble_gatt_service_desc_t;

// TODO(Phase 2): replace string UUIDs with stack-native binary UUIDs once stack
// is selected. Keep descriptors const/static so registration is non-blocking.

// ---------------------------------------------------------------------------
// Device information skeleton (§6: hardware/firmware/protocol/schema versions,
// battery and capabilities).
// ---------------------------------------------------------------------------

#define PADDLE_BLE_DEVICE_ID_LEN       8
#define PADDLE_BLE_FW_VERSION_LEN      16
#define PADDLE_BLE_HW_REV_LEN          16

// Capability flag placeholders (draft; freeze bit assignments in protocol/).
#define PADDLE_BLE_CAP_IMU             (1u << 0)
#define PADDLE_BLE_CAP_PDM             (1u << 1)
#define PADDLE_BLE_CAP_FLASH_JOURNAL   (1u << 2)
#define PADDLE_BLE_CAP_BLE_SYNC        (1u << 3)
#define PADDLE_BLE_CAP_RESUME_CURSOR   (1u << 4)
// TODO(protocol): add battery, clock, compression, auth/bonding capability bits.

#define PADDLE_BLE_DEVICE_INFO_SERIALIZED_MAX 64u
// TODO(protocol/serialization): define fixed byte layout, endianness, string
// encoding/padding, and versioning for device info reads. Do not serialize
// pointers or rely on struct packing across compilers.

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

#define PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX 96u
#define PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX  512u
// TODO(protocol/serialization): define fixed byte layout and endianness for
// session index entries/pages. Include explicit length fields and bounds checks
// before parsing/copying. Never trust caller-supplied lengths.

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
    uint16_t newest_sequence_hint; // 0 when unknown; helps client detect changes
    uint16_t oldest_index;         // snapshot window start in full index
    uint16_t entry_count;          // entries populated in this snapshot
    paddle_ble_session_index_entry_t entries[PADDLE_BLE_MAX_SESSION_INDEX];
} paddle_ble_session_index_t;

typedef struct {
    uint16_t requested_offset;     // index into full session list, not byte offset
    uint16_t max_entries;          // bounded by PADDLE_BLE_MAX_SESSION_INDEX
    bool include_synced;           // TODO(protocol): define filter semantics
} paddle_ble_session_index_query_t;

typedef struct {
    uint16_t total_sessions;
    uint16_t offset;
    uint16_t entry_count;
    bool has_more;
    paddle_ble_session_index_entry_t entries[PADDLE_BLE_MAX_SESSION_INDEX];
} paddle_ble_session_index_page_t;

// TODO(Phase 1/2): back session index by journal metadata; support paging/range
// requests; define digest algorithm and immutable session byte layout.
// TODO(protocol/serialization): add explicit session index entry/page serializers
// and parsers with version tags, field sizes, and CRC/checksum as needed.

// ---------------------------------------------------------------------------
// DRAFT: session index serialization/deserialization placeholders (bounds-safe).
// Layouts/checksums/version tags are TBD and MUST be frozen in protocol/.
// ---------------------------------------------------------------------------
#define PADDLE_BLE_SESSION_INDEX_ENTRY_SER_VER 0u
#define PADDLE_BLE_SESSION_INDEX_PAGE_SER_VER  0u

// Returns 0 on success, -1 on invalid args/bounds. No allocation.
// Encoded size is always PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX bytes (padded TBD).
int paddle_ble_session_index_entry_serialize(uint8_t out[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX],
                                             const paddle_ble_session_index_entry_t *entry);

// Returns 0 on success, -1 on invalid args/bounds or unknown version (when enforced).
int paddle_ble_session_index_entry_deserialize(paddle_ble_session_index_entry_t *entry,
                                               const uint8_t in[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX]);

// Returns 0 on success, -1 on invalid args/bounds. out_len is set when non-NULL.
// The encoded format is draft/TBD (versioned header + entries). Caller must pass
// a buffer of at least PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX bytes.
int paddle_ble_session_index_page_serialize(uint8_t *out,
                                            size_t out_cap,
                                            size_t *out_len,
                                            const paddle_ble_session_index_page_t *page);

// Returns 0 on success, -1 on invalid args/bounds/overflow. Parses a draft/TBD
// serialized page into `page`. Entries beyond PADDLE_BLE_MAX_SESSION_INDEX are rejected.
int paddle_ble_session_index_page_deserialize(paddle_ble_session_index_page_t *page,
                                              const uint8_t *in,
                                              size_t in_len);

// Helper: validate a page query (bounds only). Returns 0 if valid, -1 otherwise.
int paddle_ble_session_index_query_validate(const paddle_ble_session_index_query_t *query);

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

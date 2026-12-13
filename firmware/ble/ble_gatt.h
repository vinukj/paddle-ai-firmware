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
#define PADDLE_BLE_UUID_CHAR_DATA_CHUNK           "00000005-5044-4c45-8000-000000000000" // notify/read range TBD (session-file transfer)
#define PADDLE_BLE_UUID_CHAR_STATUS_ERROR         "00000006-5044-4c45-8000-000000000000" // read/notify
#define PADDLE_BLE_UUID_CHAR_LIVE_STREAM          "00000007-5044-4c45-8000-000000000000" // notify (live IMU/event telemetry, non-sync)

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

// ---------------------------------------------------------------------------
// DRAFT/TBD: MTU/chunk sizing + notify outbox placeholders (docs/paddle.md §6).
// These are stack-agnostic stubs; freeze ATT/MTU semantics in protocol/.
// ---------------------------------------------------------------------------

#define PADDLE_BLE_ATT_MTU_DEFAULT           23u  // DRAFT/TBD: BLE minimum ATT MTU
#define PADDLE_BLE_ATT_MTU_MIN               23u  // DRAFT/TBD
#define PADDLE_BLE_ATT_MTU_MAX               247u // DRAFT/TBD: common nRF52840 max ATT MTU
#define PADDLE_BLE_ATT_NOTIFY_OVERHEAD       3u   // DRAFT/TBD: ATT notification header bytes
#define PADDLE_BLE_NOTIFY_OUTBOX_CAP         4u   // DRAFT/TBD: small bounded draft queue
#define PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX 244u // DRAFT/TBD: bounded payload copy per slot

// DRAFT/TBD: notify outbox entry snapshot. Payload is truncated/rejected at
// enqueue time if it exceeds PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX; callers must
// size chunks using paddle_ble_gatt_max_notify_payload().
typedef struct {
    char char_uuid[40]; // DRAFT/TBD: UUID string placeholder
    uint16_t payload_len;
    uint8_t payload[PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX];
} paddle_ble_notify_outbox_entry_t;

// DRAFT/TBD: bounded notify outbox status for backpressure/diagnostics.
typedef struct {
    uint16_t depth;
    uint16_t capacity;
    uint16_t enqueued_total;
    uint16_t dequeued_total;
    uint16_t dropped_backpressure;
    uint16_t last_payload_len;
    bool backpressure;
} paddle_ble_notify_outbox_status_t;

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

// DRAFT/TBD: forward declaration for session_file (RAM-backed buffer).
struct paddle_session_file;

// DRAFT/TBD: populate a BLE session index entry from session_file/recorder metadata
// (RAM-backed). Reads session_file info and, when present, header/trailer frames from
// the session buffer. Bounds-checked; non-blocking; no allocation; no ownership transfer.
// CRC/digest/state mappings are DRAFT/TBD and MUST be frozen in protocol/.
// Returns 0 on success, -1 on invalid args or required metadata unavailable.
int paddle_ble_session_index_entry_from_session_file(paddle_ble_session_index_entry_t *out,
                                                     const struct paddle_session_file *sf,
                                                     bool synced);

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
    PADDLE_BLE_ERR_BACKPRESSURE,     // DRAFT/TBD: notify outbox full / pacing backpressure
} paddle_ble_error_t;

typedef enum {
    PADDLE_BLE_TRANSFER_SOURCE_NONE = 0,
    PADDLE_BLE_TRANSFER_SOURCE_RAM = 1,          // DRAFT/TBD: immutable RAM buffer
    PADDLE_BLE_TRANSFER_SOURCE_SESSION_FILE = 2,  // DRAFT/TBD: session_file committed bytes
} paddle_ble_transfer_source_kind_t;

typedef struct {
    paddle_ble_sync_state_t sync_state;
    paddle_ble_error_t last_error;
    uint32_t resume_cursor;       // chunk/offset/sequence TBD; idempotent resume
    uint32_t expected_bytes;
    uint32_t transferred_bytes;
    // DRAFT/TBD Phase 2: selected session/chunk/commit/delete state for non-blocking sync.
    uint8_t selected_session_id[PADDLE_BLE_SESSION_ID_LEN];
    bool session_selected;
    uint32_t next_chunk_index;
    uint16_t effective_chunk_size;
    bool phone_commit_acked;      // phone verified+committed; required before delete
    bool delete_requested;        // user-authorized delete requested (DRAFT/TBD)
    bool deleted;                 // device-side delete marker (DRAFT/TBD; do not delete unsynced)
    // DRAFT/TBD: attached chunk-read source buffer metadata (no ownership).
    paddle_ble_transfer_source_kind_t source_kind;
    uint32_t source_len;          // readable bytes in attached source; 0 when none
} paddle_ble_transfer_status_t;

// TODO(Phase 2): define transfer control commands, chunk header format,
// per-chunk CRC, whole-session verification, phone commit ACK semantics,
// and bounded retries/backoff. Never delete unsynced source data.

// ---------------------------------------------------------------------------
// DRAFT/TBD: Phase 2 transfer control + data chunk request/response structures.
// NOT PROTOCOL-FINAL. UUIDs/layouts/CRCs/MTU semantics must be frozen in
// protocol/ before real sync implementation.
// ---------------------------------------------------------------------------

#define PADDLE_BLE_TRANSFER_CMD_SER_VER      0u  // DRAFT/TBD
#define PADDLE_BLE_TRANSFER_RSP_SER_VER      0u  // DRAFT/TBD
#define PADDLE_BLE_DATA_CHUNK_SER_VER        0u  // DRAFT/TBD

#define PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES  244u // DRAFT/TBD: derive from negotiated MTU
#define PADDLE_BLE_TRANSFER_CTRL_MAX_PAYLOAD 64u  // DRAFT/TBD: matches draft descriptor max_len
#define PADDLE_BLE_DATA_CHUNK_HEADER_SIZE    24u  // DRAFT/TBD fixed header bytes
#define PADDLE_BLE_DATA_CHUNK_MAX_PAYLOAD    (PADDLE_BLE_DATA_CHUNK_HEADER_SIZE + PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES + 2u) // +CRC16
#define PADDLE_BLE_TRANSFER_ACK_TIMEOUT_POLLS 0u  // DRAFT/TBD: 0 = no timer in stub

typedef enum {
    PADDLE_BLE_TRANSFER_CMD_NONE = 0,
    PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION = 1, // request session/range
    PADDLE_BLE_TRANSFER_CMD_RESUME = 2,         // resume from cursor/chunk index
    PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK = 3,  // request next/specific chunk
    PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK = 4,      // phone ACK for received chunk
    PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK = 5, // phone verified+committed session
    PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION = 6, // user-authorized delete after commit ACK
    PADDLE_BLE_TRANSFER_CMD_PAUSE = 7,          // DRAFT/TBD
    PADDLE_BLE_TRANSFER_CMD_CANCEL = 8,         // DRAFT/TBD
} paddle_ble_transfer_cmd_type_t;

typedef enum {
    PADDLE_BLE_TRANSFER_RSP_OK = 0,
    PADDLE_BLE_TRANSFER_RSP_ERR_INVALID = 1,
    PADDLE_BLE_TRANSFER_RSP_ERR_BOUNDS = 2,
    PADDLE_BLE_TRANSFER_RSP_ERR_STATE = 3,
    PADDLE_BLE_TRANSFER_RSP_ERR_NOT_FOUND = 4,
    PADDLE_BLE_TRANSFER_RSP_ERR_CRC = 5,
    PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED = 6, // delete before phone commit ACK
    PADDLE_BLE_TRANSFER_RSP_ERR_BUSY = 7,
} paddle_ble_transfer_rsp_status_t;

// DRAFT/TBD: transfer control request. All offsets/counts/sizes are bounded and
// validated before use. Session/range/chunk addressing must be frozen in protocol/.
typedef struct {
    uint8_t version;                // DRAFT/TBD
    paddle_ble_transfer_cmd_type_t cmd;
    uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN];
    uint32_t resume_cursor;         // DRAFT/TBD: chunk index/byte offset/sequence
    uint32_t chunk_index;           // DRAFT/TBD: requested chunk index
    uint16_t chunk_size;            // DRAFT/TBD: requested payload bytes, 0 = default
    uint16_t range_count;           // DRAFT/TBD: optional range/chunk count, 0 = open-ended
    uint32_t expected_bytes;        // DRAFT/TBD: total session bytes for SELECT_SESSION
    uint32_t flags;                 // DRAFT/TBD
} paddle_ble_transfer_control_request_t;

// DRAFT/TBD: transfer control response.
typedef struct {
    uint8_t version;                // DRAFT/TBD
    paddle_ble_transfer_cmd_type_t cmd;
    paddle_ble_transfer_rsp_status_t status;
    paddle_ble_sync_state_t sync_state;
    uint32_t resume_cursor;         // next expected cursor/chunk index
    uint32_t next_chunk_index;      // DRAFT/TBD
    uint16_t chunk_size;            // effective chunk payload size
    uint32_t expected_bytes;        // DRAFT/TBD: total bytes for selected session
    uint32_t transferred_bytes;     // DRAFT/TBD: committed/transferred progress
} paddle_ble_transfer_control_response_t;

// DRAFT/TBD: data chunk header/response. Payload is immutable session bytes or
// explicit records; exact layout frozen in protocol/. Per-chunk CRC covers header+
// payload as defined by protocol (placeholder uses header+payload bytes).
typedef struct {
    uint8_t version;                // DRAFT/TBD
    uint8_t flags;                  // DRAFT/TBD: e.g. last chunk, retransmit
    uint16_t header_len;            // DRAFT/TBD: for forward compat
    uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN];
    uint32_t chunk_index;
    uint32_t offset;                // byte offset within immutable session bytes
    uint16_t payload_len;
    uint16_t payload_crc16;         // DRAFT/TBD CRC over payload or header+payload
    uint32_t session_crc32;         // DRAFT/TBD: whole-session digest/check placeholder
} paddle_ble_data_chunk_header_t;

typedef struct {
    paddle_ble_data_chunk_header_t header;
    uint8_t payload[PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES];
} paddle_ble_data_chunk_t;

// DRAFT/TBD: bounds validation helpers (no allocation, no blocking).
int paddle_ble_transfer_control_request_validate(const paddle_ble_transfer_control_request_t *req);
int paddle_ble_data_chunk_validate(const paddle_ble_data_chunk_t *chunk);

#ifdef __cplusplus
}
#endif

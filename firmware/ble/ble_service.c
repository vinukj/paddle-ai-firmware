#include "ble_service.h"

#include <stdio.h>
#include <string.h>

// DRAFT BLE stub implementation.
// NON-BLOCKING CONTRACT: no busy waits, no blocking BLE calls, no flash writes,
// and no sensor acquisition work in these functions. Real stack integration must
// preserve this property (docs/paddle.md §6, §5).
//
// TODO(Phase 0 BLE spike): select and integrate Adafruit Bluefruit nRF52 or
// ArduinoBLE after coexistence testing. Likely integration points:
//   - init: configure stack, GATT service/characteristics, security/capabilities
//   - start/stop advertising: begin/end GAP advertising with session/device data
//   - poll: process BLE events, resume/transfer state machine, enqueue chunks
// Keep radio/stack callbacks short; defer heavy work to poll/journal tasks.

typedef struct {
    bool initialized;
    bool advertising;
    bool connected;
    uint16_t mtu;
    paddle_ble_error_t last_error;
    paddle_ble_device_info_t device_info;
    paddle_ble_session_index_t session_index;
    paddle_ble_transfer_status_t transfer_status;
} paddle_ble_state_t;

static paddle_ble_state_t g_ble;

// Draft GATT service descriptor placeholder. UUIDs/properties/sizes are TBD.
// TODO(Phase 2): finalize characteristic properties, security, MTU, and payload
// encoding in protocol/ before wiring to a real GATT stack.
static const paddle_ble_gatt_char_desc_t g_paddle_gatt_chars[] = {
    {PADDLE_BLE_UUID_CHAR_DEVICE_INFO,      PADDLE_BLE_GATT_PROP_READ,                PADDLE_BLE_DEVICE_INFO_SERIALIZED_MAX},
    {PADDLE_BLE_UUID_CHAR_SESSION_INDEX,    PADDLE_BLE_GATT_PROP_READ | PADDLE_BLE_GATT_PROP_NOTIFY, PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX},
    {PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, PADDLE_BLE_GATT_PROP_WRITE | PADDLE_BLE_GATT_PROP_NOTIFY, 32u},
    {PADDLE_BLE_UUID_CHAR_DATA_CHUNK,       PADDLE_BLE_GATT_PROP_NOTIFY,              244u /* TODO: derive from negotiated MTU */},
    {PADDLE_BLE_UUID_CHAR_STATUS_ERROR,     PADDLE_BLE_GATT_PROP_READ | PADDLE_BLE_GATT_PROP_NOTIFY, 32u},
};

static const paddle_ble_gatt_service_desc_t g_paddle_gatt_service = {
    PADDLE_BLE_UUID_SERVICE_PADDLE,
    g_paddle_gatt_chars,
    sizeof(g_paddle_gatt_chars) / sizeof(g_paddle_gatt_chars[0]),
};

static bool g_gatt_service_initialized = false;

static void set_default_device_info(paddle_ble_device_info_t *info) {
    if (!info) return;
    memset(info, 0, sizeof(*info));
    // TODO(Phase 1/2): replace placeholders with board/device identity, build
    // version, protocol/schema versions, battery, and capability bits.
    for (size_t i = 0; i < PADDLE_BLE_DEVICE_ID_LEN; ++i) {
        info->device_id[i] = (uint8_t)(i + 1);
    }
    snprintf(info->firmware_version, sizeof(info->firmware_version), "%s", "0.0.0-draft");
    snprintf(info->hardware_revision, sizeof(info->hardware_revision), "%s", "xiao-nrf52840");
    info->protocol_version = 0; // TODO(protocol): freeze protocol version.
    info->schema_version = 0;   // TODO(protocol): wire to candidate/session schema.
    info->battery_percent = 0xFF; // unknown
    info->capability_flags = 0; // TODO: set IMU/PDM/flash/BLE/resume capability bits.
}

static void set_default_session_index(paddle_ble_session_index_t *index) {
    if (!index) return;
    memset(index, 0, sizeof(*index));
    // TODO(Phase 1/2): populate from journal/session metadata. Sessions must be
    // immutable/addressable by sequence/range for resumable sync.
    index->total_sessions = 0;
    index->newest_sequence_hint = 0;
    index->oldest_index = 0;
    index->entry_count = 0;
}

static void set_default_transfer_status(paddle_ble_transfer_status_t *status) {
    if (!status) return;
    memset(status, 0, sizeof(*status));
    status->sync_state = PADDLE_BLE_SYNC_IDLE;
    status->last_error = PADDLE_BLE_ERR_NONE;
    status->resume_cursor = 0;
    status->expected_bytes = 0;
    status->transferred_bytes = 0;
}

const paddle_ble_gatt_service_desc_t *paddle_ble_gatt_get_service_desc(void) {
    return &g_paddle_gatt_service;
}

int paddle_ble_gatt_service_init(void) {
    // TODO(Phase 0/2 BLE spike): register service/characteristics with selected
    // BLE stack. Keep registration deterministic and non-blocking; do not touch
    // IMU sampling, PDM, or flash journal paths.
    g_gatt_service_initialized = true;
    return 0;
}

int paddle_ble_gatt_poll(void) {
    if (!g_ble.initialized || !g_gatt_service_initialized) {
        return -1;
    }

    // TODO(Phase 2): dispatch GATT events/notifications in bounded, non-blocking
    // slices. Never block sensor acquisition or journal commits.
    return 0;
}

int paddle_ble_get_session_index_page(const paddle_ble_session_index_query_t *query,
                                      paddle_ble_session_index_page_t *out) {
    if (!out) {
        return -1;
    }
    memset(out, 0, sizeof(*out));

    if (!g_ble.initialized || !query) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }

    // TODO(Phase 2): serve from journal-backed session metadata. Validate query
    // bounds, apply include_synced filter, and return stable paged snapshots.
    if (query->max_entries > PADDLE_BLE_MAX_SESSION_INDEX) {
        g_ble.last_error = PADDLE_BLE_ERR_OUT_OF_RANGE;
        return -1;
    }

    out->total_sessions = g_ble.session_index.total_sessions;
    out->offset = query->requested_offset;
    out->entry_count = 0;
    out->has_more = false;
    return 0;
}

int paddle_ble_init(void) {
    memset(&g_ble, 0, sizeof(g_ble));
    set_default_device_info(&g_ble.device_info);
    set_default_session_index(&g_ble.session_index);
    set_default_transfer_status(&g_ble.transfer_status);

    // TODO(Phase 0 BLE spike): initialize selected BLE stack here. Keep init
    // deterministic and report failure without blocking forever.
    g_ble.initialized = true;
    g_ble.advertising = false;
    g_ble.connected = false;
    g_ble.mtu = 0;
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    g_gatt_service_initialized = false;
    (void)paddle_ble_gatt_service_init();
    return 0;
}

int paddle_ble_start_advertising(void) {
    if (!g_ble.initialized) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    // TODO(Phase 2): configure advertising payload/scan response from device
    // info and session availability; start GAP advertising via selected stack.
    g_ble.advertising = true;
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    return 0;
}

int paddle_ble_stop_advertising(void) {
    if (!g_ble.initialized) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    // TODO(Phase 2): stop GAP advertising via selected stack.
    g_ble.advertising = false;
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    return 0;
}

int paddle_ble_poll(void) {
    if (!g_ble.initialized) {
        return -1;
    }

    // TODO(Phase 2): non-blocking service loop:
    // - process BLE stack events/notifications
    // - advance transfer state machine (list/select/resume/chunk/verify/ack)
    // - enforce idempotent resume by (device_id, session_id, event_sequence)
    // - never mark synced/deleted until phone commits and ACKs
    // - validate all lengths/offsets/counts before allocation/copy
    // - keep source data until explicit user-authorized delete
    (void)paddle_ble_gatt_poll();
    return 0;
}

void paddle_ble_get_status(paddle_ble_status_t *out) {
    if (!out) return;
    out->initialized = g_ble.initialized;
    out->advertising = g_ble.advertising;
    out->connected = g_ble.connected;
    out->mtu = g_ble.mtu;
    out->last_error = g_ble.last_error;
}

void paddle_ble_get_device_info(paddle_ble_device_info_t *out) {
    if (!out) return;
    *out = g_ble.device_info;
}

void paddle_ble_get_session_index(paddle_ble_session_index_t *out) {
    if (!out) return;
    *out = g_ble.session_index;
}

void paddle_ble_get_transfer_status(paddle_ble_transfer_status_t *out) {
    if (!out) return;
    *out = g_ble.transfer_status;
}

#include "ble_gatt.h"

#include <string.h>

// DRAFT/TBD session index serialization/deserialization placeholders.
// - Explicit byte layout, little-endian, fixed-size buffers.
// - Version/checksum fields are placeholders; freeze in protocol/ before sync.
// - Bounds-checked: no allocation, no unbounded copies, rejects overflow.

#define ENTRY_SER_VER_OFFSET 0u
#define ENTRY_SER_FLAGS_OFFSET 1u
#define ENTRY_SER_STATE_OFFSET 2u
#define ENTRY_SER_RESERVED0_OFFSET 3u
#define ENTRY_SER_START_MS_OFFSET 4u
#define ENTRY_SER_END_MS_OFFSET 8u
#define ENTRY_SER_EVENT_COUNT_OFFSET 12u
#define ENTRY_SER_BYTE_LENGTH_OFFSET 16u
#define ENTRY_SER_FIRST_SEQ_OFFSET 20u
#define ENTRY_SER_LAST_SEQ_OFFSET 24u
#define ENTRY_SER_SESSION_ID_OFFSET 28u
#define ENTRY_SER_DIGEST_OFFSET (28u + PADDLE_BLE_SESSION_ID_LEN)
#define ENTRY_SER_CHECKSUM_OFFSET (ENTRY_SER_DIGEST_OFFSET + PADDLE_BLE_SESSION_DIGEST_LEN)
// Remaining bytes up to PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX are reserved/padding (TBD).

typedef enum {
    ENTRY_FLAG_SYNCED = 1u << 0,
} entry_flag_t;

static void put_u16_le(uint8_t *b, uint16_t v) {
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8) & 0xFFu);
    b[2] = (uint8_t)((v >> 16) & 0xFFu);
    b[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint16_t get_u16_le(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}

static uint32_t get_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static uint16_t checksum_placeholder(const uint8_t *data, size_t len) {
    // DRAFT/TBD: simple sum placeholder, NOT cryptographic and NOT protocol-final.
    uint32_t sum = 0;
    for (size_t i = 0; i < len; ++i) sum += data[i];
    return (uint16_t)(sum & 0xFFFFu);
}

int paddle_ble_session_index_query_validate(const paddle_ble_session_index_query_t *query) {
    if (!query) return -1;
    if (query->max_entries > PADDLE_BLE_MAX_SESSION_INDEX) return -1;
    // requested_offset is uint16_t; upper bound against total sessions is enforced
    // by caller/service when total is known. TODO(protocol): define paging limits.
    return 0;
}

int paddle_ble_session_index_entry_serialize(uint8_t out[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX],
                                             const paddle_ble_session_index_entry_t *entry) {
    if (!out || !entry) return -1;
    if (ENTRY_SER_CHECKSUM_OFFSET + 2u > PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) return -1;
    if ((size_t)entry->state > 0xFFu) return -1;

    memset(out, 0, PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX);
    out[ENTRY_SER_VER_OFFSET] = (uint8_t)PADDLE_BLE_SESSION_INDEX_ENTRY_SER_VER;
    out[ENTRY_SER_FLAGS_OFFSET] = entry->synced ? ENTRY_FLAG_SYNCED : 0u;
    out[ENTRY_SER_STATE_OFFSET] = (uint8_t)entry->state;
    out[ENTRY_SER_RESERVED0_OFFSET] = 0u; // TODO(protocol): reserved/version flags

    put_u32_le(out + ENTRY_SER_START_MS_OFFSET, entry->start_ms);
    put_u32_le(out + ENTRY_SER_END_MS_OFFSET, entry->end_ms);
    put_u32_le(out + ENTRY_SER_EVENT_COUNT_OFFSET, entry->event_count);
    put_u32_le(out + ENTRY_SER_BYTE_LENGTH_OFFSET, entry->byte_length);
    put_u32_le(out + ENTRY_SER_FIRST_SEQ_OFFSET, entry->first_sequence);
    put_u32_le(out + ENTRY_SER_LAST_SEQ_OFFSET, entry->last_sequence);
    memcpy(out + ENTRY_SER_SESSION_ID_OFFSET, entry->session_id, PADDLE_BLE_SESSION_ID_LEN);
    memcpy(out + ENTRY_SER_DIGEST_OFFSET, entry->content_digest, PADDLE_BLE_SESSION_DIGEST_LEN);

    uint16_t csum = checksum_placeholder(out, ENTRY_SER_CHECKSUM_OFFSET);
    put_u16_le(out + ENTRY_SER_CHECKSUM_OFFSET, csum);
    // Trailing bytes remain zero (reserved/padding TBD).
    return 0;
}

int paddle_ble_session_index_entry_deserialize(paddle_ble_session_index_entry_t *entry,
                                               const uint8_t in[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX]) {
    if (!entry || !in) return -1;
    if (ENTRY_SER_CHECKSUM_OFFSET + 2u > PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) return -1;

    uint8_t ver = in[ENTRY_SER_VER_OFFSET];
    if (ver != (uint8_t)PADDLE_BLE_SESSION_INDEX_ENTRY_SER_VER) {
        // TODO(protocol): support version negotiation/migration once frozen.
        return -1;
    }

    uint16_t expected = checksum_placeholder(in, ENTRY_SER_CHECKSUM_OFFSET);
    uint16_t got = get_u16_le(in + ENTRY_SER_CHECKSUM_OFFSET);
    if (expected != got) {
        return -1;
    }

    uint8_t state = in[ENTRY_SER_STATE_OFFSET];
    if (state > (uint8_t)PADDLE_BLE_SESSION_STATE_OVERFLOWED) {
        // TODO(protocol): define unknown-state handling; reject for draft safety.
        return -1;
    }

    memset(entry, 0, sizeof(*entry));
    entry->start_ms = get_u32_le(in + ENTRY_SER_START_MS_OFFSET);
    entry->end_ms = get_u32_le(in + ENTRY_SER_END_MS_OFFSET);
    entry->event_count = get_u32_le(in + ENTRY_SER_EVENT_COUNT_OFFSET);
    entry->byte_length = get_u32_le(in + ENTRY_SER_BYTE_LENGTH_OFFSET);
    entry->first_sequence = get_u32_le(in + ENTRY_SER_FIRST_SEQ_OFFSET);
    entry->last_sequence = get_u32_le(in + ENTRY_SER_LAST_SEQ_OFFSET);
    entry->state = (paddle_ble_session_state_t)state;
    entry->synced = (in[ENTRY_SER_FLAGS_OFFSET] & ENTRY_FLAG_SYNCED) != 0;
    memcpy(entry->session_id, in + ENTRY_SER_SESSION_ID_OFFSET, PADDLE_BLE_SESSION_ID_LEN);
    memcpy(entry->content_digest, in + ENTRY_SER_DIGEST_OFFSET, PADDLE_BLE_SESSION_DIGEST_LEN);
    return 0;
}

#define PAGE_SER_VER_OFFSET 0u
#define PAGE_SER_FLAGS_OFFSET 1u
#define PAGE_SER_TOTAL_OFFSET 2u
#define PAGE_SER_OFFSET_OFFSET 4u
#define PAGE_SER_COUNT_OFFSET 6u
#define PAGE_SER_RESERVED_OFFSET 8u
#define PAGE_SER_ENTRIES_OFFSET 12u
#define PAGE_SER_HEADER_SIZE 12u

int paddle_ble_session_index_page_serialize(uint8_t *out,
                                            size_t out_cap,
                                            size_t *out_len,
                                            const paddle_ble_session_index_page_t *page) {
    if (out_len) *out_len = 0;
    if (!out || !page) return -1;
    if (out_cap < PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX) return -1;
    if (page->entry_count > PADDLE_BLE_MAX_SESSION_INDEX) return -1;
    if (page->offset > 0xFFFFu || page->total_sessions > 0xFFFFu || page->entry_count > 0xFFFFu) return -1;

    size_t needed = PAGE_SER_HEADER_SIZE + ((size_t)page->entry_count * PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) + 2u; // +2 checksum TBD
    if (needed > out_cap || needed > PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX) return -1;

    memset(out, 0, needed);
    out[PAGE_SER_VER_OFFSET] = (uint8_t)PADDLE_BLE_SESSION_INDEX_PAGE_SER_VER;
    out[PAGE_SER_FLAGS_OFFSET] = page->has_more ? 1u : 0u;
    put_u16_le(out + PAGE_SER_TOTAL_OFFSET, page->total_sessions);
    put_u16_le(out + PAGE_SER_OFFSET_OFFSET, page->offset);
    put_u16_le(out + PAGE_SER_COUNT_OFFSET, page->entry_count);
    put_u16_le(out + PAGE_SER_RESERVED_OFFSET, 0u); // TODO(protocol): page flags/reserved

    size_t pos = PAGE_SER_ENTRIES_OFFSET;
    for (uint16_t i = 0; i < page->entry_count; ++i) {
        if (pos + PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX > out_cap) return -1;
        if (paddle_ble_session_index_entry_serialize(out + pos, &page->entries[i]) != 0) return -1;
        pos += PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX;
    }

    uint16_t csum = checksum_placeholder(out, pos);
    put_u16_le(out + pos, csum);
    pos += 2u;

    if (out_len) *out_len = pos;
    return 0;
}

int paddle_ble_session_index_page_deserialize(paddle_ble_session_index_page_t *page,
                                              const uint8_t *in,
                                              size_t in_len) {
    if (!page || !in) return -1;
    memset(page, 0, sizeof(*page));
    if (in_len < PAGE_SER_HEADER_SIZE + 2u) return -1;
    if (in_len > PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX) return -1;

    uint8_t ver = in[PAGE_SER_VER_OFFSET];
    if (ver != (uint8_t)PADDLE_BLE_SESSION_INDEX_PAGE_SER_VER) {
        return -1; // TODO(protocol): versioned migration
    }

    uint16_t total = get_u16_le(in + PAGE_SER_TOTAL_OFFSET);
    uint16_t offset = get_u16_le(in + PAGE_SER_OFFSET_OFFSET);
    uint16_t count = get_u16_le(in + PAGE_SER_COUNT_OFFSET);
    if (count > PADDLE_BLE_MAX_SESSION_INDEX) return -1;

    size_t needed = PAGE_SER_HEADER_SIZE + ((size_t)count * PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) + 2u;
    if (needed > in_len) return -1;

    size_t csum_pos = needed - 2u;
    uint16_t expected = checksum_placeholder(in, csum_pos);
    uint16_t got = get_u16_le(in + csum_pos);
    if (expected != got) return -1;

    page->total_sessions = total;
    page->offset = offset;
    page->entry_count = count;
    page->has_more = (in[PAGE_SER_FLAGS_OFFSET] & 1u) != 0;

    size_t pos = PAGE_SER_ENTRIES_OFFSET;
    for (uint16_t i = 0; i < count; ++i) {
        if (paddle_ble_session_index_entry_deserialize(&page->entries[i], in + pos) != 0) {
            memset(page, 0, sizeof(*page));
            return -1;
        }
        pos += PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// DRAFT: GATT read/notify/write handler stubs (non-blocking, bounds-checked).
// These do not touch radio/flash/sensor paths. Real stack callbacks must remain
// short and defer work to poll() (docs/paddle.md §5, §6).
// ---------------------------------------------------------------------------

static bool uuid_eq(const char *a, const char *b) {
    if (!a || !b) return false;
    return strcmp(a, b) == 0;
}

static paddle_ble_gatt_status_t serialize_device_info_draft(uint8_t *out,
                                                            size_t out_cap,
                                                            size_t *out_len,
                                                            const paddle_ble_device_info_t *info) {
    // DRAFT/TBD layout placeholder. Do not treat as protocol-final.
    // Layout: [ver:u8][battery:u8][proto:u16le][schema:u16le][caps:u32le]
    //         [device_id[8]][fw_ver[16]][hw_rev[16]] = 50 bytes, zero-padded to max.
    const size_t draft_len = 50u;
    if (!out || !out_len || !info) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (out_cap < draft_len) return PADDLE_BLE_GATT_STATUS_NO_MEM;
    memset(out, 0, draft_len);
    out[0] = 0u; // DRAFT serialization version
    out[1] = info->battery_percent;
    put_u16_le(out + 2, info->protocol_version);
    put_u16_le(out + 4, info->schema_version);
    put_u32_le(out + 6, info->capability_flags);
    memcpy(out + 10, info->device_id, PADDLE_BLE_DEVICE_ID_LEN);
    memcpy(out + 18, info->firmware_version, PADDLE_BLE_FW_VERSION_LEN);
    memcpy(out + 34, info->hardware_revision, PADDLE_BLE_HW_REV_LEN);
    *out_len = draft_len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

static paddle_ble_gatt_status_t serialize_status_draft(uint8_t *out,
                                                       size_t out_cap,
                                                       size_t *out_len,
                                                       const paddle_ble_transfer_status_t *st,
                                                       paddle_ble_error_t last_error) {
    // DRAFT/TBD: [ver:u8][sync_state:u8][last_error:u16le][resume:u32le][expected:u32le][transferred:u32le]
    const size_t draft_len = 18u;
    if (!out || !out_len || !st) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (out_cap < draft_len) return PADDLE_BLE_GATT_STATUS_NO_MEM;
    memset(out, 0, draft_len);
    out[0] = 0u;
    out[1] = (uint8_t)st->sync_state;
    put_u16_le(out + 2, (uint16_t)last_error);
    put_u32_le(out + 4, st->resume_cursor);
    put_u32_le(out + 8, st->expected_bytes);
    put_u32_le(out + 12, st->transferred_bytes);
    *out_len = draft_len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_gatt_handle_read(const char *char_uuid,
                                                     uint16_t att_offset,
                                                     uint8_t *out,
                                                     size_t out_cap,
                                                     size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!char_uuid || !out || !out_len) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;

    uint8_t scratch[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t value_len = 0;
    paddle_ble_gatt_status_t st = PADDLE_BLE_GATT_STATUS_NOT_FOUND;

    if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_DEVICE_INFO)) {
        st = serialize_device_info_draft(scratch, sizeof(scratch), &value_len, &g_ble.device_info);
    } else if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_SESSION_INDEX)) {
        paddle_ble_session_index_page_t page;
        paddle_ble_session_index_query_t q;
        memset(&q, 0, sizeof(q));
        q.requested_offset = g_ble.session_index.oldest_index;
        q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
        q.include_synced = true;
        // DRAFT/TBD: real implementation should page from journal-backed index.
        if (paddle_ble_get_session_index_page(&q, &page) != 0) {
            return PADDLE_BLE_GATT_STATUS_BUSY;
        }
        if (paddle_ble_session_index_page_serialize(scratch, sizeof(scratch), &value_len, &page) != 0) {
            return PADDLE_BLE_GATT_STATUS_UNSUPPORTED;
        }
        st = PADDLE_BLE_GATT_STATUS_OK;
    } else if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_STATUS_ERROR)) {
        st = serialize_status_draft(scratch, sizeof(scratch), &value_len, &g_ble.transfer_status, g_ble.last_error);
    } else if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL) ||
               uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_DATA_CHUNK)) {
        // Write/notify-oriented characteristics: read not supported in this draft stub.
        return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
    } else {
        return PADDLE_BLE_GATT_STATUS_NOT_FOUND;
    }

    if (st != PADDLE_BLE_GATT_STATUS_OK) return st;
    if ((size_t)att_offset > value_len) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;

    size_t remaining = value_len - (size_t)att_offset;
    size_t copy_len = remaining < out_cap ? remaining : out_cap;
    if (copy_len > 0) {
        memcpy(out, scratch + att_offset, copy_len);
    }
    *out_len = copy_len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_gatt_handle_notify(const char *char_uuid,
                                                       const uint8_t *payload,
                                                       size_t payload_len) {
    if (!char_uuid) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (payload_len > 0 && !payload) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;

    const paddle_ble_gatt_service_desc_t *svc = paddle_ble_gatt_get_service_desc();
    const paddle_ble_gatt_char_desc_t *found = NULL;
    for (size_t i = 0; i < svc->char_count; ++i) {
        if (uuid_eq(svc->chars[i].uuid, char_uuid)) {
            found = &svc->chars[i];
            break;
        }
    }
    if (!found) return PADDLE_BLE_GATT_STATUS_NOT_FOUND;
    if ((found->properties & PADDLE_BLE_GATT_PROP_NOTIFY) == 0) {
        return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
    }
    if (found->max_len > 0 && payload_len > (size_t)found->max_len) {
        return PADDLE_BLE_GATT_STATUS_NO_MEM;
    }

    // DRAFT/TBD: record intent only. No radio I/O, no queue allocation, no blocking.
    // TODO(Phase 2): check CCCD subscription, negotiated MTU, enqueue notification.
    (void)payload;
    (void)payload_len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_gatt_handle_write(const char *char_uuid,
                                                      const uint8_t *payload,
                                                      size_t payload_len) {
    if (!char_uuid) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (payload_len > 0 && !payload) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;

    if (!uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL)) {
        // TODO(Phase 2): support additional writable chars with explicit validation.
        return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
    }

    if (payload_len > 32u) { // matches draft descriptor max_len for transfer control
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return PADDLE_BLE_GATT_STATUS_NO_MEM;
    }

    // DRAFT/TBD: validate only; do not parse/mutate transfer state machine here.
    // TODO(Phase 2): decode transfer commands, validate ranges/cursors, update state.
    (void)payload;
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    return PADDLE_BLE_GATT_STATUS_OK;
}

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

int paddle_ble_get_session_index_page(const paddle_ble_session_index_query_t *query,
                                      paddle_ble_session_index_page_t *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!g_ble.initialized || !query) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    // DRAFT: snapshot paging over in-memory index. TODO(Phase 2): back by
    // journal metadata with stable ordering, filtering, and bounds checks.
    uint16_t offset = query->requested_offset;
    uint16_t max_entries = query->max_entries;
    if (max_entries > PADDLE_BLE_MAX_SESSION_INDEX) max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
    out->total_sessions = g_ble.session_index.total_sessions;
    out->offset = offset;
    if (offset >= g_ble.session_index.entry_count) {
        out->entry_count = 0;
        out->has_more = false;
        return 0;
    }
    uint16_t remaining = (uint16_t)(g_ble.session_index.entry_count - offset);
    uint16_t count = remaining < max_entries ? remaining : max_entries;
    for (uint16_t i = 0; i < count; ++i) {
        out->entries[i] = g_ble.session_index.entries[offset + i];
    }
    out->entry_count = count;
    out->has_more = (uint16_t)(offset + count) < g_ble.session_index.entry_count;
    return 0;
}

const paddle_ble_gatt_service_desc_t *paddle_ble_gatt_get_service_desc(void) {
    return &g_paddle_gatt_service;
}

int paddle_ble_gatt_service_init(void) {
    if (!g_ble.initialized) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    if (g_gatt_service_initialized) {
        return 0;
    }
    // TODO(Phase 0 BLE spike): register service/characteristics with selected
    // stack (Adafruit Bluefruit nRF52 or ArduinoBLE). Must be non-blocking.
    g_gatt_service_initialized = true;
    return 0;
}

int paddle_ble_gatt_poll(void) {
    if (!g_ble.initialized) {
        return -1;
    }
    // TODO(Phase 2): process GATT notifications/indications/writes in a
    // non-blocking manner. Never perform flash/sensor work here.
    (void)g_gatt_service_initialized;
    return 0;
}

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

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
    uint16_t mtu;                 // negotiated MTU; 0 when unknown/disconnected
    paddle_ble_error_t last_error;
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

// Session index paging placeholder (non-blocking). Returns 0 on success, -1 on
// invalid args/uninitialized state. Page is zeroed on error.
// TODO(Phase 2): back by journal metadata; enforce bounds and stable ordering.
int paddle_ble_get_session_index_page(const paddle_ble_session_index_query_t *query,
                                      paddle_ble_session_index_page_t *out);

// Non-blocking GATT service placeholders. Real stack registration/callback
// dispatch must not block IMU acquisition or journal commits.
// TODO(Phase 0 BLE spike): bind these to selected stack's GATT server.
const paddle_ble_gatt_service_desc_t *paddle_ble_gatt_get_service_desc(void);
int paddle_ble_gatt_service_init(void); // idempotent; may be called by paddle_ble_init
int paddle_ble_gatt_poll(void);         // non-blocking GATT event/notify placeholder

#ifdef __cplusplus
}
#endif

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// DRAFT BLE GATT service interface (Phase 2 prep, Phase 0/1 awareness).
// Must not block IMU acquisition or journal commits. See docs/paddle.md §6.

typedef struct {
    bool advertising;
    bool connected;
    uint16_t mtu;
} paddle_ble_status_t;

int paddle_ble_init(void);
int paddle_ble_start_advertising(void);
int paddle_ble_stop_advertising(void);
int paddle_ble_poll(void); // non-blocking; call from loop/task
void paddle_ble_get_status(paddle_ble_status_t *out);

#ifdef __cplusplus
}
#endif

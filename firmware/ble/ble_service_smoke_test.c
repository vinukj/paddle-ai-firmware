#include "ble_service.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_init_and_status(void) {
    paddle_ble_status_t status;
    memset(&status, 0, sizeof(status));

    assert(paddle_ble_init() == 0);
    paddle_ble_get_status(&status);
    assert(status.initialized);
    assert(!status.advertising);
    assert(!status.connected);
    assert(status.mtu == 0);
    assert(status.last_error == PADDLE_BLE_ERR_NONE);
}

static void test_advertise_control(void) {
    paddle_ble_status_t status;

    assert(paddle_ble_start_advertising() == 0);
    paddle_ble_get_status(&status);
    assert(status.advertising);

    assert(paddle_ble_stop_advertising() == 0);
    paddle_ble_get_status(&status);
    assert(!status.advertising);
}

static void test_poll_non_blocking_contract_smoke(void) {
    // Smoke only: verifies stub returns promptly in single-threaded host test.
    // Real non-blocking/timing guarantees require hardware integration tests.
    for (int i = 0; i < 1000; ++i) {
        assert(paddle_ble_poll() == 0);
    }
}

static void test_device_info_and_session_index(void) {
    paddle_ble_device_info_t info;
    paddle_ble_session_index_t index;
    paddle_ble_transfer_status_t transfer;

    memset(&info, 0, sizeof(info));
    memset(&index, 0, sizeof(index));
    memset(&transfer, 0, sizeof(transfer));

    paddle_ble_get_device_info(&info);
    assert(info.protocol_version == 0);
    assert(info.schema_version == 0);
    assert(info.battery_percent == 0xFF);
    assert(strcmp(info.hardware_revision, "xiao-nrf52840") == 0);

    paddle_ble_get_session_index(&index);
    assert(index.total_sessions == 0);
    assert(index.entry_count == 0);

    paddle_ble_get_transfer_status(&transfer);
    assert(transfer.sync_state == PADDLE_BLE_SYNC_IDLE);
    assert(transfer.last_error == PADDLE_BLE_ERR_NONE);
    assert(transfer.resume_cursor == 0);
}

int main(void) {
    test_init_and_status();
    test_advertise_control();
    test_poll_non_blocking_contract_smoke();
    test_device_info_and_session_index();
    puts("ble_service_smoke_test: PASS");
    return 0;
}

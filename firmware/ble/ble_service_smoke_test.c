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
    assert(PADDLE_BLE_DEVICE_INFO_SERIALIZED_MAX > 0);
    assert(PADDLE_BLE_CAP_BLE_SYNC != 0);

    paddle_ble_get_session_index(&index);
    assert(index.total_sessions == 0);
    assert(index.newest_sequence_hint == 0);
    assert(index.oldest_index == 0);
    assert(index.entry_count == 0);
    assert(PADDLE_BLE_MAX_SESSION_INDEX >= 1);

    paddle_ble_get_transfer_status(&transfer);
    assert(transfer.sync_state == PADDLE_BLE_SYNC_IDLE);
    assert(transfer.last_error == PADDLE_BLE_ERR_NONE);
    assert(transfer.resume_cursor == 0);
}

static void test_gatt_service_placeholders(void) {
    const paddle_ble_gatt_service_desc_t *svc = paddle_ble_gatt_get_service_desc();
    assert(svc != NULL);
    assert(svc->service_uuid != NULL);
    assert(strcmp(svc->service_uuid, PADDLE_BLE_UUID_SERVICE_PADDLE) == 0);
    assert(svc->chars != NULL);
    assert(svc->char_count == 5);

    assert(strcmp(svc->chars[0].uuid, PADDLE_BLE_UUID_CHAR_DEVICE_INFO) == 0);
    assert((svc->chars[0].properties & PADDLE_BLE_GATT_PROP_READ) != 0);
    assert(svc->chars[1].properties & PADDLE_BLE_GATT_PROP_NOTIFY);
    assert(svc->chars[4].max_len > 0);

    assert(paddle_ble_gatt_service_init() == 0);
    assert(paddle_ble_gatt_poll() == 0);
}

static void test_session_index_page_placeholder(void) {
    paddle_ble_session_index_query_t query;
    paddle_ble_session_index_page_t page;
    paddle_ble_status_t status;

    memset(&query, 0, sizeof(query));
    memset(&page, 0xA5, sizeof(page));

    query.requested_offset = 0;
    query.max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
    query.include_synced = true;

    assert(paddle_ble_get_session_index_page(&query, &page) == 0);
    assert(page.total_sessions == 0);
    assert(page.offset == 0);
    assert(page.entry_count == 0);
    assert(!page.has_more);

    query.max_entries = PADDLE_BLE_MAX_SESSION_INDEX + 1;
    assert(paddle_ble_get_session_index_page(&query, &page) == -1);
    paddle_ble_get_status(&status);
    assert(status.last_error == PADDLE_BLE_ERR_OUT_OF_RANGE);

    assert(paddle_ble_get_session_index_page(NULL, &page) == -1);
}

int main(void) {
    test_init_and_status();
    test_advertise_control();
    test_poll_non_blocking_contract_smoke();
    test_device_info_and_session_index();
    test_gatt_service_placeholders();
    test_session_index_page_placeholder();
    puts("ble_service_smoke_test: PASS");
    return 0;
}

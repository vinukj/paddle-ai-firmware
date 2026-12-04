/*
 * Host cc smoke tests for DRAFT/TBD BLE notify outbox, MTU-aware chunk sizing,
 * backpressure/error status, and non-blocking poll behavior (docs/paddle.md §6).
 *
 * DRAFT/TBD: NOT protocol-final. Validates stub bounds/behavior only.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/tests/test_ble_notify_mtu_outbox.c \
 *     -o /tmp/test_ble_notify_mtu_outbox && /tmp/test_ble_notify_mtu_outbox
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"

static void fill_session_id(uint8_t id[PADDLE_BLE_SESSION_ID_LEN], uint8_t seed) {
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) id[i] = (uint8_t)(seed + (uint8_t)i);
}

static void test_mtu_aware_chunk_sizing(void) {
    assert(paddle_ble_init() == 0);

    /* DRAFT/TBD: unknown MTU (0) keeps permissive stub cap for compatibility. */
    assert(paddle_ble_gatt_get_negotiated_mtu() == 0);
    assert(paddle_ble_gatt_max_notify_payload() == PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX);
    assert(paddle_ble_transfer_effective_chunk_size(0) == PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES);
    assert(paddle_ble_transfer_effective_chunk_size(64) == 64);
    assert(paddle_ble_transfer_effective_chunk_size(9999) == PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES);

    /* Negotiated default ATT MTU 23 => 20-byte notify payload cap. */
    paddle_ble_gatt_set_negotiated_mtu(23);
    assert(paddle_ble_gatt_get_negotiated_mtu() == 23);
    assert(paddle_ble_gatt_max_notify_payload() == 20);
    assert(paddle_ble_transfer_effective_chunk_size(0) == 20);
    assert(paddle_ble_transfer_effective_chunk_size(64) == 20);
    assert(paddle_ble_transfer_effective_chunk_size(10) == 10);

    /* Larger MTU increases cap, bounded by protocol/outbox max. */
    paddle_ble_gatt_set_negotiated_mtu(247);
    assert(paddle_ble_gatt_get_negotiated_mtu() == 247);
    assert(paddle_ble_gatt_max_notify_payload() == PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX);
    assert(paddle_ble_transfer_effective_chunk_size(0) == PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES);

    /* Clamp low/high MTU values (DRAFT/TBD). */
    paddle_ble_gatt_set_negotiated_mtu(1);
    assert(paddle_ble_gatt_get_negotiated_mtu() == PADDLE_BLE_ATT_MTU_DEFAULT);
    paddle_ble_gatt_set_negotiated_mtu(5000);
    assert(paddle_ble_gatt_get_negotiated_mtu() == PADDLE_BLE_ATT_MTU_MAX);

    /* Reset to unknown. */
    paddle_ble_gatt_set_negotiated_mtu(0);
    assert(paddle_ble_gatt_get_negotiated_mtu() == 0);
}

static void test_notify_outbox_enqueue_peek_pop_bounds(void) {
    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247); /* allow larger payload in outbox tests */

    paddle_ble_notify_outbox_status_t os;
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.capacity == PADDLE_BLE_NOTIFY_OUTBOX_CAP);
    assert(os.depth == 0);
    assert(!os.backpressure);

    uint8_t payload[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    assert(paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, payload, sizeof(payload)) ==
           PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == 1);
    assert(os.enqueued_total == 1);
    assert(os.last_payload_len == sizeof(payload));

    paddle_ble_notify_outbox_entry_t e;
    assert(paddle_ble_notify_outbox_peek(&e) == 0);
    assert(strcmp(e.char_uuid, PADDLE_BLE_UUID_CHAR_STATUS_ERROR) == 0);
    assert(e.payload_len == sizeof(payload));
    assert(memcmp(e.payload, payload, sizeof(payload)) == 0);

    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == 1); /* peek does not remove */

    memset(&e, 0, sizeof(e));
    assert(paddle_ble_notify_outbox_pop(&e) == 0);
    assert(e.payload_len == sizeof(payload));
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == 0);
    assert(os.dequeued_total == 1);

    /* Empty pop/peek bounds. */
    assert(paddle_ble_notify_outbox_peek(NULL) == -1);
    assert(paddle_ble_notify_outbox_pop(NULL) == -1);
    assert(paddle_ble_notify_outbox_peek(&e) == -1);
}

static void test_notify_backpressure_and_error_status(void) {
    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247);

    uint8_t payload[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    for (uint16_t i = 0; i < PADDLE_BLE_NOTIFY_OUTBOX_CAP; ++i) {
        assert(paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, payload, sizeof(payload)) ==
               PADDLE_BLE_GATT_STATUS_OK);
    }

    paddle_ble_notify_outbox_status_t os;
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == PADDLE_BLE_NOTIFY_OUTBOX_CAP);
    assert(os.backpressure);

    paddle_ble_gatt_status_t st =
        paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, payload, sizeof(payload));
    assert(st == PADDLE_BLE_GATT_STATUS_QUEUE_FULL);

    paddle_ble_status_t s;
    paddle_ble_get_status(&s);
    assert(s.last_error == PADDLE_BLE_ERR_BACKPRESSURE);
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.dropped_backpressure >= 1);

    /* Non-blocking poll while disconnected retains queue (DRAFT/TBD). */
    assert(paddle_ble_poll() == 0);
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == PADDLE_BLE_NOTIFY_OUTBOX_CAP);

    /* Connected poll drains boundedly, relieving backpressure. */
    paddle_ble_gatt_set_connected(true);
    assert(paddle_ble_poll() == 0);
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == PADDLE_BLE_NOTIFY_OUTBOX_CAP - 1);
    paddle_ble_get_status(&s);
    assert(s.last_error == PADDLE_BLE_ERR_NONE);
}

static void test_notify_bounds_checks(void) {
    uint8_t payload[8] = {0};
    assert(paddle_ble_init() == 0);

    assert(paddle_ble_gatt_handle_notify(NULL, payload, sizeof(payload)) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, NULL, 1) ==
           PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(paddle_ble_gatt_handle_notify("bad-uuid", payload, sizeof(payload)) == PADDLE_BLE_GATT_STATUS_NOT_FOUND);
    assert(paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, payload, sizeof(payload)) ==
           PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);

    /* MTU-aware oversized payload rejected (DRAFT/TBD bounds). */
    paddle_ble_gatt_set_negotiated_mtu(23); /* max 20 bytes */
    uint8_t big[21];
    memset(big, 0x11, sizeof(big));
    assert(paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, big, sizeof(big)) ==
           PADDLE_BLE_GATT_STATUS_NO_MEM);
    paddle_ble_status_t s;
    paddle_ble_get_status(&s);
    assert(s.last_error == PADDLE_BLE_ERR_INVALID_REQUEST);
}

static void test_mtu_aware_transfer_chunk_build(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t source[64];
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (uint8_t)i;
    fill_session_id(sid, 0x42);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(23); /* 20-byte effective chunk cap */
    assert(paddle_ble_transfer_attach_ram_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.expected_bytes = sizeof(source);
    req.chunk_size = 64; /* requested larger than MTU allows */
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.chunk_size == 20);

    paddle_ble_transfer_status_t st;
    paddle_ble_get_transfer_status(&st);
    assert(st.effective_chunk_size == 20);

    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    req.chunk_size = 64; /* should be clamped by MTU-aware sizing */
    paddle_ble_data_chunk_t chunk;
    assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_OK);
    assert(chunk.header.payload_len == 20);
    assert(paddle_ble_data_chunk_validate(&chunk) == 0);
}

static void test_poll_non_blocking_bounds(void) {
    assert(paddle_ble_init() == 0);
    assert(paddle_ble_poll() == 0); /* non-blocking, bounded */
    assert(paddle_ble_gatt_poll() == 0);

    paddle_ble_notify_outbox_status_t os;
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == 0);
}

static void test_uninitialized_poll_rejected(void) {
    /* DRAFT/TBD: this test assumes static stub state starts zeroed in a fresh process. */
    /* It is called first in main before any init. */
    assert(paddle_ble_poll() == -1);
    assert(paddle_ble_gatt_poll() == -1);
}

int main(void) {
    test_uninitialized_poll_rejected();
    test_mtu_aware_chunk_sizing();
    test_notify_outbox_enqueue_peek_pop_bounds();
    test_notify_backpressure_and_error_status();
    test_notify_bounds_checks();
    test_mtu_aware_transfer_chunk_build();
    test_poll_non_blocking_bounds();
    printf("test_ble_notify_mtu_outbox: PASS\r\n");
    return 0;
}

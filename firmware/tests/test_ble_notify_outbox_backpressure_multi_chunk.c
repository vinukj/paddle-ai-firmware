/*
 * Host cc integration test: BLE notify outbox backpressure during multi-chunk
 * transfer (docs/paddle.md §6, DRAFT/TBD).
 *
 * Exercises:
 * - Multi-chunk DATA_CHUNK notify enqueue during an active transfer
 * - Outbox backpressure when queue is full (QUEUE_FULL / ERR_BACKPRESSURE)
 * - Bounded, non-blocking poll/drain behavior under backpressure
 * - Recovery after poll drain: enqueue resumes and transfer can complete
 *
 * DRAFT/TBD: NOT protocol-final. UUIDs/layouts/CRCs/MTU/auth semantics must be
 * frozen in protocol/ before real sync implementation.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/storage/session_file.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/tests/test_ble_notify_outbox_backpressure_multi_chunk.c \
 *     -o /tmp/test_ble_notify_outbox_backpressure_multi_chunk && \
 *     /tmp/test_ble_notify_outbox_backpressure_multi_chunk
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"

static void fill_session_id(uint8_t id[PADDLE_BLE_SESSION_ID_LEN], uint8_t seed) {
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) {
        id[i] = (uint8_t)(seed + (uint8_t)i);
    }
}

static void drain_outbox_fully_connected(void) {
    /* DRAFT/TBD: gatt_poll drains at most one queued item per poll when connected. */
    for (int i = 0; i < 64; ++i) {
        paddle_ble_notify_outbox_status_t os;
        paddle_ble_notify_outbox_get_status(&os);
        if (os.depth == 0) return;
        assert(paddle_ble_gatt_poll() == 0);
    }
    paddle_ble_notify_outbox_status_t os;
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == 0);
}

static void test_backpressure_during_multi_chunk_transfer_and_recovery(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    /* Large enough to require more chunks than PADDLE_BLE_NOTIFY_OUTBOX_CAP. */
    uint8_t source[1200];
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (uint8_t)(i * 31u + 7u);
    fill_session_id(sid, 0xC3);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247); /* DRAFT/TBD: deterministic sizing */
    paddle_ble_gatt_set_connected(true);
    assert(paddle_ble_transfer_attach_ram_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.expected_bytes = (uint32_t)sizeof(source);
    req.chunk_size = PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES;
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

    paddle_ble_transfer_status_t st;
    paddle_ble_get_transfer_status(&st);
    assert(st.session_selected);
    assert(st.effective_chunk_size > 0);
    uint16_t chunk_size = st.effective_chunk_size;

    /* Phase A: enqueue DATA_CHUNK notifies without draining poll until outbox is full.
     * DRAFT/TBD: this simulates a producer outrunning notify pacing/connection events. */
    uint32_t chunk_index = 0;
    uint32_t transferred = 0;
    bool saw_backpressure = false;

    while (transferred < (uint32_t)sizeof(source)) {
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        req.chunk_index = chunk_index;
        req.chunk_size = chunk_size;

        paddle_ble_data_chunk_t chunk;
        paddle_ble_gatt_status_t bs =
            paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk);
        assert(bs == PADDLE_BLE_GATT_STATUS_OK);
        assert(paddle_ble_data_chunk_validate(&chunk) == 0);

        paddle_ble_gatt_status_t ns = paddle_ble_gatt_handle_notify(
            PADDLE_BLE_UUID_CHAR_DATA_CHUNK, chunk.payload, chunk.header.payload_len);
        if (ns == PADDLE_BLE_GATT_STATUS_QUEUE_FULL) {
            saw_backpressure = true;
            break;
        }
        assert(ns == PADDLE_BLE_GATT_STATUS_OK);

        transferred += chunk.header.payload_len;
        chunk_index++;
        /* Safety bound: we should hit backpressure well before consuming source. */
        assert(chunk_index <= PADDLE_BLE_NOTIFY_OUTBOX_CAP + 1u);
    }

    assert(saw_backpressure);
    assert(transferred < (uint32_t)sizeof(source));

    paddle_ble_notify_outbox_status_t os;
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.capacity == PADDLE_BLE_NOTIFY_OUTBOX_CAP);
    assert(os.depth == PADDLE_BLE_NOTIFY_OUTBOX_CAP);
    assert(os.backpressure);
    assert(os.dropped_backpressure >= 1);

    paddle_ble_status_t ble_st;
    paddle_ble_get_status(&ble_st);
    assert(ble_st.last_error == PADDLE_BLE_ERR_BACKPRESSURE);

    /* Transfer state remains coherent/selected while outbox is backpressured (DRAFT/TBD). */
    paddle_ble_get_transfer_status(&st);
    assert(st.session_selected);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_RAM);
    assert(st.source_len == (uint32_t)sizeof(source));

    /* Phase B: bounded, non-blocking drain. One poll drains at most one item when connected. */
    for (uint16_t expected_depth = PADDLE_BLE_NOTIFY_OUTBOX_CAP; expected_depth > 0; --expected_depth) {
        paddle_ble_notify_outbox_get_status(&os);
        assert(os.depth == expected_depth);
        assert(paddle_ble_poll() == 0); /* non-blocking, bounded */
        paddle_ble_notify_outbox_get_status(&os);
        assert(os.depth == expected_depth - 1u);
    }

    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == 0);
    assert(!os.backpressure);
    paddle_ble_get_status(&ble_st);
    assert(ble_st.last_error == PADDLE_BLE_ERR_NONE);

    /* Phase C: recovery - continue multi-chunk transfer after drain and complete. */
    /* Reset transfer/session state for a clean recovery flow (DRAFT/TBD). */
    assert(paddle_ble_transfer_attach_ram_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.expected_bytes = (uint32_t)sizeof(source);
    req.chunk_size = PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES;
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);

    chunk_index = 0;
    transferred = 0;
    while (transferred < (uint32_t)sizeof(source)) {
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        req.chunk_index = chunk_index;
        req.chunk_size = chunk_size;
        req.resume_cursor = transferred;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);

        paddle_ble_data_chunk_t chunk;
        assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_OK);
        assert(paddle_ble_data_chunk_validate(&chunk) == 0);

        paddle_ble_gatt_status_t ns = paddle_ble_gatt_handle_notify(
            PADDLE_BLE_UUID_CHAR_DATA_CHUNK, chunk.payload, chunk.header.payload_len);
        assert(ns == PADDLE_BLE_GATT_STATUS_OK);

        assert(paddle_ble_poll() == 0); /* bounded drain */
        paddle_ble_notify_outbox_get_status(&os);
        assert(os.depth == 0);
        assert(!os.backpressure);

        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        req.chunk_index = chunk_index;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);

        transferred += chunk.header.payload_len;
        chunk_index++;
    }

    assert(transferred == (uint32_t)sizeof(source));
    paddle_ble_get_transfer_status(&st);
    assert(st.sync_state == PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK);

    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.sync_state == PADDLE_BLE_SYNC_COMPLETE);

    drain_outbox_fully_connected();
    paddle_ble_transfer_detach_source();
}

int main(void) {
    test_backpressure_during_multi_chunk_transfer_and_recovery();
    printf("test_ble_notify_outbox_backpressure_multi_chunk: PASS\r\n");
    return 0;
}

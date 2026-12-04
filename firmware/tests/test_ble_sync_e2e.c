/*
 * Host cc end-to-end smoke test for DRAFT/TBD BLE sync stubs (docs/paddle.md §6).
 *
 * Exercises a coherent non-blocking draft flow:
 * - attach RAM/session_file source
 * - request chunk (transfer control)
 * - build chunk
 * - enqueue notify/outbox
 * - poll drain (bounded, non-blocking)
 * - commit ack
 * - delete guard (reject before commit ACK, allow after)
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
 *     firmware/tests/test_ble_sync_e2e.c \
 *     -o /tmp/test_ble_sync_e2e && /tmp/test_ble_sync_e2e
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"
#include "firmware/storage/session_file.h"

static void fill_session_id(uint8_t id[PADDLE_BLE_SESSION_ID_LEN], uint8_t seed) {
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) id[i] = (uint8_t)(seed + (uint8_t)i);
}

static void make_req(paddle_ble_transfer_control_request_t *req,
                     paddle_ble_transfer_cmd_type_t cmd,
                     const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN]) {
    memset(req, 0, sizeof(*req));
    req->version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req->cmd = cmd;
    memcpy(req->session_id, session_id, PADDLE_BLE_SESSION_ID_LEN);
}

static void drain_outbox_connected(void) {
    /* DRAFT/TBD: gatt_poll drains at most one queued item per poll when connected. */
    paddle_ble_gatt_set_connected(true);
    for (int i = 0; i < 16; ++i) {
        paddle_ble_notify_outbox_status_t os;
        paddle_ble_notify_outbox_get_status(&os);
        if (os.depth == 0) return;
        assert(paddle_ble_gatt_poll() == 0);
    }
    paddle_ble_notify_outbox_status_t os;
    paddle_ble_notify_outbox_get_status(&os);
    assert(os.depth == 0);
}

static void run_e2e_sync_flow(const uint8_t sid[PADDLE_BLE_SESSION_ID_LEN],
                              paddle_ble_transfer_source_kind_t expected_kind,
                              uint32_t expected_source_len) {
    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    paddle_ble_transfer_status_t st;
    paddle_ble_status_t bs;

    /* SELECT_SESSION (DRAFT/TBD: establishes selected session + expected bytes). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION, sid);
    req.expected_bytes = expected_source_len;
    req.chunk_size = 64; /* DRAFT/TBD: may be clamped by MTU-aware sizing */
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    assert(rsp.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);

    paddle_ble_get_transfer_status(&st);
    assert(st.session_selected);
    assert(memcmp(st.selected_session_id, sid, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(st.source_kind == expected_kind);
    assert(st.source_len == expected_source_len);
    assert(st.expected_bytes == expected_source_len);
    assert(st.effective_chunk_size > 0);

    /* Delete guard: reject before phone commit ACK (MUST NOT delete unsynced). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);
    paddle_ble_get_transfer_status(&st);
    assert(!st.phone_commit_acked);
    assert(!st.deleted);

    uint16_t chunk_size = st.effective_chunk_size;
    uint32_t chunk_index = 0;
    uint32_t transferred = 0;

    while (transferred < expected_source_len) {
        /* REQUEST_CHUNK control (DRAFT/TBD: updates next chunk/size state). */
        make_req(&req, PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK, sid);
        req.chunk_index = chunk_index;
        req.chunk_size = chunk_size;
        req.resume_cursor = transferred;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

        /* BUILD_CHUNK from attached source (no explicit source pointer). */
        paddle_ble_data_chunk_t chunk;
        assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_OK);
        assert(chunk.header.chunk_index == chunk_index);
        assert(chunk.header.offset == transferred);
        assert(chunk.header.payload_len > 0);
        assert(chunk.header.payload_len <= chunk_size);
        assert(paddle_ble_data_chunk_validate(&chunk) == 0);

        bool is_last = (chunk.header.flags & 0x01u) != 0;
        uint32_t next_transferred = transferred + chunk.header.payload_len;
        if (next_transferred >= expected_source_len) {
            assert(is_last);
            assert(next_transferred == expected_source_len);
        } else {
            assert(!is_last);
        }

        /* ENQUEUE NOTIFY/OUTBOX (DRAFT/TBD: chunk payload enqueued as notify intent). */
        paddle_ble_gatt_status_t ns = paddle_ble_gatt_handle_notify(
            PADDLE_BLE_UUID_CHAR_DATA_CHUNK, chunk.payload, chunk.header.payload_len);
        assert(ns == PADDLE_BLE_GATT_STATUS_OK);

        paddle_ble_notify_outbox_status_t os;
        paddle_ble_notify_outbox_get_status(&os);
        assert(os.depth >= 1);
        assert(os.last_payload_len == chunk.header.payload_len);

        paddle_ble_notify_outbox_entry_t e;
        assert(paddle_ble_notify_outbox_peek(&e) == 0);
        assert(strcmp(e.char_uuid, PADDLE_BLE_UUID_CHAR_DATA_CHUNK) == 0);
        assert(e.payload_len == chunk.header.payload_len);
        assert(memcmp(e.payload, chunk.payload, chunk.header.payload_len) == 0);

        /* POLL DRAIN (bounded, non-blocking). */
        assert(paddle_ble_poll() == 0);
        paddle_ble_notify_outbox_get_status(&os);
        assert(os.depth == 0); /* drained one queued item when connected */
        assert(os.dequeued_total >= 1);

        paddle_ble_get_status(&bs);
        assert(bs.initialized);
        assert(bs.notify_outbox.depth == 0);

        /* CHUNK_ACK (DRAFT/TBD: advances transferred/progress; may reach AWAITING_COMMIT_ACK). */
        make_req(&req, PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK, sid);
        req.chunk_index = chunk_index;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

        transferred = next_transferred;
        chunk_index++;

        paddle_ble_get_transfer_status(&st);
        assert(st.transferred_bytes >= transferred);
        if (transferred >= expected_source_len) {
            assert(st.sync_state == PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK);
        } else {
            assert(st.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);
        }
    }

    /* Delete guard still holds until commit ACK. */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);

    /* PHONE_COMMIT_ACK (DRAFT/TBD: phone verified+committed). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.sync_state == PADDLE_BLE_SYNC_COMPLETE);

    /* DELETE after commit ACK allowed (DRAFT/TBD in-memory marker only). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.delete_requested);
    assert(st.deleted);

    /* Outbox should remain drainable/non-blocking after flow. */
    drain_outbox_connected();
}

static void test_e2e_ram_source_sync(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t source[180];
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (uint8_t)(i * 17u + 3u);
    fill_session_id(sid, 0xA1);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247); /* DRAFT/TBD: deterministic sizing */
    paddle_ble_gatt_set_connected(true);
    assert(paddle_ble_transfer_attach_ram_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);

    run_e2e_sync_flow(sid, PADDLE_BLE_TRANSFER_SOURCE_RAM, (uint32_t)sizeof(source));

    paddle_ble_transfer_detach_source();
    paddle_ble_transfer_status_t st;
    paddle_ble_get_transfer_status(&st);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_NONE);
}

static void test_e2e_session_file_source_sync(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 0xB2);

    /* Build a small committed session_file in a RAM buffer (DRAFT/TBD framing). */
    uint8_t file_buf[512];
    memset(file_buf, 0xFF, sizeof(file_buf));
    paddle_session_file_t sf;
    assert(paddle_session_file_init(&sf, file_buf, sizeof(file_buf)) == PADDLE_JOURNAL_OK);

    paddle_session_header_v0_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.header_magic, "PDSH", 4);
    hdr.header_version = 0; /* DRAFT/TBD */
    hdr.schema_version = 0;
    hdr.protocol_version = 0;
    hdr.imu_accel_range_g = 16;
    hdr.imu_gyro_range_dps = 2000;
    hdr.imu_odr_hz = 200;
    hdr.accel_scale_q16 = 1u << 16;
    hdr.gyro_scale_q16 = 1u << 16;
    hdr.record_size_bytes = PADDLE_CE_V0_SIZE;
    hdr.session_status = 0; /* DRAFT/TBD */
    assert(paddle_session_file_write_header(&sf, &hdr) == PADDLE_JOURNAL_OK);
    assert(paddle_session_file_checkpoint(&sf, 0) == PADDLE_JOURNAL_OK);

    paddle_session_file_info_t info;
    assert(paddle_session_file_get_info(&sf, &info) == PADDLE_JOURNAL_OK);
    assert(info.committed_pos > 0);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247);
    paddle_ble_gatt_set_connected(true);
    assert(paddle_ble_transfer_attach_session_file_source(sid, &sf) == PADDLE_BLE_GATT_STATUS_OK);

    run_e2e_sync_flow(sid, PADDLE_BLE_TRANSFER_SOURCE_SESSION_FILE, info.committed_pos);

    paddle_ble_transfer_detach_source();
}

int main(void) {
    test_e2e_ram_source_sync();
    test_e2e_session_file_source_sync();
    printf("test_ble_sync_e2e: PASS\r\n");
    return 0;
}

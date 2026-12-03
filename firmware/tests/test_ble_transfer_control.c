/*
 * Host smoke tests for Phase 2 BLE transfer control/data chunk draft stubs
 * (docs/paddle.md §6).
 *
 * Covers (DRAFT/TBD, NOT protocol-final):
 * - Transfer control request/response structures + bounds validation
 * - Data chunk request/response structures + bounds validation
 * - Bounds-checked handlers
 * - Non-blocking state transitions for resume/chunk/ack/delete
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/tests/test_ble_transfer_control.c \
 *     -o /tmp/test_ble_transfer_control && /tmp/test_ble_transfer_control
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"

static void fill_session_id(uint8_t id[PADDLE_BLE_SESSION_ID_LEN], uint8_t seed) {
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) id[i] = (uint8_t)(seed + (uint8_t)i);
}

static void make_select_req(paddle_ble_transfer_control_request_t *req,
                            const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
                            uint32_t expected_bytes,
                            uint16_t chunk_size) {
    memset(req, 0, sizeof(*req));
    req->version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req->cmd = PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION;
    memcpy(req->session_id, session_id, PADDLE_BLE_SESSION_ID_LEN);
    req->expected_bytes = expected_bytes;
    req->chunk_size = chunk_size;
}

static void test_request_validation_bounds(void) {
    paddle_ble_transfer_control_request_t req;
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 1);

    assert(paddle_ble_transfer_control_request_validate(NULL) == -1);

    make_select_req(&req, sid, 100, 64);
    assert(paddle_ble_transfer_control_request_validate(&req) == 0);

    req.version = 99; // DRAFT/TBD: unknown version rejected
    assert(paddle_ble_transfer_control_request_validate(&req) == -1);

    make_select_req(&req, sid, 100, 64);
    req.cmd = PADDLE_BLE_TRANSFER_CMD_NONE;
    assert(paddle_ble_transfer_control_request_validate(&req) == -1);

    make_select_req(&req, sid, 100, 64);
    req.cmd = (paddle_ble_transfer_cmd_type_t)99;
    assert(paddle_ble_transfer_control_request_validate(&req) == -1);

    make_select_req(&req, sid, 100, (uint16_t)(PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES + 1u));
    assert(paddle_ble_transfer_control_request_validate(&req) == -1);
}

static void test_chunk_validation_bounds(void) {
    paddle_ble_data_chunk_t chunk;
    memset(&chunk, 0, sizeof(chunk));
    chunk.header.version = PADDLE_BLE_DATA_CHUNK_SER_VER;
    chunk.header.header_len = PADDLE_BLE_DATA_CHUNK_HEADER_SIZE;
    fill_session_id(chunk.header.session_id, 2);
    chunk.header.payload_len = 4;
    memcpy(chunk.payload, "test", 4);
    // compute CRC the same way handler does (CCITT-FALSE draft) by using build path in test below;
    // here verify invalid cases.
    assert(paddle_ble_data_chunk_validate(NULL) == -1);

    chunk.header.version = 1;
    assert(paddle_ble_data_chunk_validate(&chunk) == -1);
    chunk.header.version = PADDLE_BLE_DATA_CHUNK_SER_VER;

    chunk.header.header_len = 0;
    assert(paddle_ble_data_chunk_validate(&chunk) == -1);
    chunk.header.header_len = PADDLE_BLE_DATA_CHUNK_HEADER_SIZE;

    chunk.header.payload_len = PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES + 1u;
    assert(paddle_ble_data_chunk_validate(&chunk) == -1);
    chunk.header.payload_len = 4;

    memset(chunk.header.session_id, 0, sizeof(chunk.header.session_id));
    assert(paddle_ble_data_chunk_validate(&chunk) == -1);
    fill_session_id(chunk.header.session_id, 2);

    chunk.header.payload_crc16 = 0xBEEF; // wrong CRC
    assert(paddle_ble_data_chunk_validate(&chunk) == -1);
}

static void test_select_resume_chunk_ack_commit_delete_flow(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t source[128];
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (uint8_t)i;
    fill_session_id(sid, 7);

    assert(paddle_ble_init() == 0);
    assert(paddle_ble_transfer_set_test_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    paddle_ble_transfer_status_t st;

    // SELECT_SESSION
    make_select_req(&req, sid, (uint32_t)sizeof(source), 64);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    assert(rsp.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);
    paddle_ble_get_transfer_status(&st);
    assert(st.session_selected);
    assert(memcmp(st.selected_session_id, sid, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(st.expected_bytes == sizeof(source));
    assert(st.effective_chunk_size == 64);
    assert(!st.phone_commit_acked);
    assert(!st.deleted);

    // REQUEST_CHUNK 0
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    req.chunk_size = 64;
    paddle_ble_data_chunk_t chunk;
    assert(paddle_ble_transfer_build_chunk(&req, source, sizeof(source), &chunk) == PADDLE_BLE_GATT_STATUS_OK);
    assert(chunk.header.chunk_index == 0);
    assert(chunk.header.offset == 0);
    assert(chunk.header.payload_len == 64);
    assert(memcmp(chunk.payload, source, 64) == 0);
    assert(paddle_ble_data_chunk_validate(&chunk) == 0);

    // CHUNK_ACK 0
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.transferred_bytes == 64);
    assert(st.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);

    // RESUME from cursor 64 / chunk 1 (non-blocking state transition)
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_RESUME;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.resume_cursor = 64;
    req.chunk_index = 1;
    req.chunk_size = 64;
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    assert(rsp.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);
    paddle_ble_get_transfer_status(&st);
    assert(st.resume_cursor == 64);
    assert(st.next_chunk_index == 1);

    // Build chunk 1 via RESUME request
    paddle_ble_data_chunk_t chunk1;
    assert(paddle_ble_transfer_build_chunk(&req, source, sizeof(source), &chunk1) == PADDLE_BLE_GATT_STATUS_OK);
    assert(chunk1.header.chunk_index == 1);
    assert(chunk1.header.offset == 64);
    assert(chunk1.header.payload_len == 64);
    assert(paddle_ble_data_chunk_validate(&chunk1) == 0);

    // ACK chunk 1 -> last chunk (128 bytes total, 64+64)
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 1;
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.transferred_bytes == 128);
    assert(st.sync_state == PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK);

    // DELETE before commit ACK must be rejected
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);
    paddle_ble_get_transfer_status(&st);
    assert(!st.deleted);

    // PHONE_COMMIT_ACK
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.sync_state == PADDLE_BLE_SYNC_COMPLETE);

    // DELETE after commit ACK
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.delete_requested);
    assert(st.deleted);
}

static void test_handler_bounds_and_invalid_state(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t sid2[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t source[32];
    memset(source, 0xAB, sizeof(source));
    fill_session_id(sid, 10);
    fill_session_id(sid2, 11);

    assert(paddle_ble_init() == 0);
    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    paddle_ble_data_chunk_t chunk;

    // Null checks
    assert(paddle_ble_transfer_handle_control(NULL, &rsp) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    make_select_req(&req, sid, 32, 16);
    assert(paddle_ble_transfer_handle_control(&req, NULL) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(paddle_ble_transfer_build_chunk(NULL, source, sizeof(source), &chunk) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(paddle_ble_transfer_build_chunk(&req, source, sizeof(source), NULL) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    // Select with zero session id rejected
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION;
    req.expected_bytes = 32;
    req.chunk_size = 16;
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_INVALID);

    // Select valid
    make_select_req(&req, sid, 32, 16);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);

    // Resume with wrong session
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_RESUME;
    memcpy(req.session_id, sid2, PADDLE_BLE_SESSION_ID_LEN);
    req.resume_cursor = 0;
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_STATE);

    // Resume out of bounds
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_RESUME;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.resume_cursor = 33; // > expected_bytes
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_BOUNDS);

    // Build chunk wrong session
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid2, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    assert(paddle_ble_transfer_build_chunk(&req, source, sizeof(source), &chunk) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    // Build chunk out of range
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 99;
    req.chunk_size = 16;
    assert(paddle_ble_transfer_build_chunk(&req, source, sizeof(source), &chunk) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    // Build chunk with bad cmd
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_ble_transfer_build_chunk(&req, source, sizeof(source), &chunk) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    // Commit ACK in wrong state (TRANSFERRING, not awaiting commit)
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
}

static void test_delete_rejected_before_commit_ack(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 20);
    assert(paddle_ble_init() == 0);

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    make_select_req(&req, sid, 16, 16);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);

    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);
}

static void test_gatt_write_decodes_draft_transfer_control(void) {
    // DRAFT/TBD: verifies GATT write path decodes the draft fixed-layout control request.
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 30);
    assert(paddle_ble_init() == 0);

    uint8_t payload[PADDLE_BLE_TRANSFER_CTRL_MAX_PAYLOAD];
    memset(payload, 0, sizeof(payload));
    size_t off = 0;
    payload[off++] = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    payload[off++] = (uint8_t)PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION;
    memcpy(payload + off, sid, PADDLE_BLE_SESSION_ID_LEN); off += PADDLE_BLE_SESSION_ID_LEN;
    // resume_cursor u32le = 0
    off += 4;
    // chunk_index u32le = 0
    off += 4;
    // chunk_size u16le = 32
    payload[off++] = 32; payload[off++] = 0;
    // range_count u16le = 0
    off += 2;
    // expected_bytes u32le = 64
    payload[off++] = 64; payload[off++] = 0; payload[off++] = 0; payload[off++] = 0;
    // flags u32le = 0
    off += 4;
    assert(off <= sizeof(payload));

    paddle_ble_gatt_status_t st = paddle_ble_gatt_handle_write(
        PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, payload, off);
    assert(st == PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_status_t ts;
    paddle_ble_get_transfer_status(&ts);
    assert(ts.session_selected);
    assert(ts.expected_bytes == 64);
    assert(ts.effective_chunk_size == 32);
    assert(ts.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);
}

int main(void) {
    test_request_validation_bounds();
    test_chunk_validation_bounds();
    test_select_resume_chunk_ack_commit_delete_flow();
    test_handler_bounds_and_invalid_state();
    test_delete_rejected_before_commit_ack();
    test_gatt_write_decodes_draft_transfer_control();
    puts("test_ble_transfer_control: PASS");
    return 0;
}

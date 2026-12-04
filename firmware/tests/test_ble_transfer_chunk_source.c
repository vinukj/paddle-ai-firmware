/*
 * Host cc smoke tests for DRAFT/TBD BLE transfer chunk serving wired to
 * RAM/session_file-backed source buffers (docs/paddle.md §6).
 *
 * Covers (DRAFT/TBD, NOT protocol-final):
 * - Non-blocking attach/detach APIs for RAM and session_file-backed sources
 * - Bounds/resume cursor validation against attached source and expected bytes
 * - Chunk serving from attached source with draft CRC-16 placeholder
 * - Out-of-range/invalid cursor rejection
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/storage/session_file.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/tests/test_ble_transfer_chunk_source.c \
 *     -o /tmp/test_ble_transfer_chunk_source && /tmp/test_ble_transfer_chunk_source
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"
#include "firmware/storage/session_file.h"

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

static void test_attach_ram_source_and_serve_chunks(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t source[100];
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (uint8_t)(i ^ 0x5Au);

    fill_session_id(sid, 0x10);
    assert(paddle_ble_init() == 0);
    assert(paddle_ble_transfer_attach_ram_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_status_t st;
    paddle_ble_get_transfer_status(&st);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_RAM);
    assert(st.source_len == sizeof(source));

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    make_select_req(&req, sid, (uint32_t)sizeof(source), 40);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

    // Chunk 0 from attached source (no explicit source pointer).
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    req.chunk_size = 40;

    paddle_ble_data_chunk_t chunk;
    assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_OK);
    assert(chunk.header.chunk_index == 0);
    assert(chunk.header.offset == 0);
    assert(chunk.header.payload_len == 40);
    assert(memcmp(chunk.payload, source, 40) == 0);
    assert((chunk.header.flags & 0x01u) == 0); // not last
    assert(paddle_ble_data_chunk_validate(&chunk) == 0); // draft CRC placeholder verified

    // Chunk 2 (last, partial).
    req.chunk_index = 2;
    memset(&chunk, 0, sizeof(chunk));
    assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_OK);
    assert(chunk.header.offset == 80);
    assert(chunk.header.payload_len == 20);
    assert(memcmp(chunk.payload, source + 80, 20) == 0);
    assert((chunk.header.flags & 0x01u) != 0); // last chunk DRAFT/TBD flag
    assert(paddle_ble_data_chunk_validate(&chunk) == 0);
}

static void test_attach_session_file_source_and_serve(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 0x22);

    // Build a small session file in RAM buffer (DRAFT/TBD framing).
    uint8_t file_buf[512];
    memset(file_buf, 0xFF, sizeof(file_buf)); // erased-tail sentinel style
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
    assert(paddle_ble_transfer_attach_session_file_source(sid, &sf) == PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_status_t st;
    paddle_ble_get_transfer_status(&st);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_SESSION_FILE);
    assert(st.source_len == info.committed_pos);

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    make_select_req(&req, sid, info.committed_pos, 64);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);

    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    req.chunk_size = 64;

    paddle_ble_data_chunk_t chunk;
    assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_OK);
    assert(chunk.header.payload_len > 0);
    assert(chunk.header.offset == 0);
    assert(paddle_ble_data_chunk_validate(&chunk) == 0);
    // First bytes should match the session file buffer (DRAFT/TBD framing bytes).
    assert(memcmp(chunk.payload, file_buf, chunk.header.payload_len) == 0);
}

static void test_validate_resume_cursor_and_bounds(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t source[64];
    memset(source, 0xCC, sizeof(source));
    fill_session_id(sid, 0x33);

    assert(paddle_ble_init() == 0);
    assert(paddle_ble_transfer_attach_ram_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    make_select_req(&req, sid, (uint32_t)sizeof(source), 16);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);

    // Valid cursor/chunk
    assert(paddle_ble_transfer_validate_resume_cursor(sid, 0, 0, 16) == PADDLE_BLE_GATT_STATUS_OK);
    assert(paddle_ble_transfer_validate_resume_cursor(sid, 16, 1, 16) == PADDLE_BLE_GATT_STATUS_OK);
    assert(paddle_ble_transfer_validate_resume_cursor(sid, 64, 4, 16) == PADDLE_BLE_GATT_STATUS_OK); // end cursor

    // Out-of-range cursor
    assert(paddle_ble_transfer_validate_resume_cursor(sid, 65, 0, 16) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    // Out-of-range chunk index
    assert(paddle_ble_transfer_validate_resume_cursor(sid, 0, 5, 16) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    // Mismatched session rejected
    uint8_t sid2[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid2, 0x44);
    assert(paddle_ble_transfer_validate_resume_cursor(sid2, 0, 0, 16) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    // build_chunk rejects out-of-range resume cursor
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    req.chunk_size = 16;
    req.resume_cursor = 65; // past limit
    paddle_ble_data_chunk_t chunk;
    assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
}

static void test_detach_source_and_invalid_attach(void) {
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t source[16];
    memset(source, 1, sizeof(source));
    fill_session_id(sid, 0x55);

    assert(paddle_ble_init() == 0);
    assert(paddle_ble_transfer_attach_ram_source(NULL, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    assert(paddle_ble_transfer_attach_ram_source(sid, NULL, 1) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    uint8_t zero_sid[PADDLE_BLE_SESSION_ID_LEN] = {0};
    assert(paddle_ble_transfer_attach_ram_source(zero_sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    assert(paddle_ble_transfer_attach_ram_source(sid, source, sizeof(source)) == PADDLE_BLE_GATT_STATUS_OK);
    paddle_ble_transfer_detach_source();
    paddle_ble_transfer_status_t st;
    paddle_ble_get_transfer_status(&st);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_NONE);
    assert(st.source_len == 0);

    // No attached source => build_chunk fails when explicit source not provided.
    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    make_select_req(&req, sid, 16, 16);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    memset(&req, 0, sizeof(req));
    req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req.cmd = PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK;
    memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
    req.chunk_index = 0;
    req.chunk_size = 16;
    paddle_ble_data_chunk_t chunk;
    assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    // session_file attach invalid args
    assert(paddle_ble_transfer_attach_session_file_source(sid, NULL) == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
}

int main(void) {
    test_attach_ram_source_and_serve_chunks();
    test_attach_session_file_source_and_serve();
    test_validate_resume_cursor_and_bounds();
    test_detach_source_and_invalid_attach();
    printf("test_ble_transfer_chunk_source: PASS\r\n");
    return 0;
}

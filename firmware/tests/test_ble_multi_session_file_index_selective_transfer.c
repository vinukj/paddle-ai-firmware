/*
 * DRAFT / TBD — Host cc integration test: multiple RAM-backed session_files
 * upserted into BLE session index and served selectively via BLE transfer stubs.
 *
 * Scope (DRAFT/TBD, NOT protocol-final, NOT hardware-validated):
 * - Uses existing draft APIs only (session_file, BLE session index upsert from
 *   session_file metadata, BLE transfer attach/select/chunk/ack stubs).
 * - RAM-backed session_file buffers simulate committed session storage.
 * - "Selective" serving means each session is attached/selected/transferred
 *   independently and reassembled bytes must match that session's committed
 *   buffer exactly.
 * - UUID/layout/CRC/digest/checkpoint/MTU/auth semantics are DRAFT/TBD stubs.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/ble/ble_session_index.c \
 *     firmware/storage/session_file.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/tests/test_ble_multi_session_file_index_selective_transfer.c \
 *     -o /tmp/test_ble_multi_session_file_index_selective_transfer && \
 *     /tmp/test_ble_multi_session_file_index_selective_transfer
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"
#include "firmware/storage/session_file.h"

#define TEST_MAX_SESSIONS 3u
#define TEST_BUF_CAP 2048u

typedef struct {
    uint8_t buf[TEST_BUF_CAP];
    paddle_session_file_t sf;
    paddle_session_file_info_t info;
    uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN];
    uint32_t expected_event_count;
} test_session_t;

static void make_header(paddle_session_header_v0_t *hdr, uint8_t uuid_seed, uint64_t start_ms) {
    memset(hdr, 0, sizeof(*hdr));
    memcpy(hdr->header_magic, "PDSH", 4);
    hdr->header_version = 0; /* DRAFT/TBD */
    hdr->schema_version = 0;
    hdr->protocol_version = 0;
    hdr->record_size_bytes = PADDLE_CE_V0_SIZE;
    hdr->session_start_unix_ms = start_ms;
    for (size_t i = 0; i < sizeof(hdr->device_session_uuid); ++i) {
        hdr->device_session_uuid[i] = (uint8_t)(uuid_seed + (uint8_t)i);
    }
}

static void make_event(paddle_candidate_event_v0_t *ev, uint32_t seq, uint8_t tag) {
    memset(ev, 0, sizeof(*ev));
    ev->schema_version = 0; /* DRAFT/TBD */
    ev->event_flags = 0;
    ev->event_sequence = seq;
    ev->event_start_ms = 1000u + seq + (uint32_t)tag; /* DRAFT/TBD */
    ev->total_event_duration_ms = (uint16_t)(100u + tag);
    ev->peak_accel_xyz[2] = (int16_t)(500 + (int16_t)tag); /* DRAFT/TBD: content differentiation */
}

static void make_trailer(paddle_session_trailer_v0_t *tr,
                         const paddle_session_header_v0_t *hdr,
                         uint8_t session_status,
                         uint32_t crc32_placeholder) {
    memset(tr, 0, sizeof(*tr));
    memcpy(tr->trailer_magic, "PDST", 4);
    tr->trailer_version = 0; /* DRAFT/TBD */
    tr->schema_version = hdr->schema_version;
    tr->session_status = session_status;
    memcpy(tr->device_session_uuid, hdr->device_session_uuid, sizeof(tr->device_session_uuid));
    tr->session_crc32_placeholder = crc32_placeholder;
}

static void build_committed_session(test_session_t *ts,
                                    uint8_t uuid_seed,
                                    uint64_t start_ms,
                                    uint32_t event_count,
                                    uint8_t status,
                                    uint32_t crc_placeholder) {
    paddle_session_header_v0_t hdr;
    paddle_session_trailer_v0_t tr;

    memset(ts->buf, 0xA5, sizeof(ts->buf)); /* DRAFT/TBD: nonzero fill for confidence */
    assert(paddle_session_file_init(&ts->sf, ts->buf, (uint32_t)sizeof(ts->buf)) ==
           PADDLE_JOURNAL_OK);

    make_header(&hdr, uuid_seed, start_ms);
    memcpy(ts->session_id, hdr.device_session_uuid, PADDLE_BLE_SESSION_ID_LEN);
    assert(paddle_session_file_write_header(&ts->sf, &hdr) == PADDLE_JOURNAL_OK);

    for (uint32_t i = 0; i < event_count; ++i) {
        paddle_candidate_event_v0_t ev;
        make_event(&ev, i + 1u, (uint8_t)(uuid_seed + (uint8_t)i));
        assert(paddle_session_file_append_event(&ts->sf, &ev) == PADDLE_JOURNAL_OK);
    }

    make_trailer(&tr, &hdr, status, crc_placeholder);
    tr.final_event_count = ts->sf.event_count;
    tr.first_event_seq = ts->sf.first_event_seq;
    tr.last_event_seq = ts->sf.last_event_seq;
    tr.session_bytes = ts->sf.write_pos + PADDLE_SESSION_FRAME_OVERHEAD + PADDLE_ST_V0_SIZE;
    assert(paddle_session_file_write_trailer(&ts->sf, &tr) == PADDLE_JOURNAL_OK);

    assert(paddle_session_file_get_info(&ts->sf, &ts->info) == PADDLE_JOURNAL_OK);
    assert(ts->info.header_written);
    assert(ts->info.trailer_written);
    assert(ts->info.event_count == event_count);
    assert(ts->info.committed_pos > 0);
    assert(ts->info.committed_pos <= TEST_BUF_CAP);
    ts->expected_event_count = event_count;
}

static void make_req(paddle_ble_transfer_control_request_t *req,
                     paddle_ble_transfer_cmd_type_t cmd,
                     const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN]) {
    memset(req, 0, sizeof(*req));
    req->version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req->cmd = cmd;
    memcpy(req->session_id, session_id, PADDLE_BLE_SESSION_ID_LEN);
}

static const paddle_ble_session_index_entry_t *find_index_entry(
    const paddle_ble_session_index_t *idx,
    const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN]) {
    for (uint16_t i = 0; i < idx->entry_count; ++i) {
        if (memcmp(idx->entries[i].session_id, session_id, PADDLE_BLE_SESSION_ID_LEN) == 0) {
            return &idx->entries[i];
        }
    }
    return NULL;
}

static void assert_index_contains_session(const paddle_ble_session_index_t *idx,
                                          const test_session_t *ts,
                                          bool synced) {
    const paddle_ble_session_index_entry_t *e = find_index_entry(idx, ts->session_id);
    assert(e != NULL);
    assert(e->event_count == ts->expected_event_count);
    assert(e->byte_length == ts->info.committed_pos);
    assert(e->synced == synced);
    /* DRAFT/TBD: completed trailer status 1 maps to COMPLETE in current draft mapping. */
    assert(e->state == PADDLE_BLE_SESSION_STATE_COMPLETE);
}

static void serve_and_verify_session(const test_session_t *ts) {
    uint8_t reassembled[TEST_BUF_CAP];
    uint32_t transferred = 0;
    uint32_t chunk_index = 0;
    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    paddle_ble_transfer_status_t st;

    memset(reassembled, 0, sizeof(reassembled));

    assert(paddle_ble_transfer_attach_session_file_source(ts->session_id, &ts->sf) ==
           PADDLE_BLE_GATT_STATUS_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_SESSION_FILE);
    assert(st.source_len == ts->info.committed_pos);

    make_req(&req, PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION, ts->session_id);
    req.expected_bytes = ts->info.committed_pos;
    req.chunk_size = 48u; /* DRAFT/TBD: may be clamped by MTU-aware sizing */
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    assert(rsp.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);

    paddle_ble_get_transfer_status(&st);
    assert(st.effective_chunk_size > 0);

    while (transferred < ts->info.committed_pos) {
        paddle_ble_data_chunk_t chunk;
        uint16_t chunk_size = st.effective_chunk_size;

        make_req(&req, PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK, ts->session_id);
        req.chunk_index = chunk_index;
        req.chunk_size = chunk_size;
        req.resume_cursor = transferred;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

        assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) ==
               PADDLE_BLE_GATT_STATUS_OK);
        assert(chunk.header.chunk_index == chunk_index);
        assert(chunk.header.offset == transferred);
        assert(chunk.header.payload_len > 0);
        assert(chunk.header.payload_len <= chunk_size);
        assert(transferred + chunk.header.payload_len <= ts->info.committed_pos);
        assert(paddle_ble_data_chunk_validate(&chunk) == 0); /* DRAFT/TBD CRC */

        memcpy(reassembled + transferred, chunk.payload, chunk.header.payload_len);

        {
            bool is_last = (chunk.header.flags & 0x01u) != 0;
            uint32_t next = transferred + chunk.header.payload_len;
            if (next >= ts->info.committed_pos) {
                assert(is_last);
                assert(next == ts->info.committed_pos);
            } else {
                assert(!is_last);
            }
            transferred = next;
        }

        make_req(&req, PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK, ts->session_id);
        req.chunk_index = chunk_index;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

        chunk_index++;
        paddle_ble_get_transfer_status(&st); /* DRAFT/TBD: keep effective size visible */
    }

    assert(transferred == ts->info.committed_pos);
    assert(memcmp(reassembled, ts->buf, ts->info.committed_pos) == 0);

    make_req(&req, PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK, ts->session_id);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.sync_state == PADDLE_BLE_SYNC_COMPLETE);

    paddle_ble_transfer_detach_source();
}

static void test_multi_session_upsert_and_selective_transfer(void) {
    test_session_t sessions[TEST_MAX_SESSIONS];
    paddle_ble_session_index_t idx;

    /* Build multiple committed RAM-backed session_files (DRAFT/TBD). */
    build_committed_session(&sessions[0], 0x10u, 1000u, 1u, 1u, 0x11223344u);
    build_committed_session(&sessions[1], 0x30u, 2000u, 3u, 1u, 0x55667788u);
    build_committed_session(&sessions[2], 0x50u, 3000u, 2u, 1u, 0x99AABBCCu);

    /* Ensure session IDs are distinct for selective transfer assertions. */
    assert(memcmp(sessions[0].session_id, sessions[1].session_id, PADDLE_BLE_SESSION_ID_LEN) != 0);
    assert(memcmp(sessions[0].session_id, sessions[2].session_id, PADDLE_BLE_SESSION_ID_LEN) != 0);
    assert(memcmp(sessions[1].session_id, sessions[2].session_id, PADDLE_BLE_SESSION_ID_LEN) != 0);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247); /* DRAFT/TBD: deterministic sizing */
    paddle_ble_gatt_set_connected(true);

    /* Upsert all sessions into BLE session index (DRAFT/TBD). */
    assert(paddle_ble_session_index_upsert_from_session_file(&sessions[0].sf, false) == 0);
    assert(paddle_ble_session_index_upsert_from_session_file(&sessions[1].sf, true) == 0);
    assert(paddle_ble_session_index_upsert_from_session_file(&sessions[2].sf, false) == 0);

    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == TEST_MAX_SESSIONS);
    assert(idx.total_sessions == TEST_MAX_SESSIONS);
    assert_index_contains_session(&idx, &sessions[0], false);
    assert_index_contains_session(&idx, &sessions[1], true);
    assert_index_contains_session(&idx, &sessions[2], false);

    /* Selective transfer: serve sessions in non-sequential order to prove
     * attach/select targets the requested session, not just latest upsert. */
    serve_and_verify_session(&sessions[1]);
    serve_and_verify_session(&sessions[0]);
    serve_and_verify_session(&sessions[2]);

    /* Index remains intact after selective transfers (DRAFT/TBD stub behavior). */
    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == TEST_MAX_SESSIONS);
    assert_index_contains_session(&idx, &sessions[0], false);
    assert_index_contains_session(&idx, &sessions[1], true);
    assert_index_contains_session(&idx, &sessions[2], false);
}

int main(void) {
    test_multi_session_upsert_and_selective_transfer();
    puts("test_ble_multi_session_file_index_selective_transfer: PASS");
    return 0;
}

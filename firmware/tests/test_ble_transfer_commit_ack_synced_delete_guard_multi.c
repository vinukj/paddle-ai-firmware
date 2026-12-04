/*
 * DRAFT / TBD — Host cc integration test: BLE transfer commit ACK,
 * session index synced-state update, and delete guard behavior across
 * multiple operations.
 *
 * Scope (DRAFT/TBD, NOT protocol-final, NOT hardware-validated):
 * - Uses existing draft APIs only (session_file, BLE session index upsert,
 *   BLE transfer control/chunk/commit/delete stubs).
 * - RAM-backed session_file buffers simulate committed session storage.
 * - Verifies PHONE_COMMIT_ACK transitions, session index synced-state updates
 *   after commit, and delete guard rejection before commit / allowance after
 *   commit across multiple sessions and operations.
 * - UUIDs/layouts/CRCs/digests/MTU/auth semantics are DRAFT/TBD stubs and
 *   MUST be frozen in protocol/ before real sync implementation.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/ble/ble_session_index.c \
 *     firmware/storage/session_file.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/tests/test_ble_transfer_commit_ack_synced_delete_guard_multi.c \
 *     -o /tmp/test_ble_transfer_commit_ack_synced_delete_guard_multi && \
 *     /tmp/test_ble_transfer_commit_ack_synced_delete_guard_multi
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
    ev->event_sequence = seq;
    ev->event_start_ms = 1000u + seq + (uint32_t)tag; /* DRAFT/TBD */
    ev->total_event_duration_ms = (uint16_t)(100u + tag);
    ev->peak_accel_xyz[2] = (int16_t)(300 + (int16_t)tag); /* DRAFT/TBD */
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

    memset(ts->buf, 0xA5, sizeof(ts->buf)); /* DRAFT/TBD */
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

static void assert_index_synced(const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN], bool synced) {
    paddle_ble_session_index_t idx;
    const paddle_ble_session_index_entry_t *e;

    paddle_ble_get_session_index(&idx);
    e = find_index_entry(&idx, session_id);
    assert(e != NULL);
    assert(e->synced == synced);
}

static void assert_delete_rejected_uncommitted(const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN]) {
    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    paddle_ble_transfer_status_t st;

    /* DRAFT/TBD: delete guard - MUST reject delete before phone commit ACK. */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, session_id);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);

    paddle_ble_get_transfer_status(&st);
    assert(!st.phone_commit_acked);
    assert(!st.deleted);
}

static void transfer_session_to_commit_ack(const test_session_t *ts) {
    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    paddle_ble_transfer_status_t st;
    uint32_t transferred = 0;
    uint32_t chunk_index = 0;

    assert(paddle_ble_transfer_attach_session_file_source(ts->session_id, &ts->sf) ==
           PADDLE_BLE_GATT_STATUS_OK);

    make_req(&req, PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION, ts->session_id);
    req.expected_bytes = ts->info.committed_pos;
    req.chunk_size = 64; /* DRAFT/TBD: may be clamped by MTU-aware sizing */
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    assert(rsp.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);

    /* Operation: delete guard must reject while transfer is in progress/uncommitted. */
    assert_delete_rejected_uncommitted(ts->session_id);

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
        assert(paddle_ble_data_chunk_validate(&chunk) == 0); /* DRAFT/TBD */
        assert(chunk.header.payload_len > 0);
        assert(transferred + chunk.header.payload_len <= ts->info.committed_pos);

        transferred += chunk.header.payload_len;

        make_req(&req, PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK, ts->session_id);
        req.chunk_index = chunk_index;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

        chunk_index++;
        paddle_ble_get_transfer_status(&st);
    }

    assert(transferred == ts->info.committed_pos);
    paddle_ble_get_transfer_status(&st);
    assert(st.sync_state == PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK);

    /* Operation: delete guard must still reject before commit ACK. */
    assert_delete_rejected_uncommitted(ts->session_id);

    /* BLE transfer commit ACK (DRAFT/TBD: phone verified+committed). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK, ts->session_id);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.sync_state == PADDLE_BLE_SYNC_COMPLETE);
}

static void assert_delete_allowed_after_commit(const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN]) {
    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    paddle_ble_transfer_status_t st;

    /* DRAFT/TBD: delete allowed only after phone commit ACK. */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, session_id);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.delete_requested);
    assert(st.deleted);
}

static void test_commit_ack_synced_state_delete_guard_multi_ops(void) {
    test_session_t sessions[TEST_MAX_SESSIONS];
    paddle_ble_session_index_t idx;

    /* Build multiple committed RAM-backed session_files (DRAFT/TBD). */
    build_committed_session(&sessions[0], 0x10u, 1000u, 1u, 1u, 0x11111111u);
    build_committed_session(&sessions[1], 0x30u, 2000u, 2u, 1u, 0x22222222u);
    build_committed_session(&sessions[2], 0x50u, 3000u, 3u, 1u, 0x33333333u);

    /* Distinct session IDs for multi-operation/selective assertions. */
    assert(memcmp(sessions[0].session_id, sessions[1].session_id, PADDLE_BLE_SESSION_ID_LEN) != 0);
    assert(memcmp(sessions[0].session_id, sessions[2].session_id, PADDLE_BLE_SESSION_ID_LEN) != 0);
    assert(memcmp(sessions[1].session_id, sessions[2].session_id, PADDLE_BLE_SESSION_ID_LEN) != 0);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247); /* DRAFT/TBD */
    paddle_ble_gatt_set_connected(true);

    /* Operation set 1: upsert all sessions as unsynced. */
    for (size_t i = 0; i < TEST_MAX_SESSIONS; ++i) {
        assert(paddle_ble_session_index_upsert_from_session_file(&sessions[i].sf, false) == 0);
    }
    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == TEST_MAX_SESSIONS);
    for (size_t i = 0; i < TEST_MAX_SESSIONS; ++i) {
        assert_index_synced(sessions[i].session_id, false);
    }

    /* Operation set 2: session 0 transfer + commit ACK + synced-state update + delete guard. */
    transfer_session_to_commit_ack(&sessions[0]);
    /* Session index synced-state update after commit ACK (DRAFT/TBD). */
    assert(paddle_ble_session_index_upsert_from_session_file(&sessions[0].sf, true) == 0);
    assert_index_synced(sessions[0].session_id, true);
    assert_index_synced(sessions[1].session_id, false);
    assert_index_synced(sessions[2].session_id, false);
    /* Delete guard: allowed after commit ACK. */
    assert_delete_allowed_after_commit(sessions[0].session_id);
    paddle_ble_transfer_detach_source();

    /* Operation set 3: session 1 - verify delete guard before commit, then commit and sync. */
    transfer_session_to_commit_ack(&sessions[1]);
    /* Synced state not updated until explicit index upsert (DRAFT/TBD behavior). */
    assert_index_synced(sessions[1].session_id, false);
    assert(paddle_ble_session_index_upsert_from_session_file(&sessions[1].sf, true) == 0);
    assert_index_synced(sessions[0].session_id, true);
    assert_index_synced(sessions[1].session_id, true);
    assert_index_synced(sessions[2].session_id, false);
    assert_delete_allowed_after_commit(sessions[1].session_id);
    paddle_ble_transfer_detach_source();

    /* Operation set 4: session 2 - repeat across multiple operations; ensure earlier states stable. */
    transfer_session_to_commit_ack(&sessions[2]);
    assert(paddle_ble_session_index_upsert_from_session_file(&sessions[2].sf, true) == 0);
    assert_index_synced(sessions[0].session_id, true);
    assert_index_synced(sessions[1].session_id, true);
    assert_index_synced(sessions[2].session_id, true);

    /* Delete guard still enforces commit-before-delete semantics on final session. */
    assert_delete_allowed_after_commit(sessions[2].session_id);
    paddle_ble_transfer_detach_source();

    /* Final index sanity: all sessions present and synced after multi-op flow. */
    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == TEST_MAX_SESSIONS);
    for (size_t i = 0; i < TEST_MAX_SESSIONS; ++i) {
        const paddle_ble_session_index_entry_t *e = find_index_entry(&idx, sessions[i].session_id);
        assert(e != NULL);
        assert(e->synced == true);
        assert(e->byte_length == sessions[i].info.committed_pos);
    }
}

int main(void) {
    test_commit_ack_synced_state_delete_guard_multi_ops();
    printf("test_ble_transfer_commit_ack_synced_delete_guard_multi: PASS\r\n");
    return 0;
}

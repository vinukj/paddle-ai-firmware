/*
 * Host cc test for draft GATT read handlers (DRAFT/TBD, NOT protocol-final).
 *
 * Covers read handlers for:
 * - Device Info (PADDLE_BLE_UUID_CHAR_DEVICE_INFO)
 * - Session Index (PADDLE_BLE_UUID_CHAR_SESSION_INDEX)
 * - Status/Error  (PADDLE_BLE_UUID_CHAR_STATUS_ERROR)
 *
 * Verifies observable read-handler output reflects state changes across:
 *   init -> advertise -> connect -> transfer
 *
 * DRAFT/TBD: UUIDs, layouts, checksums, and field mappings are placeholders and
 * MUST be frozen in protocol/ before real sync implementation. Assertions here
 * pin current draft stub behavior only.
 *
 * Work scope: firmware/tests/ only; uses existing draft BLE APIs.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/tests/test_ble_gatt_read_handlers_state.c \
 *     -o /tmp/test_ble_gatt_read_handlers_state && \
 *     /tmp/test_ble_gatt_read_handlers_state
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"

/* ------------------------------------------------------------------------- */
/* DRAFT/TBD serialized layout helpers (mirror ble_service.c stub layouts).   */
/* These are test-local copies for observability; protocol/ must freeze them. */
/* ------------------------------------------------------------------------- */

static uint16_t read_u16_le(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

/* DRAFT/TBD device info layout (50 bytes):
 * [ver:u8][battery:u8][proto:u16le][schema:u16le][caps:u32le]
 * [device_id[8]][fw_ver[16]][hw_rev[16]]
 */
typedef struct {
    uint8_t ver;
    uint8_t battery_percent;
    uint16_t protocol_version;
    uint16_t schema_version;
    uint32_t capability_flags;
    uint8_t device_id[PADDLE_BLE_DEVICE_ID_LEN];
    char firmware_version[PADDLE_BLE_FW_VERSION_LEN];
    char hardware_revision[PADDLE_BLE_HW_REV_LEN];
} draft_device_info_view_t;

static void parse_device_info_draft(draft_device_info_view_t *v, const uint8_t *buf, size_t len) {
    assert(v != NULL);
    assert(buf != NULL);
    assert(len >= 50u); /* DRAFT/TBD fixed stub size */
    memset(v, 0, sizeof(*v));
    v->ver = buf[0];
    v->battery_percent = buf[1];
    v->protocol_version = read_u16_le(buf + 2);
    v->schema_version = read_u16_le(buf + 4);
    v->capability_flags = read_u32_le(buf + 6);
    memcpy(v->device_id, buf + 10, PADDLE_BLE_DEVICE_ID_LEN);
    memcpy(v->firmware_version, buf + 18, PADDLE_BLE_FW_VERSION_LEN);
    memcpy(v->hardware_revision, buf + 34, PADDLE_BLE_HW_REV_LEN);
}

/* DRAFT/TBD status/error layout (18 bytes):
 * [ver:u8][sync_state:u8][last_error:u16le][resume:u32le]
 * [expected:u32le][transferred:u32le]
 */
typedef struct {
    uint8_t ver;
    uint8_t sync_state;
    uint16_t last_error;
    uint32_t resume_cursor;
    uint32_t expected_bytes;
    uint32_t transferred_bytes;
} draft_status_view_t;

static void parse_status_draft(draft_status_view_t *v, const uint8_t *buf, size_t len) {
    assert(v != NULL);
    assert(buf != NULL);
    assert(len >= 18u); /* DRAFT/TBD fixed stub size */
    memset(v, 0, sizeof(*v));
    v->ver = buf[0];
    v->sync_state = buf[1];
    v->last_error = read_u16_le(buf + 2);
    v->resume_cursor = read_u32_le(buf + 4);
    v->expected_bytes = read_u32_le(buf + 8);
    v->transferred_bytes = read_u32_le(buf + 12);
}

static paddle_ble_gatt_status_t read_char(const char *uuid, uint8_t *out, size_t out_cap, size_t *out_len) {
    assert(out != NULL);
    assert(out_len != NULL);
    memset(out, 0, out_cap);
    *out_len = 0;
    return paddle_ble_gatt_handle_read(uuid, 0u, out, out_cap, out_len);
}

static void assert_read_ok(const char *uuid, uint8_t *out, size_t out_cap, size_t *out_len) {
    paddle_ble_gatt_status_t st = read_char(uuid, out, out_cap, out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_OK);
    assert(*out_len > 0u);
}

static void fill_session_id(uint8_t id[PADDLE_BLE_SESSION_ID_LEN], uint8_t seed) {
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) {
        id[i] = (uint8_t)(seed + (uint8_t)i);
    }
}

static void make_select_req(paddle_ble_transfer_control_request_t *req,
                            const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
                            uint32_t expected_bytes,
                            uint16_t chunk_size) {
    memset(req, 0, sizeof(*req));
    req->version = PADDLE_BLE_TRANSFER_CMD_SER_VER; /* DRAFT/TBD */
    req->cmd = PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION;
    memcpy(req->session_id, session_id, PADDLE_BLE_SESSION_ID_LEN);
    req->expected_bytes = expected_bytes;
    req->chunk_size = chunk_size;
}

/* ------------------------------------------------------------------------- */
/* Tests                                                                     */
/* ------------------------------------------------------------------------- */

static void test_init_defaults_reflected_in_reads(void) {
    uint8_t out[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t out_len = 0;

    assert(paddle_ble_init() == 0);

    /* Device info: draft defaults populated by init. */
    assert_read_ok(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, out, sizeof(out), &out_len);
    {
        draft_device_info_view_t di;
        parse_device_info_draft(&di, out, out_len);
        assert(di.ver == 0u); /* DRAFT/TBD serialization version */
        assert(di.battery_percent == 0xFFu); /* DRAFT/TBD: unknown */
        assert(di.protocol_version == 0u);
        assert(di.schema_version == 0u);
        assert(di.capability_flags == 0u);
        assert(strcmp(di.firmware_version, "0.0.0-draft") == 0);
        assert(strcmp(di.hardware_revision, "xiao-nrf52840") == 0);
        assert(di.device_id[0] == 1u && di.device_id[7] == 8u); /* DRAFT/TBD placeholder */
    }

    /* Session index: empty draft page after init. */
    assert_read_ok(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, out, sizeof(out), &out_len);
    {
        paddle_ble_session_index_page_t page;
        assert(paddle_ble_session_index_page_deserialize(&page, out, out_len) == 0);
        assert(page.total_sessions == 0u);
        assert(page.entry_count == 0u);
        assert(page.offset == 0u);
        assert(page.has_more == false);
    }

    /* Status/error: idle/no error after init. */
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.ver == 0u); /* DRAFT/TBD */
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_IDLE);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
        assert(st.resume_cursor == 0u);
        assert(st.expected_bytes == 0u);
        assert(st.transferred_bytes == 0u);
    }
}

static void test_advertise_connect_state_changes(void) {
    uint8_t out[128];
    size_t out_len = 0;

    assert(paddle_ble_init() == 0);

    /* Advertise: start/stop should not break read handlers; status/error
     * characteristic remains a transfer/error snapshot in current draft. */
    assert(paddle_ble_start_advertising() == 0);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, out, sizeof(out), &out_len);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, out, sizeof(out), &out_len);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_IDLE);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
    }

    assert(paddle_ble_stop_advertising() == 0);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);

    /* Connect: DRAFT/TBD test hook. Read handlers remain non-blocking and valid. */
    paddle_ble_gatt_set_connected(true);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, out, sizeof(out), &out_len);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, out, sizeof(out), &out_len);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        paddle_ble_status_t bs;
        paddle_ble_get_status(&bs);
        assert(bs.connected == true);
        assert(bs.advertising == false);
    }

    paddle_ble_gatt_set_connected(false);
    {
        paddle_ble_status_t bs;
        paddle_ble_get_status(&bs);
        assert(bs.connected == false);
    }
}

static void test_session_index_read_reflects_snapshot_state(void) {
    uint8_t out[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t out_len = 0;

    assert(paddle_ble_init() == 0);

    /* Upsert a draft session index entry into the BLE snapshot. */
    paddle_ble_session_index_entry_t e;
    memset(&e, 0, sizeof(e));
    fill_session_id(e.session_id, 0x10);
    e.start_ms = 100;
    e.end_ms = 200;
    e.event_count = 5;
    e.byte_length = 512;
    e.first_sequence = 1;
    e.last_sequence = 5;
    e.state = PADDLE_BLE_SESSION_STATE_COMPLETE;
    e.synced = false;
    assert(paddle_ble_session_index_upsert_entry(&e) == 0);

    /* DRAFT/TBD: GATT session index read serializes a page from
     * paddle_ble_get_session_index_page(). Paging is implemented as a draft
     * over the in-RAM g_ble.session_index snapshot (bounds-checked, no
     * journal-backed paging yet). */
    assert_read_ok(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, out, sizeof(out), &out_len);
    {
        paddle_ble_session_index_page_t page;
        assert(paddle_ble_session_index_page_deserialize(&page, out, out_len) == 0);
        assert(page.total_sessions == 1u);
        assert(page.offset == 0u);
        assert(page.entry_count == 1u);
        assert(page.has_more == false);
        assert(memcmp(page.entries[0].session_id, e.session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);
        assert(page.entries[0].event_count == 5u);
        assert(page.entries[0].state == PADDLE_BLE_SESSION_STATE_COMPLETE);
    }

    /* Snapshot accessor should reflect the upserted entry. */
    {
        paddle_ble_session_index_t idx;
        paddle_ble_get_session_index(&idx);
        assert(idx.total_sessions == 1u);
        assert(idx.entry_count == 1u);
        assert(idx.entries[0].event_count == 5u);
        assert(idx.entries[0].state == PADDLE_BLE_SESSION_STATE_COMPLETE);
    }

    /* Upsert another entry; total_sessions and paged entries should update. */
    fill_session_id(e.session_id, 0x20);
    e.event_count = 7;
    e.last_sequence = 12;
    assert(paddle_ble_session_index_upsert_entry(&e) == 0);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, out, sizeof(out), &out_len);
    {
        paddle_ble_session_index_page_t page;
        assert(paddle_ble_session_index_page_deserialize(&page, out, out_len) == 0);
        assert(page.total_sessions == 2u);
        assert(page.entry_count == 2u);
        assert(page.has_more == false);
    }
}

static void test_status_error_read_reflects_transfer_state(void) {
    uint8_t out[64];
    size_t out_len = 0;
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 0x33);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_connected(true); /* DRAFT/TBD: connect phase */

    /* Initial status read: idle. */
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_IDLE);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
    }

    /* SELECT_SESSION moves transfer to TRANSFERRING; status read reflects it. */
    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        make_select_req(&req, sid, 128u, 64u);
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_TRANSFERRING);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
        assert(st.expected_bytes == 128u);
        assert(st.transferred_bytes == 0u);
        assert(st.resume_cursor == 0u);
    }

    /* CHUNK_ACK advances transferred bytes; read reflects progress. */
    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        req.chunk_index = 0;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_TRANSFERRING);
        assert(st.transferred_bytes == 64u);
        assert(st.resume_cursor == 64u);
    }

    /* Final chunk ACK moves to AWAITING_COMMIT_ACK. */
    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        req.chunk_index = 1;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK);
        assert(st.transferred_bytes == 128u);
    }

    /* PHONE_COMMIT_ACK moves to COMPLETE. */
    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_COMPLETE);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
    }

    /* DELETE after commit ACK keeps COMPLETE in draft stub; read still valid. */
    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_COMPLETE);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
    }
}

static void test_status_error_read_reflects_last_error(void) {
    uint8_t out[64];
    size_t out_len = 0;
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 0x44);

    assert(paddle_ble_init() == 0);

    /* Cause a draft error via session index page query bounds. */
    {
        paddle_ble_session_index_query_t q;
        paddle_ble_session_index_page_t page;
        memset(&q, 0, sizeof(q));
        q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX + 1u; /* invalid: out of range */
        assert(paddle_ble_get_session_index_page(&q, &page) == -1);
    }

    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_IDLE);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_OUT_OF_RANGE); /* DRAFT/TBD */
    }

    /* DRAFT/TBD: transfer control handlers currently clear
     * transfer_status.last_error on success paths, but g_ble.last_error (reported
     * by the status/error GATT read stub) is a separate field. This test pins the
     * observable read-handler behavior as-is. */
    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        make_select_req(&req, sid, 64u, 64u);
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_TRANSFERRING);
        /* DRAFT/TBD: g_ble.last_error remains OUT_OF_RANGE here because select did
         * not clear g_ble.last_error; status read reports g_ble.last_error. */
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_OUT_OF_RANGE);
    }

    /* A draft API that clears g_ble.last_error makes the read reflect NONE. */
    assert(paddle_ble_start_advertising() == 0); /* DRAFT/TBD: clears g_ble.last_error */
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_TRANSFERRING);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
    }
}

static void test_combined_init_advertise_connect_transfer_reads(void) {
    uint8_t out[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t out_len = 0;
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 0x55);

    /* init */
    assert(paddle_ble_init() == 0);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, out, sizeof(out), &out_len);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, out, sizeof(out), &out_len);
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_IDLE);
    }

    /* advertise */
    assert(paddle_ble_start_advertising() == 0);
    {
        paddle_ble_status_t bs;
        paddle_ble_get_status(&bs);
        assert(bs.advertising == true);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);

    /* connect */
    paddle_ble_gatt_set_connected(true); /* DRAFT/TBD test hook */
    {
        paddle_ble_status_t bs;
        paddle_ble_get_status(&bs);
        assert(bs.connected == true);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, out, sizeof(out), &out_len);

    /* transfer: select -> ack -> ack -> commit ack */
    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        make_select_req(&req, sid, 32u, 16u);
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_TRANSFERRING);
        assert(st.expected_bytes == 32u);
    }

    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        req.chunk_index = 0;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
        req.chunk_index = 1;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK);
        assert(st.transferred_bytes == 32u);
    }

    {
        paddle_ble_transfer_control_request_t req;
        paddle_ble_transfer_control_response_t rsp;
        memset(&req, 0, sizeof(req));
        req.version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
        req.cmd = PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK;
        memcpy(req.session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
        assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    }
    assert_read_ok(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, out, sizeof(out), &out_len);
    {
        draft_status_view_t st;
        parse_status_draft(&st, out, out_len);
        assert(st.sync_state == (uint8_t)PADDLE_BLE_SYNC_COMPLETE);
        assert(st.last_error == (uint16_t)PADDLE_BLE_ERR_NONE);
    }
}

int main(void) {
    /* DRAFT/TBD: pre-init read should be BUSY (uninitialized guard). This relies
     * on zero-initialized global stub state before any init call. */
    {
        uint8_t out[64];
        size_t out_len = 0;
        paddle_ble_gatt_status_t st = paddle_ble_gatt_handle_read(
            PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 0u, out, sizeof(out), &out_len);
        assert(st == PADDLE_BLE_GATT_STATUS_BUSY);
    }

    test_init_defaults_reflected_in_reads();
    test_advertise_connect_state_changes();
    test_session_index_read_reflects_snapshot_state();
    test_status_error_read_reflects_transfer_state();
    test_status_error_read_reflects_last_error();
    test_combined_init_advertise_connect_transfer_reads();

    puts("test_ble_gatt_read_handlers_state: PASS");
    return 0;
}

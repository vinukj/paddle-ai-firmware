/*
 * Host smoke tests for Phase 2 BLE prep (docs/paddle.md §6).
 *
 * Covers:
 * - Draft session index serialization/deserialization placeholders (bounds-checked)
 * - GATT characteristic read/notify/write handler stubs (non-blocking)
 *
 * DRAFT/TBD: UUIDs, layouts, checksums are placeholders and MUST NOT be treated
 * as protocol-final. These tests validate bounds and stub behavior only.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/tests/test_ble_gatt_session_index.c \
 *     -o /tmp/test_ble_gatt_session_index && /tmp/test_ble_gatt_session_index
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"

static void fill_entry(paddle_ble_session_index_entry_t *e, uint32_t seed) {
    memset(e, 0, sizeof(*e));
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) e->session_id[i] = (uint8_t)(seed + i);
    for (size_t i = 0; i < PADDLE_BLE_SESSION_DIGEST_LEN; ++i) e->content_digest[i] = (uint8_t)(0xA0u + seed + i);
    e->start_ms = 1000u + seed;
    e->end_ms = 2000u + seed;
    e->event_count = 10u + seed;
    e->byte_length = 640u + seed;
    e->first_sequence = seed;
    e->last_sequence = seed + 9u;
    e->state = PADDLE_BLE_SESSION_STATE_COMPLETE;
    e->synced = (seed % 2u) == 0u;
}

static void test_session_index_entry_roundtrip(void) {
    paddle_ble_session_index_entry_t in;
    paddle_ble_session_index_entry_t out;
    uint8_t buf[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX];

    fill_entry(&in, 1);
    memset(&out, 0, sizeof(out));
    assert(paddle_ble_session_index_entry_serialize(buf, &in) == 0);
    assert(paddle_ble_session_index_entry_deserialize(&out, buf) == 0);

    assert(memcmp(out.session_id, in.session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(memcmp(out.content_digest, in.content_digest, PADDLE_BLE_SESSION_DIGEST_LEN) == 0);
    assert(out.start_ms == in.start_ms);
    assert(out.end_ms == in.end_ms);
    assert(out.event_count == in.event_count);
    assert(out.byte_length == in.byte_length);
    assert(out.first_sequence == in.first_sequence);
    assert(out.last_sequence == in.last_sequence);
    assert(out.state == in.state);
    assert(out.synced == in.synced);
}

static void test_session_index_entry_bounds(void) {
    paddle_ble_session_index_entry_t entry;
    uint8_t buf[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX];
    fill_entry(&entry, 2);

    assert(paddle_ble_session_index_entry_serialize(NULL, &entry) == -1);
    assert(paddle_ble_session_index_entry_serialize(buf, NULL) == -1);
    assert(paddle_ble_session_index_entry_deserialize(NULL, buf) == -1);
    assert(paddle_ble_session_index_entry_deserialize(&entry, NULL) == -1);

    assert(paddle_ble_session_index_entry_serialize(buf, &entry) == 0);
    buf[0] = 0xFF; // unknown version (DRAFT/TBD behavior: reject)
    assert(paddle_ble_session_index_entry_deserialize(&entry, buf) == -1);

    assert(paddle_ble_session_index_entry_serialize(buf, &entry) == 0);
    buf[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX - 1] ^= 0x01; // corrupt reserved/padding/checksum coverage as applicable
    // Checksum is over fixed prefix in this draft; corrupt checksum field directly.
    assert(paddle_ble_session_index_entry_serialize(buf, &entry) == 0);
    buf[28 + PADDLE_BLE_SESSION_ID_LEN + PADDLE_BLE_SESSION_DIGEST_LEN] ^= 0x01;
    assert(paddle_ble_session_index_entry_deserialize(&entry, buf) == -1);
}

static void test_session_index_page_roundtrip(void) {
    paddle_ble_session_index_page_t page;
    paddle_ble_session_index_page_t out;
    uint8_t buf[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t out_len = 0;

    memset(&page, 0, sizeof(page));
    page.total_sessions = 3;
    page.offset = 1;
    page.entry_count = 2;
    page.has_more = true;
    fill_entry(&page.entries[0], 10);
    fill_entry(&page.entries[1], 11);

    assert(paddle_ble_session_index_page_serialize(buf, sizeof(buf), &out_len, &page) == 0);
    assert(out_len > 0);
    assert(out_len <= sizeof(buf));

    memset(&out, 0, sizeof(out));
    assert(paddle_ble_session_index_page_deserialize(&out, buf, out_len) == 0);
    assert(out.total_sessions == page.total_sessions);
    assert(out.offset == page.offset);
    assert(out.entry_count == page.entry_count);
    assert(out.has_more == page.has_more);
    assert(out.entries[0].event_count == page.entries[0].event_count);
    assert(memcmp(out.entries[1].session_id, page.entries[1].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);
}

static void test_session_index_page_bounds(void) {
    paddle_ble_session_index_page_t page;
    paddle_ble_session_index_page_t out;
    uint8_t buf[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t out_len = 0;

    memset(&page, 0, sizeof(page));
    page.entry_count = 0;
    assert(paddle_ble_session_index_page_serialize(NULL, sizeof(buf), &out_len, &page) == -1);
    assert(paddle_ble_session_index_page_serialize(buf, 10, &out_len, &page) == -1);
    assert(paddle_ble_session_index_page_serialize(buf, sizeof(buf), &out_len, NULL) == -1);

    page.entry_count = PADDLE_BLE_MAX_SESSION_INDEX + 1;
    assert(paddle_ble_session_index_page_serialize(buf, sizeof(buf), &out_len, &page) == -1);

    memset(&page, 0, sizeof(page));
    page.entry_count = 1;
    fill_entry(&page.entries[0], 7);
    assert(paddle_ble_session_index_page_serialize(buf, sizeof(buf), &out_len, &page) == 0);

    assert(paddle_ble_session_index_page_deserialize(&out, buf, out_len - 1) == -1); // truncated
    assert(paddle_ble_session_index_page_deserialize(&out, NULL, out_len) == -1);
    assert(paddle_ble_session_index_page_deserialize(NULL, buf, out_len) == -1);

    buf[out_len - 1] ^= 0x01; // corrupt page checksum
    assert(paddle_ble_session_index_page_deserialize(&out, buf, out_len) == -1);
}

static void test_gatt_read_handler_stub(void) {
    uint8_t out[256];
    size_t out_len = 0;
    paddle_ble_gatt_status_t st;

    assert(paddle_ble_init() == 0);

    memset(out, 0xCC, sizeof(out));
    st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 0, out, sizeof(out), &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_OK);
    assert(out_len > 0);
    assert(out_len <= sizeof(out));

    // Bounded offset read
    {
        uint8_t out2[8];
        size_t out2_len = 0;
        st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 2, out2, sizeof(out2), &out2_len);
        assert(st == PADDLE_BLE_GATT_STATUS_OK);
        assert(out2_len > 0);
        assert(out2_len <= sizeof(out2));
        assert(memcmp(out2, out + 2, out2_len) == 0);
    }

    st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 0xFFFFu, out, sizeof(out), &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, 0, out, sizeof(out), &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_OK);
    assert(out_len > 0);

    st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, 0, out, sizeof(out), &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_OK);
    assert(out_len > 0);

    st = paddle_ble_gatt_handle_read("00000000-0000-0000-0000-000000000000", 0, out, sizeof(out), &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_NOT_FOUND);

    st = paddle_ble_gatt_handle_read(NULL, 0, out, sizeof(out), &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
    st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 0, NULL, sizeof(out), &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
}

static void test_gatt_notify_write_handler_stubs(void) {
    uint8_t payload[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    paddle_ble_gatt_status_t st;

    assert(paddle_ble_init() == 0);

    st = paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, payload, sizeof(payload));
    assert(st == PADDLE_BLE_GATT_STATUS_OK);

    st = paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, payload, sizeof(payload)); // read-only
    assert(st == PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);

    st = paddle_ble_gatt_handle_notify("bad-uuid", payload, sizeof(payload));
    assert(st == PADDLE_BLE_GATT_STATUS_NOT_FOUND);

    st = paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, NULL, 1);
    assert(st == PADDLE_BLE_GATT_STATUS_INVALID_ARG);

    st = paddle_ble_gatt_handle_write(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, payload, sizeof(payload));
    assert(st == PADDLE_BLE_GATT_STATUS_OK);

    {
        uint8_t big[PADDLE_BLE_TRANSFER_CTRL_MAX_PAYLOAD + 1u];
        memset(big, 0, sizeof(big));
        st = paddle_ble_gatt_handle_write(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, big, sizeof(big));
        assert(st == PADDLE_BLE_GATT_STATUS_NO_MEM);
    }

    st = paddle_ble_gatt_handle_write(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, payload, sizeof(payload));
    assert(st == PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
}

static void test_query_validate(void) {
    paddle_ble_session_index_query_t q;
    memset(&q, 0, sizeof(q));
    q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
    assert(paddle_ble_session_index_query_validate(&q) == 0);
    q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX + 1;
    assert(paddle_ble_session_index_query_validate(&q) == -1);
    assert(paddle_ble_session_index_query_validate(NULL) == -1);
}

int main(void) {
    test_session_index_entry_roundtrip();
    test_session_index_entry_bounds();
    test_session_index_page_roundtrip();
    test_session_index_page_bounds();
    test_gatt_read_handler_stub();
    test_gatt_notify_write_handler_stubs();
    test_query_validate();
    puts("test_ble_gatt_session_index: PASS");
    return 0;
}

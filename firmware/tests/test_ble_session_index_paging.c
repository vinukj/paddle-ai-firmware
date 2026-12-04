/*
 * DRAFT / TBD — Host cc test for BLE session index paging/list behavior.
 *
 * Scope (DRAFT/TBD, NOT protocol-final):
 * - Exercises BLE session index paging over the in-RAM g_ble.session_index
 *   snapshot via paddle_ble_get_session_index_page().
 * - Verifies bounds checks, offset/entry_count/has_more behavior, and draft
 *   include_synced filtering semantics.
 * - Paging is implemented as a DRAFT stub over RAM-backed snapshot state; it is
 *   not journal-backed and offset/filter semantics MUST be frozen in protocol/.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/tests/test_ble_session_index_paging.c \
 *     -o /tmp/test_ble_session_index_paging && /tmp/test_ble_session_index_paging
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"

static void fill_entry(paddle_ble_session_index_entry_t *e, uint32_t seed, bool synced) {
    memset(e, 0, sizeof(*e));
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) {
        e->session_id[i] = (uint8_t)(0x40u + seed * 17u + i);
    }
    for (size_t i = 0; i < PADDLE_BLE_SESSION_DIGEST_LEN; ++i) {
        e->content_digest[i] = (uint8_t)(0xB0u + seed + i);
    }
    e->start_ms = 10000u + seed * 1000u;
    e->end_ms = 11000u + seed * 1000u;
    e->event_count = 3u + seed;
    e->byte_length = 256u + seed * 32u;
    e->first_sequence = 100u + seed * 10u;
    e->last_sequence = 109u + seed * 10u;
    e->state = PADDLE_BLE_SESSION_STATE_COMPLETE;
    e->synced = synced;
}

static void test_paging_bounds_uninitialized(void) {
    /* DRAFT/TBD: uninitialized -> -1 with INVALID_REQUEST and zeroed page.
     * g_ble starts zeroed in BSS; this test runs before any paddle_ble_init(). */
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;

    memset(&q, 0, sizeof(q));
    q.max_entries = 1u;
    q.requested_offset = 0u;
    q.include_synced = true;

    memset(&page, 0xAA, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == -1);
    assert(page.total_sessions == 0u);
    assert(page.offset == 0u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);

    /* NULL out is rejected defensively. */
    assert(paddle_ble_get_session_index_page(&q, NULL) == -1);
}

static void test_paging_bounds_invalid_args(void) {
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;
    paddle_ble_status_t status;

    assert(paddle_ble_init() == 0);

    memset(&q, 0, sizeof(q));
    q.max_entries = 1u;
    q.requested_offset = 0u;
    q.include_synced = true;

    /* DRAFT/TBD: NULL query/out rejected. */
    memset(&page, 0xAA, sizeof(page));
    assert(paddle_ble_get_session_index_page(NULL, &page) == -1);
    assert(page.total_sessions == 0u);
    assert(page.offset == 0u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);
    paddle_ble_get_status(&status);
    assert(status.last_error == PADDLE_BLE_ERR_INVALID_REQUEST);

    assert(paddle_ble_get_session_index_page(&q, NULL) == -1);

    /* DRAFT/TBD: max_entries above fixed stub limit rejected as OUT_OF_RANGE. */
    q.max_entries = (uint16_t)(PADDLE_BLE_MAX_SESSION_INDEX + 1u);
    memset(&page, 0xAA, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == -1);
    assert(page.total_sessions == 0u);
    assert(page.offset == 0u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);
    paddle_ble_get_status(&status);
    assert(status.last_error == PADDLE_BLE_ERR_OUT_OF_RANGE);
}

static void test_query_validate_bounds(void) {
    /* DRAFT/TBD: query validation is a lightweight bounds helper. */
    paddle_ble_session_index_query_t q;
    memset(&q, 0, sizeof(q));

    q.max_entries = 0u;
    assert(paddle_ble_session_index_query_validate(&q) == 0);
    q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
    assert(paddle_ble_session_index_query_validate(&q) == 0);
    q.max_entries = (uint16_t)(PADDLE_BLE_MAX_SESSION_INDEX + 1u);
    assert(paddle_ble_session_index_query_validate(&q) == -1);
    assert(paddle_ble_session_index_query_validate(NULL) == -1);
}

static void test_paging_multiple_sessions_real_behavior(void) {
    /* DRAFT/TBD: upsert multiple sessions into the bounded RAM-backed index,
     * then query pages. Paging copies matching entries from the snapshot in
     * current stored order; requested_offset indexes into the full session list. */
    paddle_ble_session_index_entry_t e[3];
    paddle_ble_session_index_t idx;
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;

    assert(paddle_ble_init() == 0);

    for (uint32_t i = 0; i < 3u; ++i) {
        fill_entry(&e[i], i, (i % 2u) == 1u); /* 0: unsynced, 1: synced, 2: unsynced */
        assert(paddle_ble_session_index_upsert_entry(&e[i]) == 0);
    }

    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == 3u);
    assert(idx.total_sessions == 3u);

    /* First page: request 2 entries from offset 0, include synced. */
    memset(&q, 0, sizeof(q));
    q.requested_offset = 0u;
    q.max_entries = 2u;
    q.include_synced = true;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 0u);
    assert(page.entry_count == 2u);
    assert(page.has_more == true);
    assert(memcmp(page.entries[0].session_id, e[0].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(memcmp(page.entries[1].session_id, e[1].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);

    /* Second page: offset 2 gets remaining entry. */
    q.requested_offset = 2u;
    q.max_entries = 2u;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 2u);
    assert(page.entry_count == 1u);
    assert(page.has_more == false);
    assert(memcmp(page.entries[0].session_id, e[2].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);

    /* Offset at end returns empty page. */
    q.requested_offset = 3u;
    q.max_entries = 2u;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 3u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);

    /* Offset past end is a bounds/list edge case; DRAFT/TBD returns empty page. */
    q.requested_offset = 10u;
    q.max_entries = 1u;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 10u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);
}

static void test_paging_include_synced_filter(void) {
    /* DRAFT/TBD: include_synced==false skips entries where synced==true.
     * requested_offset remains an index into the full stored list (not filtered
     * list) for DRAFT/TBD simplicity. */
    paddle_ble_session_index_entry_t e[4];
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;

    assert(paddle_ble_init() == 0);

    /* Stored order: [unsynced, synced, unsynced, synced] */
    fill_entry(&e[0], 10u, false);
    fill_entry(&e[1], 11u, true);
    fill_entry(&e[2], 12u, false);
    fill_entry(&e[3], 13u, true);
    for (int i = 0; i < 4; ++i) {
        assert(paddle_ble_session_index_upsert_entry(&e[i]) == 0);
    }

    memset(&q, 0, sizeof(q));
    q.requested_offset = 0u;
    q.max_entries = 8u;
    q.include_synced = false;
    memset(&page, 0xDD, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 4u);
    assert(page.offset == 0u);
    assert(page.entry_count == 2u);
    assert(page.has_more == false);
    assert(memcmp(page.entries[0].session_id, e[0].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(memcmp(page.entries[1].session_id, e[2].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);

    /* Offset into full list: offset=1 points at synced entry; it is skipped. */
    q.requested_offset = 1u;
    q.max_entries = 8u;
    q.include_synced = false;
    memset(&page, 0xDD, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.offset == 1u);
    assert(page.entry_count == 1u);
    assert(page.has_more == false);
    assert(memcmp(page.entries[0].session_id, e[2].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);

    /* has_more with filter: only room for 1 matching entry. */
    q.requested_offset = 0u;
    q.max_entries = 1u;
    q.include_synced = false;
    memset(&page, 0xDD, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.entry_count == 1u);
    assert(page.has_more == true);
    assert(memcmp(page.entries[0].session_id, e[0].session_id, PADDLE_BLE_SESSION_ID_LEN) == 0);

    /* include_synced=true returns all. */
    q.requested_offset = 0u;
    q.max_entries = 8u;
    q.include_synced = true;
    memset(&page, 0xDD, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.entry_count == 4u);
    assert(page.has_more == false);
}

static void test_paging_bounds_max_entries_and_capacity(void) {
    /* DRAFT/TBD: list/paging queries must respect PADDLE_BLE_MAX_SESSION_INDEX. */
    paddle_ble_session_index_entry_t e;
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;

    assert(paddle_ble_init() == 0);

    for (uint32_t i = 0; i < PADDLE_BLE_MAX_SESSION_INDEX; ++i) {
        fill_entry(&e, i, false);
        assert(paddle_ble_session_index_upsert_entry(&e) == 0);
    }

    /* At capacity, another unique insert fails (bounds). */
    fill_entry(&e, 99u, false);
    assert(paddle_ble_session_index_upsert_entry(&e) == -1);

    /* max_entries == limit is accepted and returns entries. */
    memset(&q, 0, sizeof(q));
    q.requested_offset = 0u;
    q.include_synced = true;

    q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
    memset(&page, 0, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == PADDLE_BLE_MAX_SESSION_INDEX);
    assert(page.offset == 0u);
    assert(page.entry_count == PADDLE_BLE_MAX_SESSION_INDEX);
    assert(page.has_more == false);

    q.max_entries = (uint16_t)(PADDLE_BLE_MAX_SESSION_INDEX + 1u);
    memset(&page, 0xAA, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == -1);
    assert(page.entry_count == 0u);
}

int main(void) {
    test_paging_bounds_uninitialized();
    test_paging_bounds_invalid_args();
    test_query_validate_bounds();
    test_paging_multiple_sessions_real_behavior();
    test_paging_include_synced_filter();
    test_paging_bounds_max_entries_and_capacity();
    puts("test_ble_session_index_paging: PASS");
    return 0;
}

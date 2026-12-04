/*
 * DRAFT / TBD — Host cc test for BLE session index paging/list behavior.
 *
 * Scope (DRAFT/TBD, NOT protocol-final):
 * - Exercises existing draft BLE session index paging/list APIs with multiple
 *   sessions present and bounds checks.
 * - Uses paddle_ble_get_session_index_page(), paddle_ble_session_index_query_t,
 *   paddle_ble_session_index_upsert_entry(), and query validation helpers.
 * - Current paging implementation is a DRAFT stub: it reports total_sessions and
 *   echoes requested_offset but does not yet populate paged entries/has_more.
 *   Assertions below document that stub behavior explicitly where applicable.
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

static void fill_entry(paddle_ble_session_index_entry_t *e, uint32_t seed) {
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
    e->synced = (seed % 2u) == 1u;
}

static void test_paging_bounds_uninitialized(void) {
    /* DRAFT/TBD: page query rejects uninitialized service and invalid args.
     * g_ble starts zeroed in BSS; this test runs before any paddle_ble_init(). */
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;

    memset(&q, 0, sizeof(q));
    q.max_entries = 1u;
    q.requested_offset = 0u;
    q.include_synced = true;

    memset(&page, 0xAA, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == -1);
    /* DRAFT/TBD: on error, draft API zeroes output page. */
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

    assert(paddle_ble_init() == 0);

    memset(&q, 0, sizeof(q));
    q.max_entries = 1;
    q.requested_offset = 0;
    q.include_synced = true;

    /* DRAFT/TBD: NULL query/out rejected. */
    assert(paddle_ble_get_session_index_page(NULL, &page) == -1);
    assert(paddle_ble_get_session_index_page(&q, NULL) == -1);

    /* DRAFT/TBD: max_entries above fixed stub limit rejected as OUT_OF_RANGE. */
    q.max_entries = (uint16_t)(PADDLE_BLE_MAX_SESSION_INDEX + 1u);
    memset(&page, 0xAA, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == -1);
    /* On error, page is zeroed by draft API. */
    assert(page.total_sessions == 0u);
    assert(page.offset == 0u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);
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

static void test_paging_list_multiple_sessions_stub_behavior(void) {
    /* DRAFT/TBD: upsert multiple sessions into the bounded RAM-backed index,
     * then query pages. Current get_session_index_page is a stub: it reports
     * total_sessions and requested offset but does not populate entries yet. */
    paddle_ble_session_index_entry_t e;
    paddle_ble_session_index_t idx;
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;

    assert(paddle_ble_init() == 0);

    for (uint32_t i = 0; i < 3u; ++i) {
        fill_entry(&e, i);
        assert(paddle_ble_session_index_upsert_entry(&e) == 0);
    }

    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == 3u);
    assert(idx.total_sessions == 3u);

    /* Page 0 request. DRAFT/TBD stub behavior: total/offset echoed, no entries. */
    memset(&q, 0, sizeof(q));
    q.requested_offset = 0u;
    q.max_entries = 2u;
    q.include_synced = true;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 0u);
    /* DRAFT/TBD: stub does not fill entries yet. */
    assert(page.entry_count == 0u);
    assert(page.has_more == false);

    /* Offset within range. DRAFT/TBD stub echoes offset, no entries populated. */
    q.requested_offset = 1u;
    q.max_entries = 2u;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 1u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);

    /* Offset at/after end is a bounds/list edge case. DRAFT/TBD stub currently
     * echoes offset and returns empty page; real paging should enforce has_more/
     * entry_count semantics. */
    q.requested_offset = 3u;
    q.max_entries = 2u;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 3u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);

    q.requested_offset = 10u;
    q.max_entries = 1u;
    memset(&page, 0xCC, sizeof(page));
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == 3u);
    assert(page.offset == 10u);
    assert(page.entry_count == 0u);
    assert(page.has_more == false);
}

static void test_paging_bounds_max_entries_and_capacity(void) {
    /* DRAFT/TBD: list/paging queries must respect PADDLE_BLE_MAX_SESSION_INDEX. */
    paddle_ble_session_index_entry_t e;
    paddle_ble_session_index_query_t q;
    paddle_ble_session_index_page_t page;

    assert(paddle_ble_init() == 0);

    for (uint32_t i = 0; i < PADDLE_BLE_MAX_SESSION_INDEX; ++i) {
        fill_entry(&e, i);
        assert(paddle_ble_session_index_upsert_entry(&e) == 0);
    }

    /* At capacity, another unique insert fails (bounds). */
    fill_entry(&e, 99u);
    assert(paddle_ble_session_index_upsert_entry(&e) == -1);

    /* max_entries == limit is accepted; limit+1 rejected. */
    memset(&q, 0, sizeof(q));
    q.requested_offset = 0u;
    q.include_synced = true;

    q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
    assert(paddle_ble_get_session_index_page(&q, &page) == 0);
    assert(page.total_sessions == PADDLE_BLE_MAX_SESSION_INDEX);
    assert(page.offset == 0u);

    q.max_entries = (uint16_t)(PADDLE_BLE_MAX_SESSION_INDEX + 1u);
    assert(paddle_ble_get_session_index_page(&q, &page) == -1);
}

int main(void) {
    test_paging_bounds_uninitialized();
    test_paging_bounds_invalid_args();
    test_query_validate_bounds();
    test_paging_list_multiple_sessions_stub_behavior();
    test_paging_bounds_max_entries_and_capacity();
    puts("test_ble_session_index_paging: PASS");
    return 0;
}

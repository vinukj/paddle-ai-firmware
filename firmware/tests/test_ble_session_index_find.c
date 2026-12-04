/*
 * DRAFT / TBD — Host cc test for finding a BLE session index entry by session_id
 * in the BLE service snapshot (RAM-backed).
 *
 * Scope (DRAFT/TBD, NOT protocol-final):
 * - Exercises paddle_ble_session_index_find_entry() bounds/invalid-arg behavior.
 * - Verifies lookup over the in-RAM g_ble.session_index snapshot (no radio/
 *   flash/sensor I/O, non-blocking).
 * - Session ID matching is a raw byte compare over PADDLE_BLE_SESSION_ID_LEN.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/tests/test_ble_session_index_find.c \
 *     -o /tmp/test_ble_session_index_find && /tmp/test_ble_session_index_find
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
        e->session_id[i] = (uint8_t)(0x20u + seed * 13u + i);
    }
    for (size_t i = 0; i < PADDLE_BLE_SESSION_DIGEST_LEN; ++i) {
        e->content_digest[i] = (uint8_t)(0xA0u + seed + i);
    }
    e->start_ms = 5000u + seed * 100u;
    e->end_ms = 6000u + seed * 100u;
    e->event_count = 10u + seed;
    e->byte_length = 128u + seed;
    e->first_sequence = seed * 10u;
    e->last_sequence = seed * 10u + 9u;
    e->state = PADDLE_BLE_SESSION_STATE_COMPLETE;
    e->synced = synced;
}

static void test_find_bounds_uninitialized(void) {
    /* DRAFT/TBD: uninitialized -> -1 with INVALID_REQUEST and zeroed out.
     * g_ble starts zeroed in BSS; this test runs before any paddle_ble_init(). */
    uint8_t id[PADDLE_BLE_SESSION_ID_LEN];
    paddle_ble_session_index_entry_t out;
    paddle_ble_status_t status;

    memset(id, 0x11, sizeof(id));
    memset(&out, 0xAA, sizeof(out));

    assert(paddle_ble_session_index_find_entry(id, &out) == -1);
    assert(out.session_id[0] == 0u);
    assert(out.event_count == 0u);
    assert(out.byte_length == 0u);

    paddle_ble_get_status(&status);
    assert(status.last_error == PADDLE_BLE_ERR_INVALID_REQUEST);
}

static void test_find_bounds_invalid_args(void) {
    uint8_t id[PADDLE_BLE_SESSION_ID_LEN];
    uint8_t zero_id[PADDLE_BLE_SESSION_ID_LEN];
    paddle_ble_session_index_entry_t out;
    paddle_ble_status_t status;

    assert(paddle_ble_init() == 0);
    memset(id, 0x22, sizeof(id));
    memset(zero_id, 0, sizeof(zero_id));

    /* NULL out is rejected. */
    assert(paddle_ble_session_index_find_entry(id, NULL) == -1);

    /* NULL session_id is rejected and out is zeroed. */
    memset(&out, 0xAA, sizeof(out));
    assert(paddle_ble_session_index_find_entry(NULL, &out) == -1);
    assert(out.session_id[0] == 0u);
    assert(out.event_count == 0u);
    paddle_ble_get_status(&status);
    assert(status.last_error == PADDLE_BLE_ERR_INVALID_REQUEST);

    /* DRAFT/TBD: all-zero session_id is rejected as invalid/ambiguous. */
    memset(&out, 0xAA, sizeof(out));
    assert(paddle_ble_session_index_find_entry(zero_id, &out) == -1);
    assert(out.session_id[0] == 0u);
    paddle_ble_get_status(&status);
    assert(status.last_error == PADDLE_BLE_ERR_INVALID_REQUEST);
}

static void test_find_not_found(void) {
    paddle_ble_session_index_entry_t e;
    paddle_ble_session_index_entry_t out;
    uint8_t missing_id[PADDLE_BLE_SESSION_ID_LEN];

    assert(paddle_ble_init() == 0);

    /* Empty snapshot: not found. */
    memset(missing_id, 0x33, sizeof(missing_id));
    memset(&out, 0xAA, sizeof(out));
    assert(paddle_ble_session_index_find_entry(missing_id, &out) == -1);
    assert(out.session_id[0] == 0u);
    assert(out.byte_length == 0u);

    /* Populate one entry; different id is not found. */
    fill_entry(&e, 1u, false);
    assert(paddle_ble_session_index_upsert_entry(&e) == 0);

    memset(missing_id, 0x44, sizeof(missing_id));
    memset(&out, 0xAA, sizeof(out));
    assert(paddle_ble_session_index_find_entry(missing_id, &out) == -1);
    assert(out.session_id[0] == 0u);
    assert(out.event_count == 0u);
}

static void test_find_success_and_copy(void) {
    paddle_ble_session_index_entry_t e1;
    paddle_ble_session_index_entry_t e2;
    paddle_ble_session_index_entry_t e3;
    paddle_ble_session_index_entry_t out;

    assert(paddle_ble_init() == 0);
    fill_entry(&e1, 1u, false);
    fill_entry(&e2, 2u, true);
    fill_entry(&e3, 3u, false);
    assert(paddle_ble_session_index_upsert_entry(&e1) == 0);
    assert(paddle_ble_session_index_upsert_entry(&e2) == 0);
    assert(paddle_ble_session_index_upsert_entry(&e3) == 0);

    /* Find middle entry; returned copy must match exactly. */
    memset(&out, 0, sizeof(out));
    assert(paddle_ble_session_index_find_entry(e2.session_id, &out) == 0);
    assert(memcmp(&out, &e2, sizeof(out)) == 0);
    assert(out.synced == true);
    assert(out.event_count == e2.event_count);
    assert(out.byte_length == e2.byte_length);
    assert(out.first_sequence == e2.first_sequence);
    assert(out.last_sequence == e2.last_sequence);

    /* Find first and last too (bounds over snapshot). */
    memset(&out, 0, sizeof(out));
    assert(paddle_ble_session_index_find_entry(e1.session_id, &out) == 0);
    assert(memcmp(&out, &e1, sizeof(out)) == 0);

    memset(&out, 0, sizeof(out));
    assert(paddle_ble_session_index_find_entry(e3.session_id, &out) == 0);
    assert(memcmp(&out, &e3, sizeof(out)) == 0);
}

static void test_find_after_upsert_replace(void) {
    paddle_ble_session_index_entry_t e;
    paddle_ble_session_index_entry_t out;

    assert(paddle_ble_init() == 0);
    fill_entry(&e, 7u, false);
    e.event_count = 5u;
    e.byte_length = 100u;
    assert(paddle_ble_session_index_upsert_entry(&e) == 0);

    /* Update same session_id (upsert replace). */
    e.synced = true;
    e.event_count = 9u;
    e.byte_length = 222u;
    e.state = PADDLE_BLE_SESSION_STATE_OVERFLOWED;
    assert(paddle_ble_session_index_upsert_entry(&e) == 0);

    memset(&out, 0, sizeof(out));
    assert(paddle_ble_session_index_find_entry(e.session_id, &out) == 0);
    assert(out.synced == true);
    assert(out.event_count == 9u);
    assert(out.byte_length == 222u);
    assert(out.state == PADDLE_BLE_SESSION_STATE_OVERFLOWED);
}

static void test_find_does_not_match_partial_id(void) {
    paddle_ble_session_index_entry_t e;
    paddle_ble_session_index_entry_t out;
    uint8_t near_id[PADDLE_BLE_SESSION_ID_LEN];

    assert(paddle_ble_init() == 0);
    fill_entry(&e, 5u, false);
    assert(paddle_ble_session_index_upsert_entry(&e) == 0);

    /* One-byte difference must not match (bounds-checked full-length compare). */
    memcpy(near_id, e.session_id, PADDLE_BLE_SESSION_ID_LEN);
    near_id[PADDLE_BLE_SESSION_ID_LEN - 1] ^= 0xFFu;
    memset(&out, 0xAA, sizeof(out));
    assert(paddle_ble_session_index_find_entry(near_id, &out) == -1);
    assert(out.session_id[0] == 0u);
}

int main(void) {
    test_find_bounds_uninitialized();
    test_find_bounds_invalid_args();
    test_find_not_found();
    test_find_success_and_copy();
    test_find_after_upsert_replace();
    test_find_does_not_match_partial_id();
    puts("test_ble_session_index_find: PASS");
    return 0;
}

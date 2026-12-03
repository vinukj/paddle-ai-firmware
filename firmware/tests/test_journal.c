/*
 * Draft C tests for firmware/storage/journal.c (Phase 1 journal skeleton).
 *
 * DRAFT / NOT FROZEN:
 * - Tests the RAM-backed mock journal behavior required by the task:
 *   append-only behavior, CRC/checkpoint placeholders (TBD), recovery scan,
 *   overflow flag, and never-overwrite-committed semantics.
 * - Compile/run from repo root:
 *     cc -std=c11 -Wall -Wextra -Werror -I. \
 *       firmware/storage/journal.c firmware/tests/test_journal.c \
 *       -o /tmp/test_journal && /tmp/test_journal
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/storage/journal.h"

/* Test-only helpers exposed by the RAM-backed mock (not part of journal.h). */
extern void paddle_journal_test_simulate_reboot(void);
extern void paddle_journal_test_reset_all(void);
extern uint8_t *paddle_journal_test_buffer(void);
extern uint32_t paddle_journal_test_buffer_size(void);
extern uint32_t paddle_journal_test_committed_pos(void);

static int g_failures = 0;

#define ASSERT_TRUE(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_U32(got, want, msg) do { \
    uint32_t _g = (uint32_t)(got); uint32_t _w = (uint32_t)(want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s got=%u want=%u (%s:%d)\n", msg, _g, _w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_STATUS(got, want, msg) do { \
    paddle_journal_status_t _g = (got); paddle_journal_status_t _w = (want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s status got=%d want=%d (%s:%d)\n", msg, (int)_g, (int)_w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

static void fill_record(uint8_t *buf, size_t len, uint32_t seed) {
    for (size_t i = 0; i < len; ++i) {
        buf[i] = (uint8_t)((seed * 131u + (uint32_t)i * 7u) & 0xFFu);
    }
}

static void test_init_and_info(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init ok");

    paddle_journal_info_t info;
    memset(&info, 0xAA, sizeof(info));
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "get_info ok");
    ASSERT_EQ_U32(info.event_count, 0, "event_count starts 0");
    ASSERT_EQ_U32(info.next_sequence, 0, "next_sequence starts 0");
    ASSERT_EQ_U32(info.used_bytes, 0, "used_bytes starts 0");
    ASSERT_TRUE(info.usable_bytes > 0, "usable_bytes > 0");
    ASSERT_TRUE(info.overflowed == false, "not overflowed");
    ASSERT_TRUE(info.dirty == false, "not dirty");
}

static void test_append_only_and_checkpoint(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    uint8_t rec[64];
    fill_record(rec, sizeof(rec), 1);
    ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append 1");

    paddle_journal_info_t info;
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after append");
    ASSERT_EQ_U32(info.event_count, 1, "event_count 1");
    ASSERT_EQ_U32(info.next_sequence, 1, "next_sequence 1");
    ASSERT_TRUE(info.used_bytes > 0, "used_bytes grew");
    ASSERT_TRUE(info.dirty == true, "dirty after append");

    uint32_t used_after_first = info.used_bytes;
    fill_record(rec, sizeof(rec), 2);
    ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append 2");
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after append 2");
    ASSERT_EQ_U32(info.event_count, 2, "event_count 2");
    ASSERT_TRUE(info.used_bytes > used_after_first, "append-only: used_bytes increases");

    /* Checkpoint is a placeholder/TBD metadata persistence point in this draft. */
    ASSERT_STATUS(paddle_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after checkpoint");
    ASSERT_TRUE(info.dirty == false, "not dirty after checkpoint");
    uint32_t committed = paddle_journal_test_committed_pos();
    ASSERT_TRUE(committed == info.used_bytes, "checkpoint commits write position (draft)");
}

static void test_recovery_scan_after_reboot(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    uint8_t rec[64];
    for (uint32_t i = 0; i < 5; ++i) {
        fill_record(rec, sizeof(rec), 100 + i);
        ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append");
    }
    ASSERT_STATUS(paddle_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");

    paddle_journal_info_t before;
    ASSERT_STATUS(paddle_journal_get_info(&before), PADDLE_JOURNAL_OK, "info before reboot");
    ASSERT_EQ_U32(before.event_count, 5, "count before reboot");
    ASSERT_TRUE(before.dirty == false, "clean before reboot");

    /* Simulate power loss/reboot: runtime state lost, RAM buffer bytes remain. */
    paddle_journal_test_simulate_reboot();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init after reboot (recovery scan)");

    paddle_journal_info_t after;
    ASSERT_STATUS(paddle_journal_get_info(&after), PADDLE_JOURNAL_OK, "info after reboot");
    ASSERT_EQ_U32(after.event_count, before.event_count, "recovered event_count");
    ASSERT_EQ_U32(after.next_sequence, before.next_sequence, "recovered next_sequence");
    ASSERT_EQ_U32(after.used_bytes, before.used_bytes, "recovered used_bytes");
    ASSERT_TRUE(after.dirty == false, "recovered committed state is clean");
}

static void test_recovery_stops_at_corrupt_uncommitted_tail(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    uint8_t rec[64];
    for (uint32_t i = 0; i < 3; ++i) {
        fill_record(rec, sizeof(rec), 200 + i);
        ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append committed");
    }
    ASSERT_STATUS(paddle_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint committed");

    paddle_journal_info_t committed_info;
    ASSERT_STATUS(paddle_journal_get_info(&committed_info), PADDLE_JOURNAL_OK, "committed info");
    uint32_t committed_pos = paddle_journal_test_committed_pos();
    ASSERT_TRUE(committed_pos > 0, "committed_pos > 0");

    /* Append an uncommitted record, then corrupt it to simulate power-loss/corruption. */
    fill_record(rec, sizeof(rec), 999);
    ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append uncommitted");
    paddle_journal_info_t dirty_info;
    ASSERT_STATUS(paddle_journal_get_info(&dirty_info), PADDLE_JOURNAL_OK, "dirty info");
    ASSERT_TRUE(dirty_info.dirty == true, "dirty before corruption");

    /* Corrupt one byte in the uncommitted tail (beyond committed boundary). */
    uint8_t *buf = paddle_journal_test_buffer();
    uint32_t corrupt_at = committed_pos + 2; /* inside uncommitted frame header/payload area */
    ASSERT_TRUE(corrupt_at < dirty_info.used_bytes, "corrupt target within uncommitted tail");
    buf[corrupt_at] ^= 0x01u;

    paddle_journal_test_simulate_reboot();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init recovery after corruption");

    paddle_journal_info_t recovered;
    ASSERT_STATUS(paddle_journal_get_info(&recovered), PADDLE_JOURNAL_OK, "recovered info");
    /* Committed data must survive; corrupt uncommitted tail must not be trusted. */
    ASSERT_EQ_U32(recovered.event_count, committed_info.event_count, "committed count preserved");
    ASSERT_EQ_U32(recovered.next_sequence, committed_info.next_sequence, "committed next_sequence preserved");
    ASSERT_EQ_U32(paddle_journal_test_committed_pos(), committed_pos, "committed_pos preserved");
    ASSERT_TRUE(recovered.used_bytes >= committed_pos, "used_bytes at least committed");
    /* With this draft scanner, scan stops at corrupt frame and keeps committed state. */
    ASSERT_TRUE(recovered.dirty == false, "dirty false when recovered to checkpoint boundary");
}

static void test_never_overwrite_committed(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    uint8_t rec[64];
    for (uint32_t i = 0; i < 4; ++i) {
        fill_record(rec, sizeof(rec), 300 + i);
        ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append");
    }
    ASSERT_STATUS(paddle_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");
    uint32_t committed_pos = paddle_journal_test_committed_pos();
    ASSERT_TRUE(committed_pos > 0, "has committed bytes");

    uint8_t *buf = paddle_journal_test_buffer();
    uint8_t snapshot[1024];
    ASSERT_TRUE(committed_pos <= sizeof(snapshot), "snapshot fits (increase buffer if needed)");
    memcpy(snapshot, buf, committed_pos);

    /* More appends and checkpoints must not alter committed byte range [0, committed_pos). */
    for (uint32_t i = 0; i < 8; ++i) {
        fill_record(rec, sizeof(rec), 400 + i);
        ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append after commit");
        if ((i % 2u) == 1u) {
            ASSERT_STATUS(paddle_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint after append");
        }
    }

    ASSERT_TRUE(memcmp(snapshot, buf, committed_pos) == 0, "committed bytes never overwritten");
}

static void test_overflow_flag(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    paddle_journal_info_t info;
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info");
    uint32_t cap = info.usable_bytes;

    uint8_t rec[64];
    fill_record(rec, sizeof(rec), 0x55);
    size_t appended = 0;
    paddle_journal_status_t st = PADDLE_JOURNAL_OK;
    /* Fill until full. 64KiB / ~68 bytes per frame => ~964 records; bound loop. */
    for (size_t i = 0; i < (size_t)cap; ++i) {
        st = paddle_journal_append_event(rec, sizeof(rec));
        if (st == PADDLE_JOURNAL_ERR_FULL) break;
        ASSERT_STATUS(st, PADDLE_JOURNAL_OK, "append until full");
        appended++;
    }

    ASSERT_STATUS(st, PADDLE_JOURNAL_ERR_FULL, "eventually returns FULL");
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after overflow");
    ASSERT_TRUE(info.overflowed == true, "overflow flag set");
    ASSERT_TRUE(info.event_count == (uint32_t)appended, "count matches successful appends");
    ASSERT_TRUE(info.used_bytes <= cap, "used_bytes within capacity");

    /* After overflow, further appends must keep failing with FULL (no overwrite). */
    ASSERT_STATUS(paddle_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_ERR_FULL, "still full");
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info still readable");
    ASSERT_TRUE(info.overflowed == true, "overflow flag still set");
}

static void test_invalid_args(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");
    ASSERT_STATUS(paddle_journal_append_event(NULL, 64), PADDLE_JOURNAL_ERR_INVALID, "NULL record rejected");
    uint8_t rec[1] = {0};
    ASSERT_STATUS(paddle_journal_append_event(rec, 0), PADDLE_JOURNAL_ERR_INVALID, "zero len rejected");
    ASSERT_STATUS(paddle_journal_get_info(NULL), PADDLE_JOURNAL_ERR_INVALID, "NULL info rejected");
}

int main(void) {
    test_init_and_info();
    test_append_only_and_checkpoint();
    test_recovery_scan_after_reboot();
    test_recovery_stops_at_corrupt_uncommitted_tail();
    test_never_overwrite_committed();
    test_overflow_flag();
    test_invalid_args();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: journal draft tests (append-only, CRC/checkpoint TBD, recovery scan, overflow, never-overwrite-committed)\n");
    return 0;
}

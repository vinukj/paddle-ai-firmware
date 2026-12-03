/*
 * Draft host tests for flash_journal_backend skeleton using a mock QSPI flash.
 *
 * DRAFT / NOT HARDWARE-VERIFIED:
 * - Exercises the flash_journal_backend draft over a RAM mock flash array with
 *   simple NOR-like semantics (erase to 0xFF, program can only clear bits).
 * - Validates append-only behavior, CRC/checkpoint placeholders (TBD), recovery
 *   scan, overflow flag, and never-overwrite-committed semantics.
 * - CRC parameters and on-flash framing are NOT protocol-final.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/storage/flash_journal_backend.c \
 *     firmware/tests/mock_qspi_flash.c \
 *     firmware/tests/test_flash_journal_backend.c \
 *     -o /tmp/test_flash_journal_backend && /tmp/test_flash_journal_backend
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/storage/flash_journal_backend.h"
#include "firmware/tests/mock_qspi_flash.h"

/* Test-only helpers exposed by flash_journal_backend.c (not in public header). */
extern void paddle_flash_journal_test_reset_state(void);
extern void paddle_flash_journal_test_simulate_reboot(void);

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

#define ASSERT_QSPI_STATUS(got, want, msg) do { \
    paddle_qspi_status_t _g = (got); paddle_qspi_status_t _w = (want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s qspi status got=%d want=%d (%s:%d)\n", msg, (int)_g, (int)_w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

static paddle_flash_journal_config_t make_cfg(uint32_t size_bytes) {
    paddle_flash_journal_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.region_addr = 0;
    cfg.region_size_bytes = size_bytes;
    cfg.erase_unit_bytes = 4096;
    cfg.write_align_bytes = 1;
    cfg.reserved_margin_bytes = size_bytes / 5u; /* 20% draft example */
    return cfg;
}

static void fill_record(uint8_t *buf, size_t len, uint32_t seed) {
    for (size_t i = 0; i < len; ++i) buf[i] = (uint8_t)((seed * 131u + (uint32_t)i * 7u) & 0xFFu);
}

static void setup_fresh(uint32_t size_bytes) {
    paddle_flash_journal_test_reset_state();
    mock_qspi_flash_reset(size_bytes, 4096);
    paddle_flash_journal_config_t cfg = make_cfg(size_bytes);
    ASSERT_STATUS(paddle_flash_journal_configure(&cfg), PADDLE_JOURNAL_OK, "configure");
    ASSERT_QSPI_STATUS(paddle_qspi_init(), PADDLE_QSPI_OK, "qspi init for format");
    ASSERT_STATUS(paddle_flash_journal_format(), PADDLE_JOURNAL_OK, "format");
}

static void test_configure_and_format(void) {
    paddle_flash_journal_test_reset_state();
    mock_qspi_flash_reset(64 * 1024, 4096);
    ASSERT_STATUS(paddle_flash_journal_configure(NULL), PADDLE_JOURNAL_ERR_INVALID, "null cfg rejected");
    paddle_flash_journal_config_t bad = make_cfg(0);
    ASSERT_STATUS(paddle_flash_journal_configure(&bad), PADDLE_JOURNAL_ERR_INVALID, "zero size rejected");

    paddle_flash_journal_config_t cfg = make_cfg(64 * 1024);
    ASSERT_STATUS(paddle_flash_journal_configure(&cfg), PADDLE_JOURNAL_OK, "configure ok");
    ASSERT_QSPI_STATUS(paddle_qspi_init(), PADDLE_QSPI_OK, "qspi init");
    ASSERT_STATUS(paddle_flash_journal_format(), PADDLE_JOURNAL_OK, "format ok");

    paddle_flash_journal_info_t info;
    ASSERT_STATUS(paddle_flash_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after format");
    ASSERT_EQ_U32(info.event_count, 0, "empty after format");
    ASSERT_EQ_U32(info.used_bytes, 0, "used 0 after format");
    ASSERT_TRUE(info.overflowed == false, "not overflowed");
    ASSERT_TRUE(info.dirty == false, "not dirty");

    /* Format should erase to 0xFF (NOR erased state). */
    uint8_t *buf = mock_qspi_flash_buffer();
    ASSERT_TRUE(buf[0] == 0xFFu && buf[100] == 0xFFu && buf[4096] == 0xFFu, "erased bytes are 0xFF");
}

static void test_append_checkpoint_info(void) {
    setup_fresh(64 * 1024);
    uint8_t rec[64];
    fill_record(rec, sizeof(rec), 1);
    ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append 1");

    paddle_flash_journal_info_t info;
    ASSERT_STATUS(paddle_flash_journal_get_info(&info), PADDLE_JOURNAL_OK, "info");
    ASSERT_EQ_U32(info.event_count, 1, "count 1");
    ASSERT_EQ_U32(info.next_sequence, 1, "next 1");
    ASSERT_TRUE(info.used_bytes > 0, "used grew");
    ASSERT_TRUE(info.dirty == true, "dirty after append");

    uint32_t used1 = info.used_bytes;
    fill_record(rec, sizeof(rec), 2);
    ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append 2");
    ASSERT_STATUS(paddle_flash_journal_get_info(&info), PADDLE_JOURNAL_OK, "info2");
    ASSERT_EQ_U32(info.event_count, 2, "count 2");
    ASSERT_TRUE(info.used_bytes > used1, "append-only: grows");

    ASSERT_STATUS(paddle_flash_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");
    ASSERT_STATUS(paddle_flash_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after cp");
    ASSERT_TRUE(info.dirty == false, "clean after checkpoint");
}

static void test_recovery_after_reboot(void) {
    setup_fresh(64 * 1024);
    uint8_t rec[64];
    for (uint32_t i = 0; i < 5; ++i) {
        fill_record(rec, sizeof(rec), 100 + i);
        ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append");
    }
    ASSERT_STATUS(paddle_flash_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");
    paddle_flash_journal_info_t before;
    ASSERT_STATUS(paddle_flash_journal_get_info(&before), PADDLE_JOURNAL_OK, "before");

    paddle_flash_journal_test_simulate_reboot();
    ASSERT_STATUS(paddle_flash_journal_init(), PADDLE_JOURNAL_OK, "reinit/recovery");

    paddle_flash_journal_info_t after;
    ASSERT_STATUS(paddle_flash_journal_get_info(&after), PADDLE_JOURNAL_OK, "after");
    ASSERT_EQ_U32(after.event_count, before.event_count, "recovered count");
    ASSERT_EQ_U32(after.next_sequence, before.next_sequence, "recovered next_sequence");
    ASSERT_EQ_U32(after.used_bytes, before.used_bytes, "recovered used_bytes");
    ASSERT_TRUE(after.dirty == false, "clean recovered");
    ASSERT_TRUE(after.recovered_from_power_loss == false, "no tail loss");
}

static void test_recovery_corrupt_uncommitted_tail(void) {
    setup_fresh(64 * 1024);
    uint8_t rec[64];
    for (uint32_t i = 0; i < 3; ++i) {
        fill_record(rec, sizeof(rec), 200 + i);
        ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append committed");
    }
    ASSERT_STATUS(paddle_flash_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");
    paddle_flash_journal_info_t committed;
    ASSERT_STATUS(paddle_flash_journal_get_info(&committed), PADDLE_JOURNAL_OK, "committed info");

    fill_record(rec, sizeof(rec), 999);
    ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append uncommitted");
    paddle_flash_journal_info_t dirty;
    ASSERT_STATUS(paddle_flash_journal_get_info(&dirty), PADDLE_JOURNAL_OK, "dirty info");
    ASSERT_TRUE(dirty.dirty == true, "dirty");

    /* Corrupt an uncommitted byte in the mock flash. */
    uint8_t *flash = mock_qspi_flash_buffer();
    uint32_t corrupt_at = committed.used_bytes + 2; /* inside uncommitted frame */
    ASSERT_TRUE(corrupt_at < dirty.used_bytes, "corrupt target in tail");
    uint8_t old = flash[corrupt_at];
    flash[corrupt_at] = (uint8_t)(old ^ 0x01u); /* raw corruption in mock */

    paddle_flash_journal_test_simulate_reboot();
    ASSERT_STATUS(paddle_flash_journal_init(), PADDLE_JOURNAL_OK, "recovery init");

    paddle_flash_journal_info_t recovered;
    ASSERT_STATUS(paddle_flash_journal_get_info(&recovered), PADDLE_JOURNAL_OK, "recovered info");
    ASSERT_EQ_U32(recovered.event_count, committed.event_count, "committed count preserved");
    ASSERT_EQ_U32(recovered.next_sequence, committed.next_sequence, "committed next preserved");
    ASSERT_TRUE(recovered.recovered_from_power_loss == true, "tail loss flagged");
    /* dirty may be false because scan stopped at committed boundary in this draft */
    ASSERT_TRUE(recovered.dirty == false, "recovered to committed boundary");
}

static void test_never_overwrite_committed(void) {
    setup_fresh(64 * 1024);
    uint8_t rec[64];
    for (uint32_t i = 0; i < 4; ++i) {
        fill_record(rec, sizeof(rec), 300 + i);
        ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append");
    }
    ASSERT_STATUS(paddle_flash_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");
    paddle_flash_journal_info_t info;
    ASSERT_STATUS(paddle_flash_journal_get_info(&info), PADDLE_JOURNAL_OK, "info");
    uint32_t committed_pos = info.used_bytes;
    ASSERT_TRUE(committed_pos > 0, "committed");

    uint8_t snapshot[4096];
    ASSERT_TRUE(committed_pos <= sizeof(snapshot), "snapshot fits");
    memcpy(snapshot, mock_qspi_flash_buffer(), committed_pos);

    for (uint32_t i = 0; i < 8; ++i) {
        fill_record(rec, sizeof(rec), 400 + i);
        ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_OK, "append after commit");
        if ((i % 2u) == 1u) ASSERT_STATUS(paddle_flash_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");
    }

    ASSERT_TRUE(memcmp(snapshot, mock_qspi_flash_buffer(), committed_pos) == 0, "committed bytes never overwritten");
}

static void test_overflow_flag(void) {
    /* Use small region to hit overflow quickly. Keep erase-aligned size. */
    setup_fresh(4096);
    paddle_flash_journal_info_t info;
    ASSERT_STATUS(paddle_flash_journal_get_info(&info), PADDLE_JOURNAL_OK, "info");
    uint8_t rec[64];
    fill_record(rec, sizeof(rec), 0x55);
    paddle_journal_status_t st = PADDLE_JOURNAL_OK;
    size_t appended = 0;
    for (size_t i = 0; i < 4096; ++i) {
        st = paddle_flash_journal_append_event(rec, sizeof(rec));
        if (st == PADDLE_JOURNAL_ERR_FULL) break;
        ASSERT_STATUS(st, PADDLE_JOURNAL_OK, "append before full");
        appended++;
    }
    ASSERT_STATUS(st, PADDLE_JOURNAL_ERR_FULL, "returns FULL");
    ASSERT_STATUS(paddle_flash_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after full");
    ASSERT_TRUE(info.overflowed == true, "overflow flag set");
    ASSERT_EQ_U32(info.event_count, (uint32_t)appended, "count matches appends");
    ASSERT_STATUS(paddle_flash_journal_append_event(rec, sizeof(rec)), PADDLE_JOURNAL_ERR_FULL, "still full");
}

static void test_invalid_args(void) {
    setup_fresh(64 * 1024);
    uint8_t rec[4] = {0};
    ASSERT_STATUS(paddle_flash_journal_append_event(NULL, 4), PADDLE_JOURNAL_ERR_INVALID, "null rejected");
    ASSERT_STATUS(paddle_flash_journal_append_event(rec, 0), PADDLE_JOURNAL_ERR_INVALID, "zero len rejected");
    ASSERT_STATUS(paddle_flash_journal_get_info(NULL), PADDLE_JOURNAL_ERR_INVALID, "null info rejected");
}

static void test_mock_nor_semantics(void) {
    /* Verifies the mock catches missing-erase/program-overwrite bugs. */
    mock_qspi_flash_reset(4096, 4096);
    ASSERT_QSPI_STATUS(paddle_qspi_init(), PADDLE_QSPI_OK, "init");
    ASSERT_QSPI_STATUS(paddle_qspi_erase(0, 4096), PADDLE_QSPI_OK, "erase");
    uint8_t data[4] = {0xAA, 0x55, 0x00, 0xFF};
    ASSERT_QSPI_STATUS(paddle_qspi_write(0, data, sizeof(data)), PADDLE_QSPI_OK, "program erased");
    uint8_t flip[4] = {0xFF, 0xFF, 0xFF, 0xFF}; /* tries to set 0 bits back to 1 */
    ASSERT_QSPI_STATUS(paddle_qspi_write(0, flip, sizeof(flip)), PADDLE_QSPI_ERR_IO, "NOR cannot set bits without erase");
}

int main(void) {
    test_configure_and_format();
    test_append_checkpoint_info();
    test_recovery_after_reboot();
    test_recovery_corrupt_uncommitted_tail();
    test_never_overwrite_committed();
    test_overflow_flag();
    test_invalid_args();
    test_mock_nor_semantics();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: flash_journal_backend draft tests (mock QSPI flash, append-only, CRC/checkpoint TBD, recovery, overflow, never-overwrite-committed)\n");
    return 0;
}

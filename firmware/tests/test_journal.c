/*
 * Draft C tests for firmware/storage/journal.c (Phase 1 journal skeleton).
 *
 * DRAFT / NOT FROZEN:
 * - Tests the RAM-backed mock journal behavior required by the task:
 *   append-only behavior, CRC/checkpoint placeholders (TBD), recovery scan,
 *   overflow flag, and never-overwrite-committed semantics.
 * - Includes candidate_event_v0 codec wiring tests (encode + CRC placeholder +
 *   append), recovery, and validation. CRC params are NOT protocol-final.
 * - Compile/run from repo root:
 *     cc -std=c11 -Wall -Wextra -Werror -I. \
 *       firmware/protocol/candidate_event_v0.c \
 *       firmware/storage/journal.c firmware/tests/test_journal.c \
 *       -o /tmp/test_journal && /tmp/test_journal
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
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

static uint16_t rd_u16_le_test(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}

static void fill_candidate_event(paddle_candidate_event_v0_t *ev, uint32_t seq) {
    memset(ev, 0, sizeof(*ev));
    ev->schema_version = 0; /* DRAFT/TBD */
    ev->event_flags = (uint8_t)(seq & 0xFFu);
    ev->event_sequence = seq;
    ev->event_start_ms = 1000u + seq * 10u;
    ev->total_event_duration_ms = 200;
    ev->preparation_duration_ms = 50;
    ev->forward_phase_duration_ms = 80;
    ev->follow_through_duration_ms = 70;
    ev->peak_gyro_xyz[0] = (int16_t)(100 + (int)seq);
    ev->peak_gyro_xyz[1] = -200;
    ev->peak_gyro_xyz[2] = 300;
    ev->peak_accel_xyz[0] = 1000;
    ev->peak_accel_xyz[1] = -1000;
    ev->peak_accel_xyz[2] = 16000;
    ev->gyro_rms_xyz[0] = 10;
    ev->gyro_rms_xyz[1] = 20;
    ev->gyro_rms_xyz[2] = 30;
    ev->accel_rms_xyz[0] = 100;
    ev->accel_rms_xyz[1] = 200;
    ev->accel_rms_xyz[2] = 300;
    ev->peak_jerk_proxy_raw = 55;
    ev->attitude_delta_xyz[0] = 1;
    ev->attitude_delta_xyz[1] = -2;
    ev->attitude_delta_xyz[2] = 3;
    ev->audio_envelope_peak_raw = 900;
    ev->audio_transient_band_energy_raw = 800;
    ev->audio_imu_transient_offset_ms = -12;
    ev->post_transient_ringdown_raw = 77;
    ev->pre_event_noise_energy_raw = 11;
    ev->quality_flags = 0x0001;
}

static void test_append_candidate_event_v0_typed(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    paddle_candidate_event_v0_t ev;
    fill_candidate_event(&ev, 42);
    ASSERT_STATUS(paddle_journal_append_candidate_event_v0(&ev), PADDLE_JOURNAL_OK, "append typed candidate event");

    paddle_journal_info_t info;
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info");
    ASSERT_EQ_U32(info.event_count, 1, "event_count 1 after typed append");
    ASSERT_TRUE(info.dirty == true, "dirty after typed append");

    /* Validate encoded record in journal frame: [u16 len][64 bytes][u16 frame_crc] */
    uint8_t *buf = paddle_journal_test_buffer();
    uint16_t rec_len = rd_u16_le_test(buf);
    ASSERT_EQ_U32(rec_len, PADDLE_CE_V0_SIZE, "frame payload len is 64");

    paddle_candidate_event_v0_t decoded;
    ASSERT_TRUE(paddle_candidate_event_v0_decode(&decoded, buf + 2) == 0, "decode stored record");
    ASSERT_EQ_U32(decoded.event_sequence, 42, "decoded sequence matches");
    ASSERT_EQ_U32(decoded.event_start_ms, 1420, "decoded start_ms matches");
    ASSERT_EQ_U32(decoded.quality_flags, 0x0001, "decoded quality_flags matches");
    ASSERT_TRUE(paddle_candidate_event_v0_verify_crc_placeholder(buf + 2) == 1, "stored record CRC placeholder verifies");
}

static void test_append_candidate_event_v0_validation(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");
    ASSERT_STATUS(paddle_journal_append_candidate_event_v0(NULL), PADDLE_JOURNAL_ERR_INVALID, "NULL typed event rejected");

    paddle_journal_info_t info;
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info after invalid");
    ASSERT_EQ_U32(info.event_count, 0, "no event appended on invalid input");
}

static void test_append_candidate_event_v0_recovery_and_validation(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    for (uint32_t i = 0; i < 4; ++i) {
        paddle_candidate_event_v0_t ev;
        fill_candidate_event(&ev, 1000 + i);
        ASSERT_STATUS(paddle_journal_append_candidate_event_v0(&ev), PADDLE_JOURNAL_OK, "append typed event");
    }
    ASSERT_STATUS(paddle_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint typed events");

    paddle_journal_info_t before;
    ASSERT_STATUS(paddle_journal_get_info(&before), PADDLE_JOURNAL_OK, "info before reboot");
    ASSERT_EQ_U32(before.event_count, 4, "4 typed events before reboot");

    paddle_journal_test_simulate_reboot();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "reinit recovery");
    paddle_journal_info_t after;
    ASSERT_STATUS(paddle_journal_get_info(&after), PADDLE_JOURNAL_OK, "info after recovery");
    ASSERT_EQ_U32(after.event_count, before.event_count, "recovered typed event count");
    ASSERT_EQ_U32(after.next_sequence, before.next_sequence, "recovered typed next_sequence");
    ASSERT_TRUE(after.dirty == false, "recovered checkpoint clean");

    /* Recovery/validation: walk recovered frames and verify candidate CRC placeholder. */
    uint8_t *buf = paddle_journal_test_buffer();
    uint32_t pos = 0;
    uint32_t found = 0;
    while (pos + 4u <= after.used_bytes) {
        /* Skip checkpoint frames: "CP" magic */
        if (buf[pos] == (uint8_t)'C' && buf[pos + 1] == (uint8_t)'P') {
            pos += 12u;
            continue;
        }
        uint16_t rec_len = rd_u16_le_test(buf + pos);
        uint32_t frame_size = 2u + (uint32_t)rec_len + 2u;
        ASSERT_TRUE(pos + frame_size <= after.used_bytes, "frame within recovered bytes");
        if (rec_len == PADDLE_CE_V0_SIZE) {
            paddle_candidate_event_v0_t decoded;
            ASSERT_TRUE(paddle_candidate_event_v0_decode(&decoded, buf + pos + 2) == 0, "decode recovered candidate");
            ASSERT_TRUE(paddle_candidate_event_v0_verify_crc_placeholder(buf + pos + 2) == 1, "recovered candidate CRC placeholder verifies");
            ASSERT_EQ_U32(decoded.event_sequence, 1000u + found, "recovered sequence in order");
            found++;
        }
        pos += frame_size;
    }
    ASSERT_EQ_U32(found, 4, "found all typed candidate records");
}

static uint16_t crc16_placeholder_test(const uint8_t *data, size_t len) {
    /* Mirrors journal.c draft placeholder (TBD / NOT protocol-final). */
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; ++j) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void wr_u16_le_test(uint8_t *b, uint16_t v) { b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)(v >> 8); }

static void test_recovery_frame_ok_but_candidate_crc_invalid(void) {
    paddle_journal_test_reset_all();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "init");

    paddle_candidate_event_v0_t ev;
    fill_candidate_event(&ev, 77);
    ASSERT_STATUS(paddle_journal_append_candidate_event_v0(&ev), PADDLE_JOURNAL_OK, "append typed");
    ASSERT_STATUS(paddle_journal_checkpoint(), PADDLE_JOURNAL_OK, "checkpoint");

    /* Corrupt candidate payload but repair frame CRC so journal recovery accepts frame.
     * This validates that candidate-record CRC placeholder is checked independently. */
    uint8_t *buf = paddle_journal_test_buffer();
    uint16_t rec_len = rd_u16_le_test(buf);
    ASSERT_EQ_U32(rec_len, PADDLE_CE_V0_SIZE, "len 64");
    buf[2 + 10] ^= 0x01u; /* corrupt payload byte (inside candidate record) */
    uint16_t frame_crc = crc16_placeholder_test(buf + 2, rec_len);
    wr_u16_le_test(buf + 2 + rec_len, frame_crc);

    paddle_journal_test_simulate_reboot();
    ASSERT_STATUS(paddle_journal_init(), PADDLE_JOURNAL_OK, "recovery accepts frame with repaired frame CRC");

    paddle_journal_info_t info;
    ASSERT_STATUS(paddle_journal_get_info(&info), PADDLE_JOURNAL_OK, "info");
    ASSERT_EQ_U32(info.event_count, 1, "frame recovered");
    ASSERT_TRUE(paddle_candidate_event_v0_verify_crc_placeholder(buf + 2) == 0, "candidate CRC placeholder detects corruption");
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
    test_append_candidate_event_v0_typed();
    test_append_candidate_event_v0_validation();
    test_append_candidate_event_v0_recovery_and_validation();
    test_recovery_frame_ok_but_candidate_crc_invalid();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: journal draft tests (append-only, CRC/checkpoint TBD, recovery scan, overflow, never-overwrite-committed, candidate_event_v0 codec append path)\n");
    return 0;
}

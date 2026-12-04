/*
 * DRAFT/TBD — Host cc tests for flash-backed recorder/session persistence using mock QSPI.
 *
 * Scope (Phase 1 draft, NOT hardware-verified, NOT protocol-final):
 * - Exercises recorder -> session_file persistence on a mock QSPI NOR-like RAM buffer.
 * - Simulates write, reboot/recover, overflow, and never-overwrite-committed behavior.
 * - Uses existing mock_qspi_flash and session_file/recorder APIs only.
 *
 * DRAFT/TBD limitations:
 * - session_file currently writes via memcpy into a caller-provided buffer; it does not
 *   issue qspi_flash program/erase calls. Mock QSPI buffer is used as backing storage to
 *   model flash-resident bytes and reboot persistence; NOR program/erase semantics are
 *   enforced by mock_qspi_flash API tests, not by session_file writes.
 * - CRC/digest/checkpoint formats are placeholders (NOT protocol-final).
 * - Detector thresholds/windows and feature extraction are test-only placeholders.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/recorder/recorder.c \
 *     firmware/detector/ring_buffer.c \
 *     firmware/detector/candidate_detector.c \
 *     firmware/detector/feature_window.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     firmware/tests/mock_qspi_flash.c \
 *     firmware/tests/test_recorder_flash_persistence.c \
 *     -o /tmp/test_recorder_flash_persistence && /tmp/test_recorder_flash_persistence
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_header_v0.h"
#include "firmware/protocol/session_trailer_v0.h"
#include "firmware/recorder/recorder.h"
#include "firmware/storage/session_file.h"
#include "firmware/tests/mock_qspi_flash.h"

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

#define ASSERT_EQ_INT(got, want, msg) do { \
    int _g = (int)(got); int _w = (int)(want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s got=%d want=%d (%s:%d)\n", msg, _g, _w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_STATUS(got, want, msg) ASSERT_EQ_INT((int)(got), (int)(want), msg)

static paddle_imu_sample_t make_sample(uint32_t seq, uint32_t ts_us, int16_t accel_z_mg) {
    paddle_imu_sample_t s;
    memset(&s, 0, sizeof(s));
    s.seq = seq;
    s.timestamp_us = ts_us;
    s.accel_mg[2] = accel_z_mg; /* DRAFT/TBD: axis meaning depends on mount/profile */
    return s;
}

static void fill_draft_header(paddle_session_header_v0_t *hdr) {
    memset(hdr, 0, sizeof(*hdr));
    memcpy(hdr->header_magic, "PDSH", 4);
    hdr->header_version = 0; /* DRAFT/TBD */
    hdr->schema_version = 0; /* DRAFT/TBD */
    hdr->protocol_version = 0; /* DRAFT/TBD */
    memcpy(hdr->firmware_version, "draft-flash-0.1", 15);
    hdr->imu_accel_range_g = 16;
    hdr->imu_gyro_range_dps = 2000;
    hdr->imu_odr_hz = 200;
    hdr->accel_scale_q16 = 1u << 16; /* DRAFT/TBD */
    hdr->gyro_scale_q16 = 1u << 16;
    hdr->accel_rms_scale_q16 = 1u << 16;
    hdr->gyro_rms_scale_q16 = 1u << 16;
    hdr->jerk_scale_q16 = 1u << 16;
    hdr->attitude_delta_scale_q16 = 1u << 16;
    hdr->audio_env_scale_q8 = 256;
    hdr->audio_transient_scale_q8 = 256;
    hdr->audio_ringdown_scale_q8 = 256;
    hdr->audio_noise_scale_q8 = 256;
    memcpy(hdr->calibration_id, "cal-flash-draft1", 16);
    hdr->session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    memset(hdr->device_session_uuid, 0xEF, sizeof(hdr->device_session_uuid));
    hdr->record_size_bytes = PADDLE_CE_V0_SIZE;
}

static void fill_draft_trailer(paddle_session_trailer_v0_t *tr, uint32_t final_count,
                               uint32_t first_seq, uint32_t last_seq) {
    memset(tr, 0, sizeof(*tr));
    memcpy(tr->trailer_magic, "PDST", 4);
    tr->trailer_version = 0; /* DRAFT/TBD */
    tr->schema_version = 0; /* DRAFT/TBD */
    tr->session_status = 1; /* DRAFT/TBD: completed */
    memset(tr->device_session_uuid, 0xEF, sizeof(tr->device_session_uuid));
    tr->final_event_count = final_count;
    tr->first_event_seq = first_seq;
    tr->last_event_seq = last_seq;
    /* DRAFT/TBD: session_bytes/digest/checkpoint fields left as placeholders */
}

static bool configure_test_recorder(paddle_recorder_t *rec, paddle_session_file_t *sf) {
    if (!paddle_recorder_init(rec)) return false;
    paddle_recorder_set_output_meta(rec, 0 /* schema DRAFT/TBD */, 0 /* feature algo DRAFT/TBD */);
    paddle_recorder_set_session_file(rec, sf);

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1500; /* DRAFT/TBD test-only */
    cfg.gyro_threshold_mdps = 0;   /* DRAFT/TBD */
    cfg.min_samples_above = 1;     /* DRAFT/TBD */
    cfg.cooldown_samples = 2;      /* DRAFT/TBD */
    return paddle_recorder_configure_detector(rec, &cfg);
}

static bool feed_candidate_pair(paddle_recorder_t *rec, uint32_t base_seq, uint32_t base_ts_us) {
    /* DRAFT/TBD: simple above/below pattern producing two candidates with cooldown gaps. */
    paddle_imu_sample_t samples[] = {
        make_sample(base_seq + 0, base_ts_us + 0, 100),
        make_sample(base_seq + 1, base_ts_us + 20000, 2000),  /* candidate */
        make_sample(base_seq + 2, base_ts_us + 21000, 0),
        make_sample(base_seq + 3, base_ts_us + 22000, 0),
        make_sample(base_seq + 4, base_ts_us + 40000, 2500),  /* candidate */
    };
    /* NOTE DRAFT/TBD: current candidate_detector checks accel_z_mg > threshold_mg. */
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        if (paddle_recorder_feed_sample(rec, &samples[i]) != PADDLE_RECORDER_OK) return false;
    }
    return true;
}

/* Simulate reboot: flash bytes persist in mock buffer; session_file/recorder RAM state is lost. */
static bool simulate_reboot_recover_session(const uint8_t *flash_buf, uint32_t cap,
                                            paddle_session_file_t *sf_out) {
    if (paddle_session_file_init(sf_out, (uint8_t *)flash_buf, cap) != PADDLE_JOURNAL_OK) return false;
    return paddle_session_file_recover(sf_out) == PADDLE_JOURNAL_OK;
}

static void test_write_reboot_recover_with_mock_qspi(void) {
    /* DRAFT/TBD: mock QSPI flash provides NOR-like RAM storage; we use its buffer as
     * persistent backing for session_file. Reboot keeps buffer contents. */
    mock_qspi_flash_reset(16 * 1024, 4096);
    uint8_t *flash = mock_qspi_flash_buffer();
    uint32_t cap = mock_qspi_flash_capacity();
    ASSERT_TRUE(flash != NULL && cap >= 4096, "mock flash ready");

    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, flash, cap), PADDLE_JOURNAL_OK, "session_file init on mock flash");

    paddle_session_header_v0_t hdr;
    fill_draft_header(&hdr);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "write header");

    paddle_recorder_t rec;
    ASSERT_TRUE(configure_test_recorder(&rec, &sf), "configure recorder");
    ASSERT_TRUE(feed_candidate_pair(&rec, 1, 1000), "feed candidates");

    ASSERT_EQ_U32(rec.events_produced, 2, "produced 2 events before reboot");
    ASSERT_EQ_U32(rec.events_appended, 2, "appended 2 events before reboot");

    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "checkpoint before reboot");

    paddle_session_file_info_t before;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &before), PADDLE_JOURNAL_OK, "info before reboot");
    ASSERT_EQ_U32(before.event_count, 2, "event count before reboot");
    ASSERT_TRUE(before.header_written, "header written before reboot");
    ASSERT_TRUE(before.dirty == false, "clean after checkpoint");

    /* Simulate reboot: do not reset mock flash; reinit/recover session_file from same buffer. */
    paddle_session_file_t sf2;
    ASSERT_TRUE(simulate_reboot_recover_session(flash, cap, &sf2), "reboot/recover sf2");

    paddle_session_file_info_t after;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &after), PADDLE_JOURNAL_OK, "info after reboot");
    ASSERT_EQ_U32(after.event_count, before.event_count, "recovered event count");
    ASSERT_EQ_U32(after.write_pos, before.write_pos, "recovered write_pos");
    ASSERT_EQ_U32(after.committed_pos, before.committed_pos, "recovered committed_pos");
    ASSERT_TRUE(after.header_written, "recovered header");
    ASSERT_TRUE(after.recovered_from_torn_tail == false, "clean reboot has no torn tail");

    /* Read back header and events; verify CRC placeholder hooks (DRAFT/TBD). */
    uint32_t off = 0;
    paddle_session_header_v0_t hdr2;
    ASSERT_STATUS(paddle_session_file_read_header(&sf2, off, &hdr2, &off), PADDLE_JOURNAL_OK, "read header after reboot");
    ASSERT_TRUE(memcmp(hdr2.header_magic, "PDSH", 4) == 0, "header magic after reboot");

    for (uint32_t i = 0; i < after.event_count; ++i) {
        paddle_candidate_event_v0_t ev;
        ASSERT_STATUS(paddle_session_file_read_event(&sf2, off, &ev, &off), PADDLE_JOURNAL_OK, "read event after reboot");
        ASSERT_EQ_U32(ev.event_sequence, i, "recovered event sequence (DRAFT/TBD recorder policy)");
        uint8_t enc[PADDLE_CE_V0_SIZE];
        ASSERT_EQ_INT(paddle_candidate_event_v0_encode(enc, &ev), 0, "encode recovered event");
        ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(enc), 1, "recovered event CRC placeholder verifies");
    }

    /* Write trailer after reboot/recover, then recover again to confirm persistence. */
    paddle_session_trailer_v0_t tr;
    fill_draft_trailer(&tr, after.event_count, 0, after.event_count - 1);
    ASSERT_STATUS(paddle_session_file_write_trailer(&sf2, &tr), PADDLE_JOURNAL_OK, "write trailer after reboot");

    paddle_session_file_t sf3;
    ASSERT_TRUE(simulate_reboot_recover_session(flash, cap, &sf3), "reboot/recover sf3");
    paddle_session_file_info_t info3;
    ASSERT_STATUS(paddle_session_file_get_info(&sf3, &info3), PADDLE_JOURNAL_OK, "info after second reboot");
    ASSERT_TRUE(info3.trailer_written, "trailer persisted across reboot");
    ASSERT_EQ_U32(info3.event_count, 2, "event count stable across second reboot");
}

static void test_reboot_recover_discards_corrupt_uncommitted_tail(void) {
    /* DRAFT/TBD: power loss/torn write leaves corrupt uncommitted tail. Recovery must
     * restore last committed state and never trust corrupt tail. */
    mock_qspi_flash_reset(16 * 1024, 4096);
    uint8_t *flash = mock_qspi_flash_buffer();
    uint32_t cap = mock_qspi_flash_capacity();

    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, flash, cap), PADDLE_JOURNAL_OK, "init");
    paddle_session_header_v0_t hdr;
    fill_draft_header(&hdr);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "header");

    paddle_recorder_t rec;
    ASSERT_TRUE(configure_test_recorder(&rec, &sf), "configure recorder");
    ASSERT_TRUE(feed_candidate_pair(&rec, 10, 10000), "feed candidates");
    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "checkpoint committed");

    paddle_session_file_info_t committed;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &committed), PADDLE_JOURNAL_OK, "committed info");
    ASSERT_EQ_U32(committed.event_count, 2, "2 committed events");

    /* Append another event but do NOT checkpoint - uncommitted tail. */
    uint32_t produced_before_extra = rec.events_produced;
    paddle_imu_sample_t extra[] = {
        make_sample(20, 100000, 100),  /* cooldown */
        make_sample(21, 101000, 100),  /* cooldown -> idle */
        make_sample(22, 102000, 100),  /* below */
        make_sample(23, 120000, 2200), /* above threshold -> candidate (DRAFT/TBD) */
    };
    for (size_t i = 0; i < sizeof(extra) / sizeof(extra[0]); ++i) {
        ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &extra[i]), PADDLE_RECORDER_OK, "feed extra");
    }
    ASSERT_TRUE(rec.events_produced > produced_before_extra, "extra event produced");
    paddle_session_file_info_t dirty;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &dirty), PADDLE_JOURNAL_OK, "dirty info");
    ASSERT_TRUE(dirty.dirty, "dirty before reboot");
    ASSERT_TRUE(dirty.event_count > committed.event_count, "has uncommitted data");

    /* Corrupt an uncommitted byte in mock flash backing buffer (torn write simulation). */
    uint32_t corrupt_at = committed.write_pos + 2;
    ASSERT_TRUE(corrupt_at < dirty.write_pos, "corruption target inside uncommitted tail");
    flash[corrupt_at] ^= 0x01u;

    paddle_session_file_t sf2;
    ASSERT_TRUE(simulate_reboot_recover_session(flash, cap, &sf2), "reboot/recover sf2");
    paddle_session_file_info_t recovered;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &recovered), PADDLE_JOURNAL_OK, "recovered info");
    ASSERT_EQ_U32(recovered.event_count, committed.event_count, "recovered committed event count");
    ASSERT_TRUE(recovered.recovered_from_torn_tail, "torn tail flagged");
    ASSERT_TRUE(recovered.dirty == false, "recovered to committed boundary");
}

static void test_overflow_stops_safely_on_mock_qspi(void) {
    /* DRAFT/TBD: when session_file buffer (mock QSPI-backed) is full, appends must fail
     * with ERR_FULL/overflow flag and never corrupt previously committed records. */
    mock_qspi_flash_reset(4096, 4096);
    uint8_t *flash = mock_qspi_flash_buffer();
    uint32_t cap = 1024; /* use small prefix of mock flash to force overflow quickly */
    ASSERT_TRUE(mock_qspi_flash_capacity() >= cap, "mock cap");

    /* Erased NOR state is 0xFF; session_file treats 0xFFFF as end-of-data. */
    memset(flash, 0xFF, cap);
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, flash, cap), PADDLE_JOURNAL_OK, "init small flash-backed session");

    paddle_session_header_v0_t hdr;
    fill_draft_header(&hdr);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "header");

    paddle_recorder_t rec;
    ASSERT_TRUE(configure_test_recorder(&rec, &sf), "configure recorder");

    uint32_t seq = 1;
    uint32_t ts = 1000;
    paddle_journal_status_t last = PADDLE_JOURNAL_OK;
    int candidates_fed = 0;
    for (int i = 0; i < 200; ++i) {
        /* Feed a pattern that can produce a candidate event. */
        paddle_imu_sample_t below = make_sample(seq++, ts, 100);
        paddle_imu_sample_t above = make_sample(seq++, ts + 1000, 2000);
        paddle_imu_sample_t below2 = make_sample(seq++, ts + 2000, 0);
        ts += 10000;
        ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &below), PADDLE_RECORDER_OK, "feed below");
        paddle_recorder_status_t rs = paddle_recorder_feed_sample(&rec, &above);
        if (rs == PADDLE_RECORDER_ERR_SINK) {
            last = PADDLE_JOURNAL_ERR_FULL;
            candidates_fed++;
            break;
        }
        ASSERT_EQ_INT(rs, PADDLE_RECORDER_OK, "feed above ok or sink err");
        if (rec.events_produced > (uint32_t)candidates_fed) candidates_fed = (int)rec.events_produced;
        ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &below2), PADDLE_RECORDER_OK, "feed below2");
    }

    paddle_session_file_info_t info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info after overflow attempts");
    /* Overflow may surface as recorder sink error and/or session_file overflowed flag. */
    ASSERT_TRUE(info.overflowed == true || last == PADDLE_JOURNAL_ERR_FULL || rec.events_appended < rec.events_produced,
                "overflow signaled (flag or sink error)");
    ASSERT_TRUE(info.event_count == rec.events_appended, "session count matches appended");

    /* Verify recovery still works and does not report corruption beyond expected state. */
    paddle_session_file_t sf2;
    ASSERT_STATUS(paddle_session_file_init(&sf2, flash, cap), PADDLE_JOURNAL_OK, "reinit for recover");
    ASSERT_STATUS(paddle_session_file_recover(&sf2), PADDLE_JOURNAL_OK, "recover after overflow");
    paddle_session_file_info_t info2;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &info2), PADDLE_JOURNAL_OK, "info2");
    ASSERT_EQ_U32(info2.event_count, info.event_count, "recovered count matches pre-reboot count");
}

static void test_never_overwrite_committed_on_mock_qspi(void) {
    /* DRAFT/TBD: committed bytes in mock QSPI-backed session buffer must never be
     * overwritten by later appends/checkpoints. */
    mock_qspi_flash_reset(16 * 1024, 4096);
    uint8_t *flash = mock_qspi_flash_buffer();
    uint32_t cap = mock_qspi_flash_capacity();

    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, flash, cap), PADDLE_JOURNAL_OK, "init");
    paddle_session_header_v0_t hdr;
    fill_draft_header(&hdr);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "header");

    paddle_recorder_t rec;
    ASSERT_TRUE(configure_test_recorder(&rec, &sf), "configure recorder");
    ASSERT_TRUE(feed_candidate_pair(&rec, 1, 1000), "feed candidates");
    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "checkpoint");

    paddle_session_file_info_t committed;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &committed), PADDLE_JOURNAL_OK, "committed info");
    uint32_t committed_pos = committed.committed_pos;
    ASSERT_TRUE(committed_pos > 0, "has committed bytes");
    ASSERT_TRUE(committed_pos <= cap, "committed within cap");

    uint8_t snapshot[4096];
    ASSERT_TRUE(committed_pos <= sizeof(snapshot), "snapshot fits");
    memcpy(snapshot, flash, committed_pos);

    /* Append more events and checkpoint repeatedly; committed prefix must remain identical. */
    for (int round = 0; round < 3; ++round) {
        paddle_recorder_t rec2;
        /* Continue appending on same session_file; reconfigure a fresh recorder pointing to it. */
        ASSERT_TRUE(configure_test_recorder(&rec2, &sf), "configure recorder round");
        /* Adjust sequences to avoid confusion in debug; recorder sequence is local. */
        ASSERT_TRUE(feed_candidate_pair(&rec2, (uint32_t)(100 + round * 10), (uint32_t)(100000 + round * 50000)), "feed round");
        ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "checkpoint round");
        ASSERT_TRUE(memcmp(snapshot, flash, committed_pos) == 0, "committed bytes never overwritten");
    }

    paddle_session_file_info_t after;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &after), PADDLE_JOURNAL_OK, "after info");
    ASSERT_TRUE(after.committed_pos >= committed_pos, "committed pos monotonic");
    ASSERT_TRUE(after.event_count >= committed.event_count, "event count monotonic");
}


int main(void) {
    printf("DRAFT/TBD: test_recorder_flash_persistence (mock QSPI flash-backed recorder/session persistence)\n");

    test_write_reboot_recover_with_mock_qspi();
    test_reboot_recover_discards_corrupt_uncommitted_tail();
    test_overflow_stops_safely_on_mock_qspi();
    test_never_overwrite_committed_on_mock_qspi();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: recorder flash-backed persistence draft tests (write, reboot/recover, overflow, never-overwrite-committed; mock QSPI; DRAFT/TBD)\n");
    return 0;
}

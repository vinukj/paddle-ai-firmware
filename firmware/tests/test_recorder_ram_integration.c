/*
 * DRAFT/TBD — End-to-end host cc integration test for the draft Phase 1 RAM recorder path.
 *
 * Covers (all DRAFT/TBD, NOT hardware-verified):
 * - initialize session_file in a RAM buffer
 * - write draft session header
 * - configure recorder with test-only TBD thresholds
 * - feed synthetic IMU samples to trigger candidates
 * - append events through recorder->session_file (recorder sink)
 * - write checkpoint and trailer
 * - recover/reads back and verify CRC placeholders and counts
 *
 * Compile/run from repo root (example):
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/recorder/recorder.c \
 *     firmware/detector/ring_buffer.c \
 *     firmware/detector/candidate_detector.c \
 *     firmware/detector/feature_window.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     firmware/tests/test_recorder_ram_integration.c \
 *     -o /tmp/test_recorder_ram_integration && /tmp/test_recorder_ram_integration
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_header_v0.h"
#include "firmware/protocol/session_trailer_v0.h"
#include "firmware/recorder/recorder.h"
#include "firmware/storage/session_file.h"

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

static void fill_draft_header(paddle_session_header_v0_t *hdr) {
    memset(hdr, 0, sizeof(*hdr));
    memcpy(hdr->header_magic, "PDSH", 4);
    hdr->header_version = 0; /* DRAFT/TBD */
    hdr->schema_version = 0; /* DRAFT/TBD */
    hdr->protocol_version = 0; /* DRAFT/TBD */
    memcpy(hdr->firmware_version, "draft-ram-0.0.1", 15);
    hdr->feature_algo_version = 0; /* DRAFT/TBD */
    hdr->sensor_profile_id = 0; /* DRAFT/TBD */
    hdr->imu_accel_range_g = 16;
    hdr->imu_gyro_range_dps = 2000;
    hdr->imu_odr_hz = 200;
    hdr->accel_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    hdr->gyro_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    hdr->accel_rms_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    hdr->gyro_rms_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    hdr->jerk_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    hdr->attitude_delta_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    hdr->audio_env_scale_q8 = 256; /* DRAFT/TBD placeholder */
    hdr->audio_transient_scale_q8 = 256; /* DRAFT/TBD placeholder */
    hdr->audio_ringdown_scale_q8 = 256; /* DRAFT/TBD placeholder */
    hdr->audio_noise_scale_q8 = 256; /* DRAFT/TBD placeholder */
    hdr->axis_map_id = 0; /* DRAFT/TBD */
    memcpy(hdr->calibration_id, "cal-ram-draft-01", 16);
    hdr->sport_selected = 0; /* DRAFT/TBD */
    hdr->session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    memset(hdr->device_session_uuid, 0xCD, sizeof(hdr->device_session_uuid));
    hdr->event_count = 0; /* DRAFT/TBD: will be set/updated by consumer policy */
    hdr->record_size_bytes = PADDLE_CE_V0_SIZE;
    hdr->supported_flags_mask = 0; /* DRAFT/TBD */
    hdr->session_status = 0; /* DRAFT/TBD */
}

static void fill_draft_trailer(paddle_session_trailer_v0_t *tr, uint32_t final_count,
                               uint32_t first_seq, uint32_t last_seq) {
    memset(tr, 0, sizeof(*tr));
    memcpy(tr->trailer_magic, "PDST", 4);
    tr->trailer_version = 0; /* DRAFT/TBD */
    tr->schema_version = 0; /* DRAFT/TBD */
    tr->session_status = 1; /* DRAFT/TBD: completed */
    memset(tr->device_session_uuid, 0xCD, sizeof(tr->device_session_uuid));
    tr->final_event_count = final_count;
    tr->first_event_seq = first_seq;
    tr->last_event_seq = last_seq;
    tr->session_bytes = 0; /* DRAFT/TBD */
    tr->session_crc32_placeholder = 0; /* DRAFT/TBD digest placeholder */
    tr->checkpoint_index = 0; /* DRAFT/TBD */
    tr->checkpoint_offset = 0; /* DRAFT/TBD */
    tr->flags = 0; /* DRAFT/TBD */
}

static paddle_imu_sample_t make_sample(uint32_t seq, uint32_t ts_us, int16_t accel_z_mg) {
    paddle_imu_sample_t s;
    memset(&s, 0, sizeof(s));
    s.seq = seq;
    s.timestamp_us = ts_us;
    s.accel_mg[0] = 0;
    s.accel_mg[1] = 0;
    s.accel_mg[2] = accel_z_mg; /* DRAFT/TBD axis meaning depends on mount/profile */
    s.gyro_mdps[0] = 0;
    s.gyro_mdps[1] = 0;
    s.gyro_mdps[2] = 0;
    return s;
}

static void test_ram_recorder_sessionfile_e2e(void) {
    /* 1) Initialize session_file in RAM buffer (DRAFT/TBD).
     * 0xFF fill simulates erased flash tail so recovery treats post-trailer
     * bytes as clean end-of-data (DRAFT/TBD behavior). */
    uint8_t ram_buf[16384];
    memset(ram_buf, 0xFF, sizeof(ram_buf));

    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, ram_buf, (uint32_t)sizeof(ram_buf)),
                  PADDLE_JOURNAL_OK, "session_file init in RAM buffer");

    /* 2) Write draft session header (DRAFT/TBD). */
    paddle_session_header_v0_t hdr;
    fill_draft_header(&hdr);
    ASSERT_EQ_INT(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "write draft session header");
    {
        /* Verify header CRC placeholder hook via encoded buffer check (DRAFT/TBD). */
        uint8_t hdr_enc[PADDLE_SH_V0_SIZE];
        ASSERT_EQ_INT(paddle_session_header_v0_encode(hdr_enc, &hdr), 0, "encode header for CRC hook check");
        ASSERT_EQ_INT(paddle_session_header_v0_verify_crc_placeholder(hdr_enc), 1,
                      "header CRC placeholder verifies (DRAFT/TBD)");
    }

    /* 3) Configure recorder with test-only TBD thresholds and attach RAM session_file sink. */
    paddle_recorder_t rec;
    ASSERT_TRUE(paddle_recorder_init(&rec), "recorder init");
    paddle_recorder_set_output_meta(&rec, 0 /* schema_version DRAFT/TBD */, 0 /* feature_algo_version DRAFT/TBD */);
    paddle_recorder_set_session_file(&rec, &sf);

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1500; /* TBD test-only placeholder */
    cfg.gyro_threshold_mdps = 0;   /* TBD test-only placeholder */
    cfg.min_samples_above = 1;     /* TBD test-only placeholder */
    cfg.cooldown_samples = 2;      /* TBD test-only placeholder */
    ASSERT_TRUE(paddle_recorder_configure_detector(&rec, &cfg), "recorder configured with TBD thresholds");

    /* 4) Feed synthetic IMU samples to trigger candidates; events appended via recorder->session_file. */
    /* Pattern: below, above -> event0; below x2 (cooldown) then above -> event1 (example). */
    paddle_imu_sample_t s1 = make_sample(1, 1000, 100);      /* below threshold */
    paddle_imu_sample_t s2 = make_sample(2, 20000, 2000);    /* above -> candidate */
    paddle_imu_sample_t s3 = make_sample(3, 21000, 0);       /* below */
    paddle_imu_sample_t s4 = make_sample(4, 22000, 0);       /* below (cooldown aid) */
    paddle_imu_sample_t s5 = make_sample(5, 40000, -2500);   /* above -> candidate (abs not used; detector uses accel_z_mg threshold in this draft impl?) */

    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s1), PADDLE_RECORDER_OK, "feed s1 ok");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s2), PADDLE_RECORDER_OK, "feed s2 ok");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s3), PADDLE_RECORDER_OK, "feed s3 ok");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s4), PADDLE_RECORDER_OK, "feed s4 ok");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s5), PADDLE_RECORDER_OK, "feed s5 ok");

    ASSERT_EQ_U32(rec.events_produced, 2, "recorder produced 2 draft events (TBD flow)");
    ASSERT_EQ_U32(rec.events_appended, 2, "recorder appended 2 events into session_file");
    ASSERT_TRUE(rec.has_last_event, "recorder has last event");
    /* Verify last event CRC placeholder via encode hook (DRAFT/TBD). */
    {
        uint8_t ev_enc[PADDLE_CE_V0_SIZE];
        ASSERT_EQ_INT(paddle_candidate_event_v0_encode(ev_enc, &rec.last_event), 0, "encode last event");
        ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(ev_enc), 1,
                      "last event CRC placeholder verifies (DRAFT/TBD)");
    }

    /* Also verify session_file info before checkpoint/trailer. */
    paddle_session_file_info_t info_mid;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info_mid), PADDLE_JOURNAL_OK, "get info mid");
    ASSERT_EQ_U32(info_mid.event_count, 2, "session_file event_count is 2 before checkpoint/trailer");
    ASSERT_TRUE(info_mid.header_written == true, "header written before checkpoint/trailer");

    /* 5) Write checkpoint and trailer (DRAFT/TBD). */
    ASSERT_EQ_INT(paddle_session_file_checkpoint(&sf, 0 /* flags DRAFT/TBD */), PADDLE_JOURNAL_OK, "write checkpoint");
    paddle_session_trailer_v0_t tr;
    /* Use recovered counts after potential sequencing; for this flow we expect 2 events, seqs 0,1 (recorder assigns) */
    fill_draft_trailer(&tr, info_mid.event_count, 0, (info_mid.event_count > 0) ? (info_mid.event_count - 1) : 0);
    ASSERT_EQ_INT(paddle_session_file_write_trailer(&sf, &tr), PADDLE_JOURNAL_OK, "write draft trailer");
    {
        uint8_t tr_enc[PADDLE_ST_V0_SIZE];
        ASSERT_EQ_INT(paddle_session_trailer_v0_encode(tr_enc, &tr), 0, "encode trailer");
        ASSERT_EQ_INT(paddle_session_trailer_v0_verify_crc16_placeholder(tr_enc), 1,
                      "trailer CRC16 placeholder verifies (DRAFT/TBD)");
    }

    /* 6) Recover/reads back from the same RAM buffer and verify CRC placeholders and counts. */
    paddle_session_file_t sf2;
    ASSERT_EQ_INT(paddle_session_file_init(&sf2, ram_buf, (uint32_t)sizeof(ram_buf)), PADDLE_JOURNAL_OK,
                  "init sf2 over same RAM buffer");
    ASSERT_EQ_INT(paddle_session_file_recover(&sf2), PADDLE_JOURNAL_OK, "recover sf2 from RAM buffer");

    paddle_session_file_info_t info2;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf2, &info2), PADDLE_JOURNAL_OK, "get info2");
    ASSERT_EQ_U32(info2.event_count, 2, "recovered event_count is 2");
    ASSERT_TRUE(info2.header_written == true, "recovered header_written true");
    ASSERT_TRUE(info2.trailer_written == true, "recovered trailer_written true");
    ASSERT_TRUE(info2.overflowed == false, "no overflow");
    ASSERT_TRUE(info2.recovered_from_torn_tail == false, "no torn tail in clean run");

    /* Read back header */
    uint32_t off = 0;
    paddle_session_header_v0_t hdr2;
    ASSERT_EQ_INT(paddle_session_file_read_header(&sf2, off, &hdr2, &off), PADDLE_JOURNAL_OK, "read back header");
    ASSERT_TRUE(memcmp(hdr2.header_magic, "PDSH", 4) == 0, "header magic matches");

    /* Read back events and verify CRC placeholder hooks */
    for (uint32_t i = 0; i < info2.event_count; ++i) {
        paddle_candidate_event_v0_t ev2;
        ASSERT_EQ_INT(paddle_session_file_read_event(&sf2, off, &ev2, &off), PADDLE_JOURNAL_OK, "read back event");
        ASSERT_EQ_U32(ev2.event_sequence, i, "event sequence matches recorder order (DRAFT/TBD)");
        uint8_t ev2_enc[PADDLE_CE_V0_SIZE];
        ASSERT_EQ_INT(paddle_candidate_event_v0_encode(ev2_enc, &ev2), 0, "re-encode event for CRC check");
        ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(ev2_enc), 1,
                      "read-back event CRC placeholder verifies (DRAFT/TBD)");
        ASSERT_TRUE((ev2.quality_flags & PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER) == 0,
                    "real extraction: no placeholder quality flag");
        ASSERT_TRUE(ev2.peak_accel_xyz[2] != 0 || ev2.accel_rms_xyz[2] != 0,
                    "real extraction: accel z features populated");
    }

    /* Read back trailer and verify CRC16 placeholder hook */
    paddle_session_trailer_v0_t tr2;
    ASSERT_EQ_INT(paddle_session_file_read_trailer(&sf2, off, &tr2, &off), PADDLE_JOURNAL_OK, "read back trailer");
    ASSERT_TRUE(memcmp(tr2.trailer_magic, "PDST", 4) == 0, "trailer magic matches");
    ASSERT_EQ_U32(tr2.final_event_count, 2, "trailer final_event_count matches");
    {
        uint8_t tr2_enc[PADDLE_ST_V0_SIZE];
        ASSERT_EQ_INT(paddle_session_trailer_v0_encode(tr2_enc, &tr2), 0, "re-encode trailer");
        ASSERT_EQ_INT(paddle_session_trailer_v0_verify_crc16_placeholder(tr2_enc), 1,
                      "read-back trailer CRC16 placeholder verifies (DRAFT/TBD)");
    }
}

int main(void) {
    printf("DRAFT/TBD: test_recorder_ram_integration (Phase 1 RAM recorder + session_file E2E)\n");
    test_ram_recorder_sessionfile_e2e();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: recorder RAM integration E2E (session header + recorder events + checkpoint/trailer + recover/readback, CRC placeholders + counts verified; DRAFT/TBD)\n");
    return 0;
}

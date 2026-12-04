/*
 * DRAFT / TBD — Host cc tests for Phase 1 session recorder manager.
 *
 * Covers session lifecycle over existing draft APIs:
 * - start session (writes session_header_v0 frame)
 * - feed IMU samples (recorder pipeline -> candidate_event_v0 append)
 * - periodic/explicit checkpoint
 * - stop/finalize (writes session_trailer_v0 frame)
 * - recover state from buffer after simulated reboot
 *
 * DRAFT/TBD: thresholds, feature extraction, CRC/digest, checkpoint semantics are
 * placeholders and NOT protocol-final. No hardware/SDK dependencies.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/recorder/session_recorder_manager.c \
 *     firmware/recorder/recorder.c \
 *     firmware/detector/ring_buffer.c \
 *     firmware/detector/candidate_detector.c \
 *     firmware/detector/feature_window.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     firmware/tests/test_session_recorder_manager.c \
 *     -o /tmp/test_session_recorder_manager && /tmp/test_session_recorder_manager
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/recorder/session_recorder_manager.h"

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

static paddle_imu_sample_t make_sample(uint32_t seq, uint32_t ts_us, int16_t accel_z_mg) {
    paddle_imu_sample_t s;
    memset(&s, 0, sizeof(s));
    s.seq = seq;
    s.timestamp_us = ts_us;
    s.accel_mg[2] = accel_z_mg; /* DRAFT/TBD: axis meaning depends on mount/profile */
    return s;
}

static void fill_draft_config(paddle_session_recorder_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    memcpy(cfg->header.header_magic, "PDSH", 4);
    cfg->header.header_version = 0; /* DRAFT/TBD */
    cfg->header.schema_version = 0;
    cfg->header.protocol_version = 0;
    memcpy(cfg->header.firmware_version, "draft-mgr-0.0.1", 15);
    cfg->header.imu_accel_range_g = 16;
    cfg->header.imu_gyro_range_dps = 2000;
    cfg->header.imu_odr_hz = 200;
    cfg->header.accel_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    cfg->header.gyro_scale_q16 = 1u << 16;
    cfg->header.accel_rms_scale_q16 = 1u << 16;
    cfg->header.gyro_rms_scale_q16 = 1u << 16;
    cfg->header.jerk_scale_q16 = 1u << 16;
    cfg->header.attitude_delta_scale_q16 = 1u << 16;
    cfg->header.audio_env_scale_q8 = 256;
    cfg->header.audio_transient_scale_q8 = 256;
    cfg->header.audio_ringdown_scale_q8 = 256;
    cfg->header.audio_noise_scale_q8 = 256;
    memcpy(cfg->header.calibration_id, "cal-mgr-draft-01", 16);
    cfg->header.session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    memset(cfg->header.device_session_uuid, 0xA5, sizeof(cfg->header.device_session_uuid));
    cfg->header.record_size_bytes = PADDLE_CE_V0_SIZE;

    memcpy(cfg->trailer.trailer_magic, "PDST", 4);
    cfg->trailer.trailer_version = 0; /* DRAFT/TBD */
    cfg->trailer.schema_version = 0;
    cfg->trailer.session_status = 1; /* DRAFT/TBD: completed */
    cfg->checkpoint_interval_samples = 0; /* disabled by default */
    cfg->checkpoint_flags = 0;
}

static void configure_tbd_detector(paddle_session_recorder_manager_t *mgr) {
    paddle_candidate_detector_config_t det;
    memset(&det, 0, sizeof(det));
    det.accel_threshold_mg = 1500; /* DRAFT/TBD: test-only, not bench-validated */
    det.gyro_threshold_mdps = 0;   /* DRAFT/TBD */
    det.min_samples_above = 1;     /* DRAFT/TBD */
    det.cooldown_samples = 2;      /* DRAFT/TBD */
    ASSERT_EQ_INT(paddle_session_recorder_manager_configure_detector(mgr, &det),
                  PADDLE_SESSION_RECORDER_OK, "configure detector");
}

static void test_init_attach_invalid(void) {
    ASSERT_TRUE(!paddle_session_recorder_manager_init(NULL), "NULL init rejected");

    paddle_session_recorder_manager_t mgr;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr), "init ok");
    ASSERT_EQ_INT(mgr.state, PADDLE_SESSION_RECORDER_IDLE, "idle state");
    ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr),
                  PADDLE_SESSION_RECORDER_ERR_INVALID, "start without sf fails");

    uint8_t buf[256];
    memset(buf, 0xFF, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(NULL, &sf),
                  PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED, "attach NULL mgr");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, NULL),
                  PADDLE_SESSION_RECORDER_ERR_INVALID, "attach NULL sf");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, &sf),
                  PADDLE_SESSION_RECORDER_OK, "attach ok");
}

static void test_start_writes_header_and_feed_appends_events(void) {
    uint8_t buf[8192];
    memset(buf, 0xFF, sizeof(buf)); /* DRAFT/TBD: erased-tail marker behavior */
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf init");

    paddle_session_recorder_manager_t mgr;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr), "mgr init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, &sf),
                  PADDLE_SESSION_RECORDER_OK, "attach");

    paddle_session_recorder_config_t cfg;
    fill_draft_config(&cfg);
    ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg),
                  PADDLE_SESSION_RECORDER_OK, "set config");
    configure_tbd_detector(&mgr);

    ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr), PADDLE_SESSION_RECORDER_OK, "start");
    ASSERT_EQ_INT(mgr.state, PADDLE_SESSION_RECORDER_RECORDING, "recording");

    paddle_session_file_info_t info;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info");
    ASSERT_TRUE(info.header_written, "header written");

    /* Feed pattern produces 2 candidates (DRAFT/TBD detector behavior). */
    paddle_imu_sample_t samples[] = {
        make_sample(1, 1000, 100),
        make_sample(2, 20000, 2000),  /* candidate */
        make_sample(3, 21000, 0),
        make_sample(4, 22000, 0),
        make_sample(5, 40000, 2500),  /* candidate */
    };
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &samples[i]),
                      PADDLE_SESSION_RECORDER_OK, "feed");
    }

    ASSERT_EQ_U32(mgr.samples_fed, 5, "samples fed");
    ASSERT_EQ_U32(mgr.recorder.events_produced, 2, "events produced");
    ASSERT_EQ_U32(mgr.recorder.events_appended, 2, "events appended");
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info2");
    ASSERT_EQ_U32(info.event_count, 2, "sf event count");

    /* Read back header and events (draft CRC placeholder verification via codecs). */
    uint32_t off = 0;
    paddle_session_header_v0_t hdr;
    ASSERT_EQ_INT(paddle_session_file_read_header(&sf, off, &hdr, &off), PADDLE_JOURNAL_OK, "read header");
    ASSERT_TRUE(memcmp(hdr.header_magic, "PDSH", 4) == 0, "header magic");
    for (uint32_t i = 0; i < 2; ++i) {
        paddle_candidate_event_v0_t ev;
        ASSERT_EQ_INT(paddle_session_file_read_event(&sf, off, &ev, &off), PADDLE_JOURNAL_OK, "read event");
        ASSERT_EQ_U32(ev.event_sequence, i, "event seq");
        uint8_t enc[PADDLE_CE_V0_SIZE];
        ASSERT_EQ_INT(paddle_candidate_event_v0_encode(enc, &ev), 0, "encode event");
        ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(enc), 1, "event CRC placeholder");
    }
}

static void test_periodic_checkpoint_and_stop_finalize(void) {
    uint8_t buf[16384];
    memset(buf, 0xFF, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf init");

    paddle_session_recorder_manager_t mgr;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr), "mgr init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, &sf), PADDLE_SESSION_RECORDER_OK, "attach");

    paddle_session_recorder_config_t cfg;
    fill_draft_config(&cfg);
    cfg.checkpoint_interval_samples = 3; /* DRAFT/TBD: periodic checkpoint every 3 fed samples */
    cfg.checkpoint_flags = 0;
    ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg), PADDLE_SESSION_RECORDER_OK, "set cfg");
    configure_tbd_detector(&mgr);
    ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr), PADDLE_SESSION_RECORDER_OK, "start");

    paddle_imu_sample_t samples[] = {
        make_sample(1, 1000, 100),
        make_sample(2, 2000, 100),
        make_sample(3, 3000, 100),  /* triggers checkpoint */
        make_sample(4, 4000, 2000), /* candidate */
        make_sample(5, 5000, 0),
        make_sample(6, 6000, 0),    /* triggers checkpoint */
    };
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &samples[i]),
                      PADDLE_SESSION_RECORDER_OK, "feed");
    }

    ASSERT_TRUE(mgr.checkpoints_written >= 2, "periodic checkpoints written");
    ASSERT_EQ_INT(paddle_session_recorder_manager_stop(&mgr), PADDLE_SESSION_RECORDER_OK, "stop");
    ASSERT_EQ_INT(mgr.state, PADDLE_SESSION_RECORDER_STOPPED, "stopped");
    ASSERT_TRUE(mgr.trailer_written, "trailer written");

    paddle_session_file_info_t info;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info");
    ASSERT_TRUE(info.trailer_written, "sf trailer written");
    ASSERT_TRUE(info.header_written, "sf header written");

    /* Read trailer and verify CRC16 placeholder (DRAFT/TBD). */
    uint32_t off = 0;
    paddle_session_header_v0_t hdr;
    ASSERT_EQ_INT(paddle_session_file_read_header(&sf, off, &hdr, &off), PADDLE_JOURNAL_OK, "read hdr");
    (void)hdr;
    /* scan to trailer */
    paddle_session_trailer_v0_t tr;
    ASSERT_EQ_INT(paddle_session_file_read_trailer(&sf, 0, &tr, NULL), PADDLE_JOURNAL_OK, "read trailer");
    ASSERT_TRUE(memcmp(tr.trailer_magic, "PDST", 4) == 0, "trailer magic");
    ASSERT_EQ_U32(tr.final_event_count, info.event_count, "trailer event count");
    uint8_t tr_enc[PADDLE_ST_V0_SIZE];
    ASSERT_EQ_INT(paddle_session_trailer_v0_encode(tr_enc, &tr), 0, "encode trailer");
    ASSERT_EQ_INT(paddle_session_trailer_v0_verify_crc16_placeholder(tr_enc), 1, "trailer CRC placeholder");
}

static void test_recover_state_after_reboot(void) {
    uint8_t buf[16384];
    memset(buf, 0xFF, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf init");

    paddle_session_recorder_manager_t mgr;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr), "mgr init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, &sf), PADDLE_SESSION_RECORDER_OK, "attach");
    paddle_session_recorder_config_t cfg;
    fill_draft_config(&cfg);
    ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg), PADDLE_SESSION_RECORDER_OK, "cfg");
    configure_tbd_detector(&mgr);
    ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr), PADDLE_SESSION_RECORDER_OK, "start");

    /* Produce 2 events and checkpoint. */
    paddle_imu_sample_t seq[] = {
        make_sample(1, 1000, 100),
        make_sample(2, 20000, 2000),
        make_sample(3, 21000, 0),
        make_sample(4, 22000, 0),
        make_sample(5, 40000, 2500),
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); ++i) {
        ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &seq[i]),
                      PADDLE_SESSION_RECORDER_OK, "feed");
    }
    ASSERT_EQ_INT(paddle_session_recorder_manager_checkpoint(&mgr), PADDLE_SESSION_RECORDER_OK, "checkpoint");
    paddle_session_file_info_t before;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &before), PADDLE_JOURNAL_OK, "info before");
    ASSERT_EQ_U32(before.event_count, 2, "2 events before reboot");

    /* Simulated reboot: new session_file + manager over same buffer. */
    paddle_session_file_t sf2;
    ASSERT_EQ_INT(paddle_session_file_init(&sf2, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf2 init");
    paddle_session_recorder_manager_t mgr2;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr2), "mgr2 init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr2, &sf2), PADDLE_SESSION_RECORDER_OK, "attach2");
    ASSERT_EQ_INT(paddle_session_recorder_manager_recover(&mgr2), PADDLE_SESSION_RECORDER_OK, "recover");
    ASSERT_EQ_INT(mgr2.state, PADDLE_SESSION_RECORDER_RECOVERED, "recovered state");
    ASSERT_EQ_U32(mgr2.recorder.events_appended, 2, "recovered appended count");
    ASSERT_EQ_U32(mgr2.recorder.next_event_sequence, before.next_sequence, "recovered next seq");

    /* Reconfigure detector (DRAFT/TBD: not persisted) and continue recording. */
    paddle_session_recorder_config_t cfg2;
    fill_draft_config(&cfg2);
    ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr2, &cfg2), PADDLE_SESSION_RECORDER_OK, "cfg2");
    configure_tbd_detector(&mgr2);

    paddle_imu_sample_t more[] = {
        make_sample(6, 50000, 0),
        make_sample(7, 51000, 0),
        make_sample(8, 70000, 3000), /* candidate */
    };
    for (size_t i = 0; i < sizeof(more) / sizeof(more[0]); ++i) {
        ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr2, &more[i]),
                      PADDLE_SESSION_RECORDER_OK, "feed after recover");
    }

    ASSERT_EQ_INT(paddle_session_recorder_manager_stop(&mgr2), PADDLE_SESSION_RECORDER_OK, "stop after recover");
    ASSERT_EQ_INT(mgr2.state, PADDLE_SESSION_RECORDER_STOPPED, "stopped after recover");

    /* Recover finalized session and verify trailer/counts. */
    paddle_session_file_t sf3;
    ASSERT_EQ_INT(paddle_session_file_init(&sf3, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf3 init");
    paddle_session_recorder_manager_t mgr3;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr3), "mgr3 init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr3, &sf3), PADDLE_SESSION_RECORDER_OK, "attach3");
    ASSERT_EQ_INT(paddle_session_recorder_manager_recover(&mgr3), PADDLE_SESSION_RECORDER_OK, "recover3");
    ASSERT_EQ_INT(mgr3.state, PADDLE_SESSION_RECORDER_STOPPED, "recovered finalized state");
    paddle_session_file_info_t info3;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf3, &info3), PADDLE_JOURNAL_OK, "info3");
    ASSERT_TRUE(info3.trailer_written, "trailer present");
    ASSERT_TRUE(info3.event_count >= 3, "events include post-recovery event");

    paddle_session_trailer_v0_t tr;
    ASSERT_EQ_INT(paddle_session_file_read_trailer(&sf3, 0, &tr, NULL), PADDLE_JOURNAL_OK, "read trailer");
    ASSERT_EQ_U32(tr.final_event_count, info3.event_count, "trailer count matches");
}

static void test_stop_without_start_and_double_start(void) {
    uint8_t buf[4096];
    memset(buf, 0xFF, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf init");
    paddle_session_recorder_manager_t mgr;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr), "init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, &sf), PADDLE_SESSION_RECORDER_OK, "attach");

    ASSERT_EQ_INT(paddle_session_recorder_manager_stop(&mgr), PADDLE_SESSION_RECORDER_ERR_STATE, "stop before start");

    paddle_session_recorder_config_t cfg;
    fill_draft_config(&cfg);
    ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg), PADDLE_SESSION_RECORDER_OK, "cfg");
    configure_tbd_detector(&mgr);
    ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr), PADDLE_SESSION_RECORDER_OK, "start");
    ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr), PADDLE_SESSION_RECORDER_ERR_STATE, "double start rejected");
}

int main(void) {
    printf("DRAFT/TBD: test_session_recorder_manager (Phase 1 session recorder manager)\n");

    test_init_attach_invalid();
    test_start_writes_header_and_feed_appends_events();
    test_periodic_checkpoint_and_stop_finalize();
    test_recover_state_after_reboot();
    test_stop_without_start_and_double_start();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: session recorder manager draft tests (start/header, feed, checkpoint, stop/trailer, recover; DRAFT/TBD)\n");
    return 0;
}
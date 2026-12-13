/*
 * Draft host tests for firmware/recorder/recorder.c (Phase 1 recorder pipeline).
 *
 * Wires ring_buffer + candidate_detector + real feature_window extraction into a
 * flow producing paddle_candidate_event_v0_t and appending through session_file API.
 *
 * DRAFT / NOT HARDWARE-VERIFIED:
 * - Detector thresholds are test-only placeholders (TBD from Phase 0).
 * - Feature extraction is real/deterministic from hand-crafted samples, not hardware-validated.
 * - CRC is CCITT-FALSE placeholder (NOT protocol-final).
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
 *     firmware/tests/test_recorder.c \
 *     -o /tmp/test_recorder && /tmp/test_recorder
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/recorder/recorder.h"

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
    s.accel_mg[2] = accel_z_mg; /* TBD: axis meaning depends on mount/profile */
    s.gyro_mdps[0] = 0;
    return s;
}

static void test_init_and_invalid(void) {
    ASSERT_TRUE(!paddle_recorder_init(NULL), "NULL init rejected");

    paddle_recorder_t rec;
    ASSERT_TRUE(paddle_recorder_init(&rec), "init ok");
    ASSERT_TRUE(rec.initialized, "initialized");
    ASSERT_TRUE(!rec.detector_configured, "detector not configured");
    ASSERT_EQ_U32(rec.events_produced, 0, "no events");

    paddle_imu_sample_t s = make_sample(1, 1000, 100);
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s),
                  PADDLE_RECORDER_ERR_NOT_CONFIGURED, "feed before configure rejected");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(NULL, &s),
                  PADDLE_RECORDER_ERR_INVALID, "NULL rec rejected");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, NULL),
                  PADDLE_RECORDER_ERR_INVALID, "NULL sample rejected");
}

static void test_configure_detector_tbd_thresholds(void) {
    paddle_recorder_t rec;
    ASSERT_TRUE(paddle_recorder_init(&rec), "init");

    /* TBD: thresholds are unverified; zero threshold config must be rejected. */
    paddle_candidate_detector_config_t bad;
    memset(&bad, 0, sizeof(bad));
    ASSERT_TRUE(!paddle_recorder_configure_detector(&rec, &bad), "zero thresholds rejected");
    ASSERT_TRUE(!rec.detector_configured, "not configured after bad cfg");

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1500; /* TBD: test-only placeholder, not bench-validated */
    cfg.gyro_threshold_mdps = 0;    /* TBD */
    cfg.min_samples_above = 1;      /* TBD */
    cfg.cooldown_samples = 2;       /* TBD */
    ASSERT_TRUE(paddle_recorder_configure_detector(&rec, &cfg), "valid draft cfg accepted");
    ASSERT_TRUE(rec.detector_configured, "configured");
}

static void test_feed_produces_draft_event_without_sink(void) {
    paddle_recorder_t rec;
    ASSERT_TRUE(paddle_recorder_init(&rec), "init");
    paddle_recorder_set_output_meta(&rec, 0, 7);

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1500; /* TBD */
    cfg.min_samples_above = 1;     /* TBD */
    cfg.cooldown_samples = 10;     /* TBD */
    ASSERT_TRUE(paddle_recorder_configure_detector(&rec, &cfg), "configure");

    /* Below threshold: no candidate. */
    paddle_imu_sample_t below = make_sample(1, 1000, 100);
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &below), PADDLE_RECORDER_OK, "below ok");
    ASSERT_EQ_U32(rec.events_produced, 0, "no event produced");

    /* Above threshold: candidate emitted by stub detector. */
    paddle_imu_sample_t above = make_sample(2, 20000, 2000);
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &above), PADDLE_RECORDER_OK, "above ok");
    ASSERT_EQ_U32(rec.events_produced, 1, "one event produced");
    ASSERT_TRUE(rec.has_last_event, "has last event");
    ASSERT_EQ_U32(rec.last_event.event_sequence, 0, "first seq 0");
    ASSERT_EQ_U32(rec.last_event.schema_version, 0, "schema version");
    ASSERT_EQ_U32(rec.last_event.event_start_ms, 20, "start ms from timestamp_us (draft)");
    /* Real feature extraction: single-sample window gives deterministic peaks/RMS. */
    ASSERT_TRUE((rec.last_event.quality_flags & PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER) == 0,
                "real extraction should not set placeholder flag");
    ASSERT_TRUE((rec.last_event.quality_flags & PADDLE_FEATURE_QF_INSUFFICIENT_DYNAMICS) != 0,
                "single-sample window flagged insufficient dynamics");
    ASSERT_EQ_INT(rec.last_event.peak_accel_xyz[2], 2000, "peak accel z from real sample");
    ASSERT_EQ_U32(rec.last_event.accel_rms_xyz[2], 2000, "rms accel z from real sample");
    ASSERT_EQ_U32(rec.last_event.total_event_duration_ms, 0, "single-sample duration 0ms");
    /* CRC is placeholder (CCITT-FALSE) computed by codec; verify by encoding. */
    uint8_t encoded[PADDLE_CE_V0_SIZE];
    ASSERT_EQ_INT(paddle_candidate_event_v0_encode(encoded, &rec.last_event), 0, "encode ok");
    ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(encoded), 1, "CRC placeholder verifies");
}

static void test_feed_appends_through_session_file_sink(void) {
    uint8_t buf[4096];
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf init");

    paddle_recorder_t rec;
    ASSERT_TRUE(paddle_recorder_init(&rec), "init");
    paddle_recorder_set_session_file(&rec, &sf);

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1500; /* TBD */
    cfg.min_samples_above = 1;     /* TBD */
    cfg.cooldown_samples = 0;      /* TBD: allow immediate re-arm for test */
    ASSERT_TRUE(paddle_recorder_configure_detector(&rec, &cfg), "configure");

    /* Two candidates separated by below-threshold sample (stub resets on below). */
    paddle_imu_sample_t s1 = make_sample(10, 10000, 2000);
    paddle_imu_sample_t s2 = make_sample(11, 15000, 0);
    paddle_imu_sample_t s3 = make_sample(12, 30000, -2000);
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s1), PADDLE_RECORDER_OK, "s1 ok");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s2), PADDLE_RECORDER_OK, "s2 ok");
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &s3), PADDLE_RECORDER_OK, "s3 ok");

    ASSERT_EQ_U32(rec.events_produced, 2, "two events produced");
    ASSERT_EQ_U32(rec.events_appended, 2, "two events appended");

    paddle_session_file_info_t info;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info ok");
    ASSERT_EQ_U32(info.event_count, 2, "session file has 2 events");

    /* Read back first event and verify sequence/CRC. */
    uint32_t off = 0;
    paddle_candidate_event_v0_t ev;
    uint32_t next = 0;
    ASSERT_EQ_INT(paddle_session_file_read_event(&sf, off, &ev, &next), PADDLE_JOURNAL_OK, "read event 0");
    ASSERT_EQ_U32(ev.event_sequence, 0, "seq 0");
    ASSERT_TRUE((ev.quality_flags & PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER) == 0, "no placeholder flag");
    ASSERT_EQ_INT(ev.peak_accel_xyz[2], 2000, "event0 peak accel z real");
    ASSERT_EQ_INT(paddle_session_file_read_event(&sf, next, &ev, &next), PADDLE_JOURNAL_OK, "read event 1");
    ASSERT_EQ_U32(ev.event_sequence, 1, "seq 1");
    ASSERT_EQ_INT(ev.peak_accel_xyz[2], -2000, "event1 peak accel z real (signed)");
}

static void test_sink_full_returns_error_but_event_produced(void) {
    /* Tiny buffer: header not written, but event append should fail with full. */
    uint8_t buf[32]; /* too small for an event frame */
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "sf init");

    paddle_recorder_t rec;
    ASSERT_TRUE(paddle_recorder_init(&rec), "init");
    paddle_recorder_set_session_file(&rec, &sf);
    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1000; /* TBD */
    cfg.min_samples_above = 1;
    cfg.cooldown_samples = 10;
    ASSERT_TRUE(paddle_recorder_configure_detector(&rec, &cfg), "configure");

    paddle_imu_sample_t s = make_sample(1, 1000, 2000);
    paddle_recorder_status_t st = paddle_recorder_feed_sample(&rec, &s);
    ASSERT_EQ_INT(st, PADDLE_RECORDER_ERR_SINK, "sink full/error surfaced");
    ASSERT_EQ_U32(rec.events_produced, 1, "event still produced for inspection");
    ASSERT_TRUE(rec.has_last_event, "last event available");
    ASSERT_EQ_U32(rec.events_appended, 0, "not appended");
}

static void test_mic_features_and_magnitudes_exposed(void) {
    paddle_recorder_t rec;
    ASSERT_TRUE(paddle_recorder_init(&rec), "init");
    paddle_recorder_set_output_meta(&rec, 0, 1);

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1500; /* TBD */
    cfg.min_samples_above = 1;
    cfg.cooldown_samples = 10;
    ASSERT_TRUE(paddle_recorder_configure_detector(&rec, &cfg), "configure");

    paddle_recorder_mic_features_t mic;
    memset(&mic, 0, sizeof(mic));
    mic.valid = true;
    mic.envelope_peak_raw = 2222;
    mic.transient_energy_raw = 333;
    mic.imu_offset_ms = -4;
    mic.post_transient_ringdown_raw = 111;
    mic.pre_event_noise_raw = 22;
    paddle_recorder_set_mic_features(&rec, &mic);

    paddle_imu_sample_t above = make_sample(1, 10000, 2000);
    above.accel_mg[0] = 300;
    above.accel_mg[1] = 400;
    above.gyro_mdps[0] = 100;
    ASSERT_EQ_INT(paddle_recorder_feed_sample(&rec, &above), PADDLE_RECORDER_OK, "feed ok");
    ASSERT_TRUE(rec.has_last_event, "has event");
    ASSERT_EQ_U32(rec.last_event.audio_envelope_peak_raw, 2222, "mic envelope in event");
    ASSERT_EQ_U32(rec.last_event.audio_transient_band_energy_raw, 333, "mic transient in event");
    ASSERT_EQ_INT(rec.last_event.audio_imu_transient_offset_ms, -4, "mic offset in event");
    ASSERT_EQ_U32(rec.last_event.post_transient_ringdown_raw, 111, "mic ringdown in event");
    ASSERT_EQ_U32(rec.last_event.pre_event_noise_energy_raw, 22, "mic noise in event");
    ASSERT_TRUE((rec.last_event.quality_flags & PADDLE_FEATURE_QF_AUDIO_UNAVAILABLE) == 0, "audio unavailable not set");
    /* Real derived magnitudes exposed in last_features. */
    ASSERT_EQ_U32(rec.last_features.accel_peak_mag_mg, 2061, "accel peak magnitude"); /* sqrt(300^2+400^2+2000^2)=2061 */
    ASSERT_EQ_U32(rec.last_features.gyro_peak_mag_mdps, 100, "gyro peak magnitude");
    ASSERT_TRUE(rec.last_features.peak_jerk_proxy == 0, "single-sample jerk zero");
}

int main(void) {
    test_init_and_invalid();
    test_configure_detector_tbd_thresholds();
    test_feed_produces_draft_event_without_sink();
    test_feed_appends_through_session_file_sink();
    test_sink_full_returns_error_but_event_produced();
    test_mic_features_and_magnitudes_exposed();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: recorder draft pipeline tests (real feature extraction, thresholds/CRC still DRAFT/TBD)\n");
    return 0;
}

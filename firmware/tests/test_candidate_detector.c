/*
 * Draft host tests for firmware/detector/candidate_detector.c (Phase 1 skeleton).
 *
 * DRAFT / NOT HARDWARE-VERIFIED. Test thresholds are arbitrary test-only values,
 * NOT bench-measured or validated product thresholds.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/detector/candidate_detector.c \
 *     firmware/tests/test_candidate_detector.c \
 *     -o /tmp/test_candidate_detector && /tmp/test_candidate_detector
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/detector/candidate_detector.h"

static int g_failures = 0;

#define ASSERT_TRUE(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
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

#define ASSERT_EQ_U32(got, want, msg) do { \
    uint32_t _g = (uint32_t)(got); uint32_t _w = (uint32_t)(want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s got=%u want=%u (%s:%d)\n", msg, _g, _w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

static paddle_imu_sample_t sample_at(uint32_t seq, int16_t accel_x_mg) {
    paddle_imu_sample_t s;
    memset(&s, 0, sizeof(s));
    s.seq = seq;
    s.timestamp_us = seq * 10000u;
    s.accel_mg[0] = accel_x_mg;
    return s;
}

static void test_init_and_invalid_config(void) {
    paddle_candidate_detector_t det;
    ASSERT_TRUE(!paddle_candidate_detector_init(NULL), "NULL init rejected");
    ASSERT_TRUE(paddle_candidate_detector_init(&det), "init ok");
    ASSERT_TRUE(!det.configured, "not configured after init");

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    ASSERT_TRUE(!paddle_candidate_detector_configure(&det, &cfg), "zero thresholds rejected");

    /* Test-only threshold value; NOT bench-measured. */
    cfg.accel_threshold_mg = 1500;
    cfg.min_samples_above = 0;
    ASSERT_TRUE(!paddle_candidate_detector_configure(&det, &cfg), "min_samples_above 0 rejected");

    cfg.min_samples_above = 2;
    cfg.cooldown_samples = 3;
    ASSERT_TRUE(paddle_candidate_detector_configure(&det, &cfg), "valid test config accepted");
    ASSERT_TRUE(det.configured, "configured");
    ASSERT_EQ_INT(det.state, PADDLE_DETECTOR_IDLE, "idle after configure");
}

static void test_feed_invalid_and_unconfigured(void) {
    paddle_candidate_detector_t det;
    paddle_imu_sample_t s = sample_at(1, 2000);
    paddle_candidate_window_t win;

    ASSERT_EQ_INT(paddle_candidate_detector_feed(NULL, &s, &win),
                  PADDLE_DETECTOR_FEED_INVALID, "NULL det invalid");
    ASSERT_TRUE(paddle_candidate_detector_init(&det), "init");
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &s, &win),
                  PADDLE_DETECTOR_FEED_INVALID, "unconfigured feed invalid");

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.accel_threshold_mg = 1500; /* test-only, NOT verified */
    cfg.min_samples_above = 1;
    ASSERT_TRUE(paddle_candidate_detector_configure(&det, &cfg), "configure");
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, NULL, &win),
                  PADDLE_DETECTOR_FEED_INVALID, "NULL sample invalid");
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &s, NULL),
                  PADDLE_DETECTOR_FEED_INVALID, "NULL window invalid");
}

static void test_threshold_crossing_emits_candidate(void) {
    paddle_candidate_detector_t det;
    paddle_candidate_window_t win;
    ASSERT_TRUE(paddle_candidate_detector_init(&det), "init");

    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    /* Test-only thresholds; NOT bench-measured/validated. */
    cfg.accel_threshold_mg = 1500;
    cfg.min_samples_above = 2;
    cfg.cooldown_samples = 2;
    ASSERT_TRUE(paddle_candidate_detector_configure(&det, &cfg), "configure");

    paddle_imu_sample_t below = sample_at(1, 100);
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &below, &win),
                  PADDLE_DETECTOR_FEED_NONE, "below threshold no event");

    paddle_imu_sample_t above1 = sample_at(2, 2000);
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &above1, &win),
                  PADDLE_DETECTOR_FEED_NONE, "first above sample arms only");

    paddle_imu_sample_t above2 = sample_at(3, 1800);
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &above2, &win),
                  PADDLE_DETECTOR_FEED_CANDIDATE_READY, "second above emits candidate");
    ASSERT_EQ_U32(win.trigger_seq, 2, "trigger seq is first above sample");
    ASSERT_EQ_U32(win.start_seq, 2, "start seq placeholder");
    ASSERT_EQ_U32(win.end_seq, 3, "end seq placeholder");
    ASSERT_EQ_U32(win.sample_count, 2, "sample count placeholder");

    /* Cooldown should suppress immediate re-trigger. */
    paddle_imu_sample_t above3 = sample_at(4, 1900);
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &above3, &win),
                  PADDLE_DETECTOR_FEED_NONE, "cooldown suppresses");
    paddle_imu_sample_t above4 = sample_at(5, 1900);
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &above4, &win),
                  PADDLE_DETECTOR_FEED_NONE, "cooldown still suppresses");

    /* After cooldown, detector returns to IDLE; min_samples_above=2 still applies. */
    paddle_imu_sample_t above5 = sample_at(6, 1900);
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &above5, &win),
                  PADDLE_DETECTOR_FEED_NONE, "after cooldown first above sample arms");
    paddle_imu_sample_t above6 = sample_at(7, 1900);
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &above6, &win),
                  PADDLE_DETECTOR_FEED_CANDIDATE_READY, "after cooldown second above emits");
}

static void test_reset_clears_runtime_state(void) {
    paddle_candidate_detector_t det;
    paddle_candidate_window_t win;
    ASSERT_TRUE(paddle_candidate_detector_init(&det), "init");
    paddle_candidate_detector_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.gyro_threshold_mdps = 500; /* test-only, NOT verified */
    cfg.min_samples_above = 3;
    ASSERT_TRUE(paddle_candidate_detector_configure(&det, &cfg), "configure");

    paddle_imu_sample_t s1 = sample_at(10, 0);
    s1.gyro_mdps[2] = 600;
    ASSERT_EQ_INT(paddle_candidate_detector_feed(&det, &s1, &win), PADDLE_DETECTOR_FEED_NONE, "armed");
    ASSERT_EQ_INT(det.state, PADDLE_DETECTOR_ARMED, "state armed");

    paddle_candidate_detector_reset(&det);
    ASSERT_EQ_INT(det.state, PADDLE_DETECTOR_IDLE, "idle after reset");
    ASSERT_EQ_U32(det.above_count, 0, "above_count cleared");
    ASSERT_TRUE(det.configured, "config retained after reset");
}

int main(void) {
    test_init_and_invalid_config();
    test_feed_invalid_and_unconfigured();
    test_threshold_crossing_emits_candidate();
    test_reset_clears_runtime_state();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: candidate detector draft skeleton tests (test-only thresholds, NOT validated)\n");
    return 0;
}

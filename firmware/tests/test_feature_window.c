/*
 * Draft host tests for firmware/detector/feature_window.c (Phase 1 skeleton).
 *
 * DRAFT / NOT HARDWARE-VERIFIED. Feature extraction is a placeholder; this test
 * only verifies the draft API contract and explicit NOT_IMPLEMENTED behavior.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/detector/feature_window.c \
 *     firmware/tests/test_feature_window.c \
 *     -o /tmp/test_feature_window && /tmp/test_feature_window
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/detector/feature_window.h"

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

static paddle_imu_sample_t make_sample(uint32_t seq) {
    paddle_imu_sample_t s;
    memset(&s, 0, sizeof(s));
    s.seq = seq;
    s.timestamp_us = seq * 5000u;
    s.accel_mg[2] = 1000;
    return s;
}

static void test_init_zeros(void) {
    paddle_candidate_features_t f;
    memset(&f, 0xAA, sizeof(f));
    paddle_candidate_features_init(&f);
    ASSERT_EQ_U32(f.total_duration_ms, 0, "duration zeroed");
    ASSERT_EQ_U32(f.peak_jerk_proxy, 0, "jerk zeroed");
    ASSERT_EQ_U32(f.feature_version, 0, "feature_version placeholder zero");
    ASSERT_EQ_INT(f.audio_imu_offset_ms, 0, "audio offset placeholder zero/TBD");
}

static void test_invalid_args(void) {
    paddle_feature_window_t w;
    paddle_candidate_features_t out;
    memset(&w, 0, sizeof(w));
    ASSERT_EQ_INT(paddle_feature_window_extract(NULL, &out),
                  PADDLE_FEATURE_STATUS_INVALID_ARG, "NULL window rejected");
    ASSERT_EQ_INT(paddle_feature_window_extract(&w, NULL),
                  PADDLE_FEATURE_STATUS_INVALID_ARG, "NULL out rejected");
}

static void test_insufficient_samples(void) {
    paddle_feature_window_t w;
    paddle_candidate_features_t out;
    memset(&w, 0, sizeof(w));
    w.start_seq = 1;
    w.end_seq = 1;
    w.samples = NULL;
    w.sample_count = 0;
    ASSERT_EQ_INT(paddle_feature_window_extract(&w, &out),
                  PADDLE_FEATURE_STATUS_INSUFFICIENT_SAMPLES, "empty window rejected");
}

static void test_placeholder_returns_not_implemented(void) {
    paddle_imu_sample_t samples[3];
    for (uint32_t i = 0; i < 3; ++i) samples[i] = make_sample(10 + i);

    paddle_feature_window_t w;
    memset(&w, 0, sizeof(w));
    w.start_seq = samples[0].seq;
    w.end_seq = samples[2].seq;
    w.trigger_seq = samples[1].seq;
    w.start_timestamp_us = samples[0].timestamp_us;
    w.end_timestamp_us = samples[2].timestamp_us;
    w.samples = samples;
    w.sample_count = 3;

    paddle_candidate_features_t out;
    memset(&out, 0xCC, sizeof(out));
    paddle_feature_status_t st = paddle_feature_window_extract(&w, &out);
    ASSERT_EQ_INT(st, PADDLE_FEATURE_STATUS_NOT_IMPLEMENTED,
                  "valid window returns NOT_IMPLEMENTED placeholder");
    ASSERT_EQ_U32(out.total_duration_ms, 0, "placeholder does not invent features");
    ASSERT_EQ_U32(out.feature_version, 0, "feature_version remains draft placeholder");
}

int main(void) {
    test_init_zeros();
    test_invalid_args();
    test_insufficient_samples();
    test_placeholder_returns_not_implemented();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: feature window draft placeholder tests (NOT_IMPLEMENTED by design)\n");
    return 0;
}

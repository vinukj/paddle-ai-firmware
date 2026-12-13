/*
 * Host tests for firmware/detector/feature_window.c (real deterministic extraction, DRAFT).
 *
 * DRAFT / NOT HARDWARE-VERIFIED. Validates deterministic real computation on
 * small hand-crafted sample vectors (no random/synthetic sensor datasets).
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
    ASSERT_EQ_U32(f.feature_version, 0, "feature_version zero on init");
    ASSERT_EQ_INT(f.audio_imu_offset_ms, 0, "audio offset explicit zero/TBD");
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

static void test_extract_real_features_deterministic(void) {
    /* Hand-crafted samples (deterministic, no random/synthetic dataset). */
    paddle_imu_sample_t samples[3];
    memset(samples, 0, sizeof(samples));
    samples[0] = (paddle_imu_sample_t){ .timestamp_us = 50000, .accel_mg = {100, -200, 1000}, .gyro_mdps = {10, 20, -30}, .seq = 10, .flags = 0 };
    samples[1] = (paddle_imu_sample_t){ .timestamp_us = 60000, .accel_mg = {150, -100, 1200}, .gyro_mdps = {15, 25, -20}, .seq = 11, .flags = 0 };
    samples[2] = (paddle_imu_sample_t){ .timestamp_us = 70000, .accel_mg = {-50, -300, 800},  .gyro_mdps = {5, 10, -40},  .seq = 12, .flags = 0 };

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
    ASSERT_EQ_INT(st, PADDLE_FEATURE_STATUS_OK, "extract returns OK");
    ASSERT_EQ_U32(out.feature_version, PADDLE_FEATURE_EXTRACTOR_VERSION_V1, "feature version v1");

    /* Peaks (signed value with max abs). */
    ASSERT_EQ_INT(out.peak_accel_mg[0], 150, "peak accel x");
    ASSERT_EQ_INT(out.peak_accel_mg[1], -300, "peak accel y");
    ASSERT_EQ_INT(out.peak_accel_mg[2], 1200, "peak accel z");
    ASSERT_EQ_INT(out.peak_gyro_mdps[0], 15, "peak gyro x");
    ASSERT_EQ_INT(out.peak_gyro_mdps[1], 25, "peak gyro y");
    ASSERT_EQ_INT(out.peak_gyro_mdps[2], -40, "peak gyro z");

    /* RMS: sqrt(mean(square)) integer. */
    ASSERT_EQ_U32(out.accel_rms_mg[0], 108, "rms accel x");   /* sqrt(35000/3)=108 */
    ASSERT_EQ_U32(out.accel_rms_mg[1], 216, "rms accel y");   /* sqrt(140000/3)=216 */
    ASSERT_EQ_U32(out.accel_rms_mg[2], 1013, "rms accel z");  /* sqrt(3080000/3)=1013 */
    ASSERT_EQ_U32(out.gyro_rms_mdps[0], 10, "rms gyro x");    /* sqrt(350/3)=10 */
    ASSERT_EQ_U32(out.gyro_rms_mdps[1], 19, "rms gyro y");    /* sqrt(1125/3)=19 */
    ASSERT_EQ_U32(out.gyro_rms_mdps[2], 31, "rms gyro z");    /* sqrt(2900/3)=31 */

    /* Derived magnitudes (real deterministic L2). */
    ASSERT_EQ_U32(out.accel_peak_mag_mg, 1245, "peak accel magnitude mg"); /* sqrt(150^2+300^2+1200^2)=1245 */
    ASSERT_EQ_U32(out.gyro_peak_mag_mdps, 49, "peak gyro magnitude mdps"); /* sqrt(15^2+25^2+40^2)=49 */
    ASSERT_EQ_U32(out.accel_rms_mag_mg, 1041, "rms accel magnitude mg");   /* sqrt(108^2+216^2+1013^2)=1041 */
    ASSERT_EQ_U32(out.gyro_rms_mag_mdps, 37, "rms gyro magnitude mdps");   /* sqrt(10^2+19^2+31^2)=37 */

    /* Jerk proxy: max L1 accel delta = 800 mg. */
    ASSERT_EQ_U32(out.peak_jerk_proxy, 800, "peak jerk proxy");

    /* Duration from timestamps. Phase durations remain TBD (0). */
    ASSERT_EQ_U32(out.total_duration_ms, 20, "total duration ms");
    ASSERT_EQ_U32(out.preparation_duration_ms, 0, "prep duration TBD");
    ASSERT_EQ_U32(out.forward_duration_ms, 0, "forward duration TBD");
    ASSERT_EQ_U32(out.follow_through_duration_ms, 0, "follow-through duration TBD");

    /* Attitude delta rectangular integration (deg_x10), drift-prone/TBD. */
    ASSERT_EQ_INT(out.attitude_delta_deg_x10[0], 2, "attitude delta x");
    ASSERT_EQ_INT(out.attitude_delta_deg_x10[1], 4, "attitude delta y");
    ASSERT_EQ_INT(out.attitude_delta_deg_x10[2], -5, "attitude delta z");

    /* No audio features supplied (no raw audio). */
    ASSERT_EQ_U32(out.audio_envelope_peak, 0, "audio peak zero");
    ASSERT_EQ_U32(out.audio_transient_energy, 0, "audio transient zero");
    ASSERT_EQ_INT(out.audio_imu_offset_ms, 0, "audio offset zero/TBD");
    ASSERT_TRUE((out.quality_flags & PADDLE_FEATURE_QF_AUDIO_UNAVAILABLE) != 0, "audio unavailable flagged");
    ASSERT_TRUE((out.quality_flags & PADDLE_FEATURE_QF_FUSION_WARMUP) != 0, "fusion warmup/naive attitude flagged");
    ASSERT_TRUE((out.quality_flags & (PADDLE_FEATURE_QF_CLIPPING_SUSPECTED |
                                      PADDLE_FEATURE_QF_SEQ_GAP_DETECTED |
                                      PADDLE_FEATURE_QF_TIMESTAMP_NON_MONO)) == 0,
                "no sample-integrity flags on clean window");
}

static void test_extract_quality_flags_gap_and_clipping(void) {
    paddle_imu_sample_t samples[2];
    memset(samples, 0, sizeof(samples));
    samples[0] = (paddle_imu_sample_t){ .timestamp_us = 1000, .accel_mg = {32767, 0, 0}, .gyro_mdps = {0, 0, 0}, .seq = 1, .flags = 0 };
    samples[1] = (paddle_imu_sample_t){ .timestamp_us = 500,  .accel_mg = {0, 0, 0},    .gyro_mdps = {0, 0, 0}, .seq = 3, .flags = 0 }; /* gap + non-mono */

    paddle_feature_window_t w;
    memset(&w, 0, sizeof(w));
    w.start_timestamp_us = 1000;
    w.end_timestamp_us = 500;
    w.samples = samples;
    w.sample_count = 2;

    paddle_candidate_features_t out;
    ASSERT_EQ_INT(paddle_feature_window_extract(&w, &out), PADDLE_FEATURE_STATUS_OK, "extract ok");
    ASSERT_TRUE((out.quality_flags & PADDLE_FEATURE_QF_CLIPPING_SUSPECTED) != 0, "clipping flagged");
    ASSERT_TRUE((out.quality_flags & PADDLE_FEATURE_QF_SEQ_GAP_DETECTED) != 0, "seq gap flagged");
    ASSERT_TRUE((out.quality_flags & PADDLE_FEATURE_QF_TIMESTAMP_NON_MONO) != 0, "non-mono timestamp flagged");
}

static void test_extract_real_audio_features_passthrough(void) {
    paddle_imu_sample_t samples[2];
    memset(samples, 0, sizeof(samples));
    samples[0] = (paddle_imu_sample_t){ .timestamp_us = 10000, .accel_mg = {0, 0, 1000}, .gyro_mdps = {0, 0, 100}, .seq = 1, .flags = 0 };
    samples[1] = (paddle_imu_sample_t){ .timestamp_us = 20000, .accel_mg = {0, 0, 1200}, .gyro_mdps = {0, 0, 120}, .seq = 2, .flags = 0 };

    paddle_feature_window_t w;
    memset(&w, 0, sizeof(w));
    w.start_timestamp_us = samples[0].timestamp_us;
    w.end_timestamp_us = samples[1].timestamp_us;
    w.start_seq = 1;
    w.end_seq = 2;
    w.trigger_seq = 2;
    w.samples = samples;
    w.sample_count = 2;
    /* Real derived mic impact features (no raw audio). */
    w.audio_features_valid = true;
    w.audio_envelope_peak_raw = 3210;
    w.audio_transient_energy_raw = 987;
    w.audio_imu_offset_ms = -7;
    w.post_transient_ringdown_raw = 432;
    w.pre_event_noise_raw = 55;

    paddle_candidate_features_t out;
    ASSERT_EQ_INT(paddle_feature_window_extract(&w, &out), PADDLE_FEATURE_STATUS_OK, "extract ok");
    ASSERT_EQ_U32(out.audio_envelope_peak, 3210, "audio envelope peak passthrough");
    ASSERT_EQ_U32(out.audio_transient_energy, 987, "audio transient energy passthrough");
    ASSERT_EQ_INT(out.audio_imu_offset_ms, -7, "audio/imu offset passthrough");
    ASSERT_EQ_U32(out.post_transient_ringdown, 432, "ringdown passthrough");
    ASSERT_EQ_U32(out.pre_event_noise, 55, "pre-event noise passthrough");
    ASSERT_TRUE((out.quality_flags & PADDLE_FEATURE_QF_AUDIO_UNAVAILABLE) == 0, "audio unavailable not set when valid");
    ASSERT_TRUE((out.quality_flags & PADDLE_FEATURE_QF_FUSION_WARMUP) != 0, "fusion warmup still flagged");
}

int main(void) {
    test_init_zeros();
    test_invalid_args();
    test_insufficient_samples();
    test_extract_real_features_deterministic();
    test_extract_quality_flags_gap_and_clipping();
    test_extract_real_audio_features_passthrough();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: feature window real deterministic extraction tests (DRAFT, not hardware-validated)\n");
    return 0;
}

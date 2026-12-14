#include "firmware/detector/feature_window.h"

#include <string.h>

static uint64_t isqrt_u64_raw(uint64_t x) {
    /* Integer sqrt (deterministic). Returns floor(sqrt(x)). */
    uint64_t res = 0;
    uint64_t bit = (uint64_t)1 << 62;
    while (bit > x) bit >>= 2;
    while (bit != 0) {
        if (x >= res + bit) {
            x -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static uint16_t isqrt_u64(uint64_t x) {
    uint64_t r = isqrt_u64_raw(x);
    return r > 0xFFFFu ? 0xFFFFu : (uint16_t)r;
}

static uint32_t abs_i32_u32(int32_t v) {
    return v < 0 ? (uint32_t)(-(int64_t)v) : (uint32_t)v;
}

static uint32_t magnitude3_u32(uint32_t a, uint32_t b, uint32_t c) {
    uint64_t sum = (uint64_t)a * (uint64_t)a + (uint64_t)b * (uint64_t)b + (uint64_t)c * (uint64_t)c;
    return (uint32_t)isqrt_u64_raw(sum);
}

static uint16_t abs_i16_u16(int16_t v) {
    if (v == (int16_t)0x8000) return 32768u;
    return (uint16_t)(v < 0 ? -v : v);
}

static int16_t clamp_i32_to_i16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static uint16_t clamp_u32_to_u16(uint32_t v) {
    return (v > 0xFFFFu) ? 0xFFFFu : (uint16_t)v;
}

static uint16_t magnitude3_u16(uint16_t a, uint16_t b, uint16_t c) {
    /* Deterministic L2 magnitude: sqrt(a^2+b^2+c^2), clamped to uint16. */
    uint64_t sum = (uint64_t)a * (uint64_t)a + (uint64_t)b * (uint64_t)b + (uint64_t)c * (uint64_t)c;
    return isqrt_u64(sum);
}

void paddle_candidate_features_init(paddle_candidate_features_t *out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    /* TBD: explicit sentinel for unavailable audio offset (no raw audio). */
    out->audio_imu_offset_ms = 0; /* TBD: sentinel, not a measured offset */
    out->feature_version = 0;
}

paddle_feature_status_t paddle_feature_window_extract(
    const paddle_feature_window_t *window,
    paddle_candidate_features_t *out) {
    if (window == NULL || out == NULL) return PADDLE_FEATURE_STATUS_INVALID_ARG;
    paddle_candidate_features_init(out);

    if (window->samples == NULL || window->sample_count == 0) {
        return PADDLE_FEATURE_STATUS_INSUFFICIENT_SAMPLES;
    }

    const paddle_imu_sample_t *s = window->samples;
    const size_t n = window->sample_count;

    uint16_t qf = 0;
    if (n < 2) qf |= PADDLE_FEATURE_QF_INSUFFICIENT_DYNAMICS;

    /* Peak (signed value with max abs) and RMS accumulators per axis. */
    int16_t peak_accel[3] = {0, 0, 0};
    int32_t peak_gyro[3] = {0, 0, 0};
    uint16_t peak_accel_abs[3] = {0, 0, 0};
    uint32_t peak_gyro_abs[3] = {0, 0, 0};
    uint64_t sumsq_accel[3] = {0, 0, 0};
    uint64_t sumsq_gyro[3] = {0, 0, 0};

    /* Attitude delta integration (relative, drift-prone; TBD calibration/filter). */
    int32_t attitude_x10[3] = {0, 0, 0};

    uint32_t peak_jerk = 0; /* max L1 accel delta between consecutive samples (mg/sample, dt TBD) */

    for (size_t i = 0; i < n; ++i) {
        for (int axis = 0; axis < 3; ++axis) {
            const int16_t av = s[i].accel_mg[axis];
            const int32_t gv = s[i].gyro_mdps[axis];
            const uint16_t aav = abs_i16_u16(av);
            const uint32_t gav = abs_i32_u32(gv);

            if (av == INT16_MIN || av == INT16_MAX || gav >= 2000000u) {
                qf |= PADDLE_FEATURE_QF_CLIPPING_SUSPECTED;
            }

            if (aav > peak_accel_abs[axis]) {
                peak_accel_abs[axis] = aav;
                peak_accel[axis] = av;
            }
            if (gav > peak_gyro_abs[axis]) {
                peak_gyro_abs[axis] = gav;
                peak_gyro[axis] = gv;
            }

            sumsq_accel[axis] += (uint32_t)aav * (uint32_t)aav;
            sumsq_gyro[axis] += (uint64_t)gav * (uint64_t)gav;
        }

        if (i > 0) {
            /* Seq gap check (real, based on provided sample seq). */
            const uint32_t prev_seq = s[i - 1].seq;
            const uint32_t cur_seq = s[i].seq;
            if (cur_seq != prev_seq + 1u) {
                qf |= PADDLE_FEATURE_QF_SEQ_GAP_DETECTED;
            }

            /* Timestamp monotonicity check. */
            const uint32_t prev_ts = s[i - 1].timestamp_us;
            const uint32_t cur_ts = s[i].timestamp_us;
            if (cur_ts < prev_ts) {
                qf |= PADDLE_FEATURE_QF_TIMESTAMP_NON_MONO;
            } else {
                /* Rectangular integration: deg_x10 += mdps * dt_us / 100000.
                 * Real computation from samples; drift-prone and uncalibrated (TBD). */
                const uint32_t dt_us = cur_ts - prev_ts;
                for (int axis = 0; axis < 3; ++axis) {
                    /* Use previous sample gyro for rectangular step (deterministic). */
                    const int32_t g = (int32_t)s[i - 1].gyro_mdps[axis];
                    /* dt_us up to ~4e9 in theory but windows are short; use int64 for safety. */
                    int64_t delta = ((int64_t)g * (int64_t)dt_us) / 100000LL;
                    int64_t next = (int64_t)attitude_x10[axis] + delta;
                    if (next > 32767) next = 32767;
                    if (next < -32768) next = -32768;
                    attitude_x10[axis] = (int32_t)next;
                }
            }

            /* Jerk proxy: L1 norm of accel delta (mg). dt normalization TBD. */
            uint32_t jerk = 0;
            for (int axis = 0; axis < 3; ++axis) {
                int32_t da = (int32_t)s[i].accel_mg[axis] - (int32_t)s[i - 1].accel_mg[axis];
                jerk += (uint32_t)(da < 0 ? -da : da);
            }
            if (jerk > peak_jerk) peak_jerk = jerk;
        }
    }

    for (int axis = 0; axis < 3; ++axis) {
        out->peak_accel_mg[axis] = peak_accel[axis];
        out->peak_gyro_mdps[axis] = peak_gyro[axis];
        out->accel_rms_mg[axis] = isqrt_u64(sumsq_accel[axis] / (uint64_t)n);
        out->gyro_rms_mdps[axis] = (uint32_t)(isqrt_u64_raw(sumsq_gyro[axis] / (uint64_t)n) & 0xFFFFFFFFu);
        out->attitude_delta_deg_x10[axis] = clamp_i32_to_i16(attitude_x10[axis]);
    }

    /* Derived magnitudes (real, deterministic; units mg/mdps). */
    out->accel_peak_mag_mg = magnitude3_u16(abs_i16_u16(out->peak_accel_mg[0]),
                                            abs_i16_u16(out->peak_accel_mg[1]),
                                            abs_i16_u16(out->peak_accel_mg[2]));
    out->gyro_peak_mag_mdps = magnitude3_u32(abs_i32_u32(out->peak_gyro_mdps[0]),
                                             abs_i32_u32(out->peak_gyro_mdps[1]),
                                             abs_i32_u32(out->peak_gyro_mdps[2]));
    out->accel_rms_mag_mg = magnitude3_u16(out->accel_rms_mg[0], out->accel_rms_mg[1], out->accel_rms_mg[2]);
    out->gyro_rms_mag_mdps = magnitude3_u32(out->gyro_rms_mdps[0], out->gyro_rms_mdps[1], out->gyro_rms_mdps[2]);

    out->peak_jerk_proxy = clamp_u32_to_u16(peak_jerk);

    /* Duration from window timestamps (real). Phase segmentation TBD. */
    if (window->end_timestamp_us >= window->start_timestamp_us) {
        out->total_duration_ms = clamp_u32_to_u16((window->end_timestamp_us - window->start_timestamp_us) / 1000u);
    } else {
        out->total_duration_ms = 0;
        qf |= PADDLE_FEATURE_QF_TIMESTAMP_NON_MONO;
    }
    out->preparation_duration_ms = 0;    /* TBD: needs validated phase algorithm */
    out->forward_duration_ms = 0;        /* TBD */
    out->follow_through_duration_ms = 0; /* TBD */

    /* Audio features: real derived only (no raw audio). */
    if (window->audio_features_valid) {
        out->audio_envelope_peak = window->audio_envelope_peak_raw;
        out->audio_transient_energy = window->audio_transient_energy_raw;
        out->audio_imu_offset_ms = window->audio_imu_offset_ms;
        out->post_transient_ringdown = window->post_transient_ringdown_raw;
        out->pre_event_noise = window->pre_event_noise_raw;
    } else {
        out->audio_envelope_peak = 0;
        out->audio_transient_energy = 0;
        out->audio_imu_offset_ms = 0;
        out->post_transient_ringdown = 0;
        out->pre_event_noise = 0;
        qf |= PADDLE_FEATURE_QF_AUDIO_UNAVAILABLE;
    }

    /* Attitude is naive rectangular integration (no orientation filter/fusion warmup). */
    qf |= PADDLE_FEATURE_QF_FUSION_WARMUP;

    out->quality_flags = qf;
    out->feature_version = (uint16_t)PADDLE_FEATURE_EXTRACTOR_VERSION_V1;
    return PADDLE_FEATURE_STATUS_OK;
}

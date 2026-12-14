#include "firmware/detector/candidate_detector.h"

#include <string.h>

static uint32_t abs_i16(int16_t v) {
    return (v < 0) ? (uint32_t)(-(int32_t)v) : (uint32_t)v;
}

static uint32_t abs_i32(int32_t v) {
    return v < 0 ? (uint32_t)(-(int64_t)v) : (uint32_t)v;
}

static bool sample_crosses_threshold(const paddle_candidate_detector_config_t *cfg,
                                     const paddle_imu_sample_t *sample) {
    /* TBD: real detector should use a validated metric (magnitude, energy,
     * axis-specific rule, filtered signal, etc.). This is only a skeleton. */
    for (int i = 0; i < 3; ++i) {
        if (cfg->accel_threshold_mg > 0 &&
            abs_i16(sample->accel_mg[i]) >= cfg->accel_threshold_mg) {
            return true;
        }
        if (cfg->gyro_threshold_mdps > 0 &&
            abs_i32(sample->gyro_mdps[i]) >= cfg->gyro_threshold_mdps) {
            return true;
        }
    }
    return false;
}

static bool config_is_usable(const paddle_candidate_detector_config_t *cfg) {
    if (cfg == NULL) return false;
    /* Require at least one threshold. Values are still unverified/TBD. */
    if (cfg->accel_threshold_mg == 0 && cfg->gyro_threshold_mdps == 0) return false;
    if (cfg->min_samples_above == 0) return false;
    return true;
}

bool paddle_candidate_detector_init(paddle_candidate_detector_t *det) {
    if (det == NULL) return false;
    memset(det, 0, sizeof(*det));
    det->state = PADDLE_DETECTOR_IDLE;
    det->configured = false;
    return true;
}

bool paddle_candidate_detector_configure(paddle_candidate_detector_t *det,
                                         const paddle_candidate_detector_config_t *cfg) {
    if (det == NULL || !config_is_usable(cfg)) return false;
    det->config = *cfg;
    det->configured = true;
    paddle_candidate_detector_reset(det);
    return true;
}

void paddle_candidate_detector_reset(paddle_candidate_detector_t *det) {
    if (det == NULL) return;
    det->state = PADDLE_DETECTOR_IDLE;
    det->above_count = 0;
    det->cooldown_remaining = 0;
    det->trigger_seq = 0;
    det->trigger_timestamp_us = 0;
    det->window_start_seq = 0;
    det->window_start_timestamp_us = 0;
    det->window_sample_count = 0;
}

paddle_detector_feed_result_t paddle_candidate_detector_feed(
    paddle_candidate_detector_t *det,
    const paddle_imu_sample_t *sample,
    paddle_candidate_window_t *out_window) {
    if (det == NULL || sample == NULL || out_window == NULL) {
        return PADDLE_DETECTOR_FEED_INVALID;
    }
    memset(out_window, 0, sizeof(*out_window));
    if (!det->configured) return PADDLE_DETECTOR_FEED_INVALID;

    /*
     * DRAFT STUB STATE MACHINE
     * ------------------------
     * This is intentionally minimal and NOT validated on real swings.
     * TODO/TBD:
     * - Use filtered magnitude/energy instead of raw per-axis threshold.
     * - Add hysteresis, min/max window duration, and merge/split rules.
     * - Include pre-trigger samples from ring buffer (detector currently emits
     *   only boundary metadata; ring buffer integration is caller/TODO).
     * - Emit quality flags for clipping/gaps/detector truncation.
     * - Tune for recall-first candidate detection per docs/paddle.md §5.
     */
    if (det->state == PADDLE_DETECTOR_COOLDOWN) {
        if (det->cooldown_remaining > 0) det->cooldown_remaining--;
        if (det->cooldown_remaining == 0) det->state = PADDLE_DETECTOR_IDLE;
        return PADDLE_DETECTOR_FEED_NONE;
    }

    bool above = sample_crosses_threshold(&det->config, sample);

    if (det->state == PADDLE_DETECTOR_IDLE) {
        if (above) {
            det->state = PADDLE_DETECTOR_ARMED;
            det->above_count = 1;
            det->trigger_seq = sample->seq;
            det->trigger_timestamp_us = sample->timestamp_us;
            det->window_start_seq = sample->seq; /* TBD: subtract pre_trigger_samples */
            det->window_start_timestamp_us = sample->timestamp_us;
            det->window_sample_count = 1;
            if (det->above_count >= det->config.min_samples_above) {
                /* Immediate emit for min_samples_above==1; still draft behavior. */
                det->state = PADDLE_DETECTOR_COOLDOWN;
                det->cooldown_remaining = det->config.cooldown_samples;
                out_window->start_seq = det->window_start_seq;
                out_window->end_seq = sample->seq;
                out_window->trigger_seq = det->trigger_seq;
                out_window->start_timestamp_us = det->window_start_timestamp_us;
                out_window->end_timestamp_us = sample->timestamp_us;
                out_window->sample_count = det->window_sample_count;
                out_window->quality_flags = 0; /* TBD */
                return PADDLE_DETECTOR_FEED_CANDIDATE_READY;
            }
        }
        return PADDLE_DETECTOR_FEED_NONE;
    }

    /* ARMED: above-threshold confirmation window (draft). */
    det->window_sample_count++;
    if (above) {
        if (det->above_count < UINT16_MAX) det->above_count++;
        if (det->above_count >= det->config.min_samples_above) {
            det->state = PADDLE_DETECTOR_COOLDOWN;
            det->cooldown_remaining = det->config.cooldown_samples;
            out_window->start_seq = det->window_start_seq;
            out_window->end_seq = sample->seq; /* TBD: extend by post_trigger_samples */
            out_window->trigger_seq = det->trigger_seq;
            out_window->start_timestamp_us = det->window_start_timestamp_us;
            out_window->end_timestamp_us = sample->timestamp_us;
            out_window->sample_count = det->window_sample_count;
            out_window->quality_flags = 0; /* TBD */
            return PADDLE_DETECTOR_FEED_CANDIDATE_READY;
        }
        return PADDLE_DETECTOR_FEED_NONE;
    }

    /* Fell below threshold before confirmation: treat as noise for this stub.
     * TODO/TBD: add hysteresis and allow brief dips inside a real event. */
    paddle_candidate_detector_reset(det);
    return PADDLE_DETECTOR_FEED_NONE;
}

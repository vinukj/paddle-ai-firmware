#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "firmware/detector/candidate_detector.h"
#include "firmware/detector/ring_buffer.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * DRAFT Phase 1 detector skeleton: feature-window placeholder API.
 *
 * Purpose: define the interface boundary where a detected candidate window is
 * turned into compact, versioned features for normal-mode logging. The phone
 * performs classification/analytics (docs/paddle.md §4, §5).
 *
 * NOT FROZEN / TBD:
 * - Feature set, units/scales, filter versions, and validity rules depend on
 *   Phase 0 measurements and schema review.
 * - This module is a placeholder; extraction is NOT implemented/validated.
 * - Raw audio must not be stored in normal mode; audio fields are optional
 *   feature placeholders only.
 */

typedef enum {
    PADDLE_FEATURE_STATUS_OK = 0,
    PADDLE_FEATURE_STATUS_NOT_IMPLEMENTED, /* placeholder/stub path */
    PADDLE_FEATURE_STATUS_INVALID_ARG,
    PADDLE_FEATURE_STATUS_INSUFFICIENT_SAMPLES,
} paddle_feature_status_t;

typedef struct {
    /* Window identity/boundaries (draft). */
    uint32_t start_seq;
    uint32_t end_seq;
    uint32_t trigger_seq;
    uint32_t start_timestamp_us;
    uint32_t end_timestamp_us;

    /*
     * Input samples are caller-owned and typically come from the ring buffer.
     * The extractor must not retain pointers after returning.
     */
    const paddle_imu_sample_t *samples;
    size_t sample_count;

    /* TBD: calibration/axis map/filter context required for deterministic output. */
    uint16_t axis_map_id;
    uint16_t calibration_id_reserved; /* TBD: replace with real calibration ref */
} paddle_feature_window_t;

typedef struct {
    /* Draft feature placeholders. Units/scales are TBD / declared in session header. */
    uint16_t total_duration_ms;
    uint16_t preparation_duration_ms;    /* TBD algorithm-defined */
    uint16_t forward_duration_ms;        /* TBD algorithm-defined */
    uint16_t follow_through_duration_ms; /* TBD algorithm-defined */

    int16_t peak_accel_mg[3];
    int16_t peak_gyro_mdps[3];
    uint16_t accel_rms_mg[3];   /* TBD: scaling/format */
    uint16_t gyro_rms_mdps[3];  /* TBD: scaling/format */
    uint16_t peak_jerk_proxy;   /* TBD: derivative/filter definition */

    int16_t attitude_delta_deg_x10[3]; /* TBD: relative only, yaw drift-prone */
    uint16_t audio_envelope_peak;      /* TBD: reserved/zero if unavailable */
    uint16_t audio_transient_energy;   /* TBD */
    int16_t audio_imu_offset_ms;       /* TBD: sentinel if unavailable */
    uint16_t post_transient_ringdown;  /* TBD */
    uint16_t pre_event_noise;          /* TBD */

    uint16_t quality_flags; /* TBD: clipping/gap/audio/filter/storage/calibration */
    uint16_t feature_version; /* TBD: versioned extractor identifier */
} paddle_candidate_features_t;

/* Zero-initialize feature output with draft sentinel/TBD defaults. */
void paddle_candidate_features_init(paddle_candidate_features_t *out);

/*
 * DRAFT PLACEHOLDER: extract compact features from a candidate window.
 *
 * Current skeleton behavior: validates args, initializes output, and returns
 * PADDLE_FEATURE_STATUS_NOT_IMPLEMENTED. No unverified thresholds or feature
 * math are performed.
 *
 * TODO/TBD:
 * - Implement deterministic, versioned feature extraction per protocol schema.
 * - Apply quality gates (clipping, sample gaps, filter warmup).
 * - Compute phase durations with documented algorithm.
 * - Keep audio as feature-only local processing; no raw audio.
 */
paddle_feature_status_t paddle_feature_window_extract(
    const paddle_feature_window_t *window,
    paddle_candidate_features_t *out);

#ifdef __cplusplus
}
#endif

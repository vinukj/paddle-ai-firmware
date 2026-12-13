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
 * DRAFT Phase 1 feature-window extractor (real computation, not validated on hardware).
 *
 * Purpose: define the interface boundary where a detected candidate window is
 * turned into compact, versioned features for normal-mode logging. The phone
 * performs classification/analytics (docs/paddle.md §4, §5).
 *
 * NOT FROZEN / TBD:
 * - Feature set, units/scales, filter versions, and validity rules depend on
 *   Phase 0 measurements and schema review.
 * - Extraction math is deterministic and real (from provided samples) but NOT
 *   validated on hardware; axis mapping/calibration/thresholds remain TBD.
 * - Raw audio must not be stored in normal mode; audio fields are optional
 *   feature placeholders only (no raw audio).
 */

typedef enum {
    PADDLE_FEATURE_STATUS_OK = 0,
    PADDLE_FEATURE_STATUS_NOT_IMPLEMENTED, /* placeholder/stub path (legacy) */
    PADDLE_FEATURE_STATUS_INVALID_ARG,
    PADDLE_FEATURE_STATUS_INSUFFICIENT_SAMPLES,
} paddle_feature_status_t;

/* Draft feature extractor version (bump when computation changes). */
#define PADDLE_FEATURE_EXTRACTOR_VERSION_V1 1u

/* Draft quality flags (bitfield). NOT protocol-final. */
#define PADDLE_FEATURE_QF_CLIPPING_SUSPECTED    0x0001u /* sample at INT16 min/max */
#define PADDLE_FEATURE_QF_SEQ_GAP_DETECTED      0x0002u /* seq discontinuity in window */
#define PADDLE_FEATURE_QF_TIMESTAMP_NON_MONO    0x0004u /* timestamp went backwards */
#define PADDLE_FEATURE_QF_INSUFFICIENT_DYNAMICS 0x0008u /* <2 samples for delta/jerk */
#define PADDLE_FEATURE_QF_AUDIO_UNAVAILABLE     0x0010u /* no real mic-derived features supplied */
#define PADDLE_FEATURE_QF_FUSION_WARMUP         0x0020u /* attitude is naive integration only (no filter/warmup) */
#define PADDLE_FEATURE_QF_WINDOW_TRUNCATED      0x0040u /* requested pre/post window not fully available */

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

    /*
     * Optional real mic-derived impact features (NO raw audio). Caller sets
     * audio_features_valid when values come from real PDM/feature computation.
     * Units/scales are DRAFT/TBD and must be declared in session header when frozen.
     */
    bool audio_features_valid;
    uint16_t audio_envelope_peak_raw;
    uint16_t audio_transient_energy_raw;
    int16_t audio_imu_offset_ms;
    uint16_t post_transient_ringdown_raw;
    uint16_t pre_event_noise_raw;
} paddle_feature_window_t;

typedef struct {
    /* Draft feature placeholders. Units/scales are TBD / declared in session header. */
    uint16_t total_duration_ms;
    uint16_t preparation_duration_ms;    /* TBD algorithm-defined */
    uint16_t forward_duration_ms;        /* TBD algorithm-defined */
    uint16_t follow_through_duration_ms; /* TBD algorithm-defined */

    int16_t peak_accel_mg[3];
    int16_t peak_gyro_mdps[3];
    uint16_t accel_rms_mg[3];   /* mg, integer RMS over window */
    uint16_t gyro_rms_mdps[3];  /* mdps, integer RMS over window */
    uint16_t peak_jerk_proxy;   /* max L1 accel delta between consecutive samples (mg/sample, dt TBD) */

    /* Derived magnitudes (real, deterministic). Useful for analytics/BLE summaries.
     * accel_peak_mag_mg / gyro_peak_mag_mdps: L2 magnitude of the per-axis peak vector (mg/mdps).
     * accel_rms_mag_mg / gyro_rms_mag_mdps: L2 magnitude of per-axis RMS components (mg/mdps). */
    uint16_t accel_peak_mag_mg;
    uint16_t gyro_peak_mag_mdps;
    uint16_t accel_rms_mag_mg;
    uint16_t gyro_rms_mag_mdps;

    int16_t attitude_delta_deg_x10[3]; /* TBD: relative only, yaw drift-prone, naive integration */
    uint16_t audio_envelope_peak;      /* real derived mic envelope peak (no raw audio) or 0 if unavailable */
    uint16_t audio_transient_energy;   /* real derived transient energy proxy or 0 */
    int16_t audio_imu_offset_ms;       /* real derived offset or 0 when unavailable */
    uint16_t post_transient_ringdown;  /* real derived ringdown proxy or 0 */
    uint16_t pre_event_noise;          /* real derived pre-event noise proxy or 0 */

    uint16_t quality_flags; /* TBD: clipping/gap/audio/filter/storage/calibration/truncation */
    uint16_t feature_version; /* TBD: versioned extractor identifier */
} paddle_candidate_features_t;

/* Zero-initialize feature output with draft sentinel/TBD defaults. */
void paddle_candidate_features_init(paddle_candidate_features_t *out);

/*
 * Extract compact, deterministic features from a candidate window.
 *
 * Real computation (v1 draft): peak/RMS accel+gyro per axis, peak jerk proxy
 * (max L1 accel delta between consecutive samples), total duration from
 * timestamps, and basic quality flags (clipping/gap/timestamp non-monotonic).
 *
 * NOT hardware-validated. NOT protocol-final.
 * TODO/TBD:
 * - Confirm input units/scaling/axis map from Phase 0 sensor profile.
 * - Phase segmentation (prep/forward/follow-through) needs validated algorithm.
 * - Attitude delta integration needs calibration/orientation filter validation.
 * - Audio features remain unavailable (no raw audio); keep as explicit zeros.
 */
paddle_feature_status_t paddle_feature_window_extract(
    const paddle_feature_window_t *window,
    paddle_candidate_features_t *out);

#ifdef __cplusplus
}
#endif

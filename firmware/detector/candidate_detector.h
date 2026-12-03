#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "firmware/detector/ring_buffer.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * DRAFT Phase 1 detector skeleton: threshold-crossing candidate detector.
 *
 * Purpose: identify candidate motion-event boundaries with a recall-biased
 * segmentation pass. Candidates are NOT stroke/contact truth (docs/paddle.md
 * §5, §13). The phone reclassifies/rejects candidates later.
 *
 * NOT FROZEN / TBD:
 * - Threshold values, axis choice, magnitude/energy metric, hysteresis,
 *   debounce, and pre/post windows MUST come from Phase 0 bench measurements.
 *   This skeleton intentionally contains NO verified thresholds.
 * - State machine details and boundary semantics are placeholders.
 * - Integration with flash/journal and feature extraction is TODO.
 */

typedef enum {
    PADDLE_DETECTOR_IDLE = 0,
    PADDLE_DETECTOR_ARMED,      /* above threshold / in candidate window (TBD) */
    PADDLE_DETECTOR_COOLDOWN,   /* post-event debounce/refractory (TBD) */
} paddle_detector_state_t;

typedef enum {
    PADDLE_DETECTOR_FEED_NONE = 0,           /* no boundary event */
    PADDLE_DETECTOR_FEED_CANDIDATE_READY,    /* candidate window boundary emitted */
    PADDLE_DETECTOR_FEED_INVALID,            /* bad args/config */
} paddle_detector_feed_result_t;

typedef struct {
    /*
     * TBD: all thresholds are unverified placeholders. Caller must set them
     * from Phase 0 measurements before enabling detection. A value of 0 means
     * "not configured" for threshold fields in this draft skeleton.
     */
    uint32_t accel_threshold_mg;  /* TBD */
    uint32_t gyro_threshold_mdps; /* TBD */

    /* TBD: window/debounce in sample counts; depends on selected ODR. */
    uint16_t min_samples_above;   /* TBD: debounce/confirmation count */
    uint16_t cooldown_samples;    /* TBD: refractory period after candidate */
    uint16_t pre_trigger_samples; /* TBD: samples to include before onset */
    uint16_t post_trigger_samples;/* TBD: samples to include after settling */
} paddle_candidate_detector_config_t;

typedef struct {
    uint32_t start_seq;       /* first sample seq in candidate window (TBD) */
    uint32_t end_seq;         /* last sample seq in candidate window (TBD) */
    uint32_t trigger_seq;     /* seq where threshold crossing was detected */
    uint32_t start_timestamp_us;
    uint32_t end_timestamp_us;
    uint16_t sample_count;    /* number of samples in window (TBD/saturating) */
    uint16_t quality_flags;   /* TBD: clipping/gap/truncation flags */
} paddle_candidate_window_t;

typedef struct {
    paddle_candidate_detector_config_t config;
    paddle_detector_state_t state;
    bool configured;
    uint16_t above_count;
    uint16_t cooldown_remaining;
    uint32_t trigger_seq;
    uint32_t trigger_timestamp_us;
    uint32_t window_start_seq;
    uint32_t window_start_timestamp_us;
    uint16_t window_sample_count;
} paddle_candidate_detector_t;

/* Initialize detector with zeroed state. Returns false on invalid args. */
bool paddle_candidate_detector_init(paddle_candidate_detector_t *det);

/*
 * Apply config. Returns false if args invalid or config is obviously unusable.
 * This does NOT validate thresholds against bench data - that is a Phase 0 gate.
 */
bool paddle_candidate_detector_configure(paddle_candidate_detector_t *det,
                                         const paddle_candidate_detector_config_t *cfg);

/* Reset runtime state; keeps config. */
void paddle_candidate_detector_reset(paddle_candidate_detector_t *det);

/*
 * Feed one IMU sample. This draft stub implements a minimal threshold-crossing
 * state machine skeleton; it is NOT a validated detector.
 *
 * When a candidate boundary is emitted, out_window is populated with placeholder
 * boundary metadata. Callers should treat it as draft/TBD until Phase 0/1
 * validation.
 */
paddle_detector_feed_result_t paddle_candidate_detector_feed(
    paddle_candidate_detector_t *det,
    const paddle_imu_sample_t *sample,
    paddle_candidate_window_t *out_window);

#ifdef __cplusplus
}
#endif

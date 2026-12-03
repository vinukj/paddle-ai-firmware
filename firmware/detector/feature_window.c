#include "firmware/detector/feature_window.h"

#include <string.h>

void paddle_candidate_features_init(paddle_candidate_features_t *out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    /* TBD: define explicit sentinels for unavailable fields (e.g., audio offset). */
    out->audio_imu_offset_ms = 0; /* TBD: sentinel, not a measured offset */
    out->feature_version = 0;     /* TBD: assign when extractor is implemented */
}

paddle_feature_status_t paddle_feature_window_extract(
    const paddle_feature_window_t *window,
    paddle_candidate_features_t *out) {
    if (window == NULL || out == NULL) return PADDLE_FEATURE_STATUS_INVALID_ARG;
    paddle_candidate_features_init(out);

    if (window->samples == NULL || window->sample_count == 0) {
        return PADDLE_FEATURE_STATUS_INSUFFICIENT_SAMPLES;
    }

    /*
     * DRAFT PLACEHOLDER - NO FEATURE MATH IMPLEMENTED.
     *
     * TODO/TBD before implementing:
     * - Confirm input units/scaling from Phase 0 sensor profile.
     * - Define filter/derivative/version IDs.
     * - Validate on golden fixtures and real captured windows.
     * - Preserve quality flags for clipping, gaps, and invalid fusion.
     */
    (void)window;
    return PADDLE_FEATURE_STATUS_NOT_IMPLEMENTED;
}

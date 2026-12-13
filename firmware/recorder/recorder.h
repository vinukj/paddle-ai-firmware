#pragma once
/*
 * DRAFT Phase 1 recorder pipeline skeleton (docs/paddle.md §4–§5).
 *
 * Wires: ring_buffer (pre-trigger RAM window) + candidate_detector (threshold
 * stub) + feature_window (placeholder extraction) into a draft flow that:
 *   - feeds IMU samples into the ring buffer and detector
 *   - on candidate_ready: extracts features (placeholder, NOT_IMPLEMENTED) and
 *     builds a draft paddle_candidate_event_v0_t
 *   - appends the event through a caller-owned paddle_session_file_t sink
 *     (session framing/journal API). See docs/hardware/on-flash-journal-format.md.
 *
 * Host-testable: uses RAM buffers/mocks only (no hardware/SDK). No platformio.ini
 * or src/main.cpp changes.
 *
 * NOT FROZEN / TBD (must be called out):
 * - Detector thresholds/windows are unverified (Phase 0). Config via
 *   paddle_recorder_configure_detector(); zero/invalid thresholds rejected by detector.
 * - Feature extraction is a placeholder (feature_window returns NOT_IMPLEMENTED).
 *   Event fields mapped from features are draft defaults/sentinels; quality flag
 *   PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER is set.
 * - CRC is draft placeholder (CCITT-FALSE via protocol codec, NOT protocol-final).
 * - Ring capacity / pre-post windows / timestamp mapping TBD.
 * - This is NOT a validated detector or feature pipeline.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "firmware/detector/candidate_detector.h"
#include "firmware/detector/feature_window.h"
#include "firmware/detector/ring_buffer.h"
#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/storage/session_file.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef PADDLE_RECORDER_MAX_RING_SAMPLES
#define PADDLE_RECORDER_MAX_RING_SAMPLES 512u /* TBD: derive from ODR + pre/post windows */
#endif

/* Draft recorder quality flag bits (TBD; merge with protocol quality_flags schema). */
#define PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER 0x8000u /* feature extraction NOT_IMPLEMENTED */

typedef enum {
    PADDLE_RECORDER_OK = 0,
    PADDLE_RECORDER_ERR_INVALID,
    PADDLE_RECORDER_ERR_NOT_CONFIGURED,
    PADDLE_RECORDER_ERR_NO_SINK,
    PADDLE_RECORDER_ERR_SINK,
} paddle_recorder_status_t;

typedef struct {
    /* Optional session sink (session_file framing). May be NULL for dry-run/tests. */
    paddle_session_file_t *session_file;

    /* TBD: metadata stamped into events (draft placeholders). */
    uint16_t feature_algo_version;
    uint8_t schema_version;
} paddle_recorder_output_t;

/* Real derived mic impact features (NO raw audio). Snapshot applied to next
 * extracted candidate window; caller updates from real PDM feature computation. */
typedef struct {
    bool valid;
    uint16_t envelope_peak_raw;
    uint16_t transient_energy_raw;
    int16_t imu_offset_ms;
    uint16_t post_transient_ringdown_raw;
    uint16_t pre_event_noise_raw;
} paddle_recorder_mic_features_t;

typedef struct {
    /* Ring buffer backing storage (caller-owned in struct, host-testable RAM). */
    paddle_imu_sample_t ring_storage[PADDLE_RECORDER_MAX_RING_SAMPLES];
    paddle_ring_buffer_t ring;

    /* Candidate detector (stub). */
    paddle_candidate_detector_t detector;

    /* Output config/sink. */
    paddle_recorder_output_t output;

    /* Real mic-derived impact features (no raw audio), applied to next window. */
    paddle_recorder_mic_features_t mic_features;

    /* Runtime state (draft). */
    bool initialized;
    bool detector_configured;
    uint32_t next_event_sequence; /* TBD: session/event sequencing policy */

    /* Last event/features produced (for host tests/inspection/BLE summary). */
    paddle_candidate_event_v0_t last_event;
    paddle_candidate_features_t last_features;
    bool has_last_event;
    uint32_t events_produced;
    uint32_t events_appended;
} paddle_recorder_t;

/* Initialize recorder with zeroed state and ring buffer backing store. */
bool paddle_recorder_init(paddle_recorder_t *rec);

/* Configure detector thresholds/windows (TBD, unverified). */
bool paddle_recorder_configure_detector(paddle_recorder_t *rec,
                                        const paddle_candidate_detector_config_t *cfg);

/* Attach a session_file sink for appending candidate events (optional). */
void paddle_recorder_set_session_file(paddle_recorder_t *rec, paddle_session_file_t *sf);

/* Set draft metadata used when building candidate_event_v0_t (TBD). */
void paddle_recorder_set_output_meta(paddle_recorder_t *rec, uint8_t schema_version,
                                     uint16_t feature_algo_version);

/* Set real derived mic impact features (NO raw audio). Snapshot is copied. */
void paddle_recorder_set_mic_features(paddle_recorder_t *rec,
                                      const paddle_recorder_mic_features_t *mic);

/* Reset runtime state (keeps config and sink). */
void paddle_recorder_reset(paddle_recorder_t *rec);

/*
 * Feed one IMU sample into the pipeline:
 *  - push to ring buffer
 *  - run detector
 *  - if candidate detected: build draft feature window from ring buffer, extract
 *    features (placeholder), map to draft candidate_event_v0_t, append to sink if set
 *
 * Returns PADDLE_RECORDER_OK when sample is consumed (including when a candidate
 * was produced/appended). Candidate production is observable via events_produced
 * and last_event/has_last_event.
 */
paddle_recorder_status_t paddle_recorder_feed_sample(paddle_recorder_t *rec,
                                                     const paddle_imu_sample_t *sample);

/* Build a draft candidate_event_v0_t from a candidate window + features.
 * CRC is computed by codec (CCITT-FALSE placeholder, DRAFT/TBD). */
void paddle_recorder_build_event(const paddle_recorder_t *rec,
                                 const paddle_candidate_window_t *window,
                                 const paddle_candidate_features_t *features,
                                 paddle_candidate_event_v0_t *out_event);

#ifdef __cplusplus
}
#endif

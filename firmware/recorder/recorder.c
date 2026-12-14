/*
 * DRAFT Phase 1 recorder pipeline skeleton (docs/paddle.md §4–§5).
 *
 * NOT FROZEN / TBD:
 * - Thresholds/windows: Phase 0 bench measurements required.
 * - Feature extraction: placeholder only (feature_window returns NOT_IMPLEMENTED).
 * - CRC: CCITT-FALSE placeholder via protocol codec (NOT protocol-final).
 * - Ring buffer pre/post window extraction is draft; detector currently emits
 *   boundary metadata only, so this skeleton copies available ring samples by seq.
 * - Timestamp mapping (us->ms) and duration computation are draft.
 */

#include "firmware/recorder/recorder.h"

#include <string.h>

static uint16_t clamp_u16_u32(uint32_t v) {
    return v > 0xFFFFu ? 0xFFFFu : (uint16_t)v;
}

static int16_t clamp_i16_i32(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

bool paddle_recorder_init(paddle_recorder_t *rec) {
    if (rec == NULL) return false;
    memset(rec, 0, sizeof(*rec));
    if (!paddle_ring_buffer_init(&rec->ring, rec->ring_storage, PADDLE_RECORDER_MAX_RING_SAMPLES)) {
        return false;
    }
    if (!paddle_candidate_detector_init(&rec->detector)) {
        return false;
    }
    rec->initialized = true;
    rec->output.schema_version = 0; /* DRAFT/TBD */
    rec->output.feature_algo_version = 0; /* DRAFT/TBD */
    return true;
}

bool paddle_recorder_configure_detector(paddle_recorder_t *rec,
                                        const paddle_candidate_detector_config_t *cfg) {
    if (rec == NULL || !rec->initialized) return false;
    /* Thresholds are DRAFT/TBD; validation of values is Phase 0 gate. */
    if (!paddle_candidate_detector_configure(&rec->detector, cfg)) {
        rec->detector_configured = false;
        return false;
    }
    rec->detector_configured = true;
    return true;
}

void paddle_recorder_set_session_file(paddle_recorder_t *rec, paddle_session_file_t *sf) {
    if (rec == NULL) return;
    rec->output.session_file = sf;
}

void paddle_recorder_set_output_meta(paddle_recorder_t *rec, uint8_t schema_version,
                                     uint16_t feature_algo_version) {
    if (rec == NULL) return;
    rec->output.schema_version = schema_version;
    rec->output.feature_algo_version = feature_algo_version;
}

void paddle_recorder_set_mic_features(paddle_recorder_t *rec,
                                      const paddle_recorder_mic_features_t *mic) {
    if (rec == NULL || mic == NULL) return;
    rec->mic_features = *mic;
}

void paddle_recorder_reset(paddle_recorder_t *rec) {
    if (rec == NULL || !rec->initialized) return;
    paddle_ring_buffer_reset(&rec->ring);
    paddle_candidate_detector_reset(&rec->detector);
    rec->next_event_sequence = 0;
    rec->has_last_event = false;
    rec->events_produced = 0;
    rec->events_appended = 0;
    memset(&rec->last_event, 0, sizeof(rec->last_event));
    memset(&rec->last_features, 0, sizeof(rec->last_features));
}

void paddle_recorder_build_event(const paddle_recorder_t *rec,
                                 const paddle_candidate_window_t *window,
                                 const paddle_candidate_features_t *features,
                                 paddle_candidate_event_v0_t *out_event) {
    if (out_event == NULL) return;
    memset(out_event, 0, sizeof(*out_event));

    out_event->schema_version = rec ? rec->output.schema_version : 0; /* DRAFT/TBD */
    out_event->event_flags = 0; /* DRAFT/TBD */
    out_event->event_sequence = rec ? rec->next_event_sequence : 0;

    if (window != NULL) {
        /* DRAFT/TBD: timestamp_us -> ms mapping, wrap/epoch policy TBD. */
        out_event->event_start_ms = window->start_timestamp_us / 1000u;
        uint32_t dur_ms = 0;
        if (window->end_timestamp_us >= window->start_timestamp_us) {
            dur_ms = (window->end_timestamp_us - window->start_timestamp_us) / 1000u;
        }
        out_event->total_event_duration_ms = clamp_u16_u32(dur_ms);
        out_event->quality_flags = window->quality_flags;
    }

    if (features != NULL) {
        /* DRAFT/TBD: direct field mapping; units/scales are placeholders. */
        out_event->preparation_duration_ms = features->preparation_duration_ms;
        out_event->forward_phase_duration_ms = features->forward_duration_ms;
        out_event->follow_through_duration_ms = features->follow_through_duration_ms;
        for (int i = 0; i < 3; ++i) {
            out_event->peak_gyro_xyz[i] = clamp_i16_i32(features->peak_gyro_mdps[i]);
            out_event->peak_accel_xyz[i] = features->peak_accel_mg[i];
            out_event->gyro_rms_xyz[i] = features->gyro_rms_mdps[i] > 0xFFFFu ? 0xFFFFu : (uint16_t)features->gyro_rms_mdps[i];
            out_event->accel_rms_xyz[i] = features->accel_rms_mg[i];
            out_event->attitude_delta_xyz[i] = features->attitude_delta_deg_x10[i];
        }
        out_event->peak_jerk_proxy_raw = features->peak_jerk_proxy;
        out_event->audio_envelope_peak_raw = features->audio_envelope_peak;
        out_event->audio_transient_band_energy_raw = features->audio_transient_energy;
        out_event->audio_imu_transient_offset_ms = features->audio_imu_offset_ms;
        out_event->post_transient_ringdown_raw = features->post_transient_ringdown;
        out_event->pre_event_noise_energy_raw = features->pre_event_noise;
        out_event->quality_flags |= features->quality_flags;
    }

    /* CRC is computed by paddle_candidate_event_v0_encode (CCITT-FALSE placeholder, DRAFT/TBD). */
    out_event->crc16 = 0;
}

/*
 * Draft helper: copy samples in [start_seq,end_seq] from ring buffer into a
 * contiguous window. Returns number of samples copied. TBD: handle seq wrap,
 * missing samples, and use detector-provided pre/post extension.
 */
static size_t recorder_copy_window_samples(const paddle_ring_buffer_t *rb,
                                           uint32_t start_seq, uint32_t end_seq,
                                           paddle_imu_sample_t *out, size_t out_cap) {
    if (rb == NULL || out == NULL || out_cap == 0) return 0;
    size_t n = paddle_ring_buffer_count(rb);
    size_t copied = 0;
    for (size_t i = 0; i < n && copied < out_cap; ++i) {
        paddle_imu_sample_t s;
        if (!paddle_ring_buffer_peek(rb, i, &s)) continue;
        if (s.seq < start_seq) continue;
        if (s.seq > end_seq) break; /* ring is in chronological order */
        out[copied++] = s;
    }
    return copied;
}

paddle_recorder_status_t paddle_recorder_feed_sample(paddle_recorder_t *rec,
                                                     const paddle_imu_sample_t *sample) {
    if (rec == NULL || sample == NULL) return PADDLE_RECORDER_ERR_INVALID;
    if (!rec->initialized) return PADDLE_RECORDER_ERR_INVALID;
    if (!rec->detector_configured) return PADDLE_RECORDER_ERR_NOT_CONFIGURED;

    /* 1) Push to pre-trigger ring buffer (RAM). */
    (void)paddle_ring_buffer_push(&rec->ring, sample);

    /* 2) Run threshold-crossing candidate detector (stub, thresholds TBD). */
    paddle_candidate_window_t window;
    paddle_detector_feed_result_t det_res =
        paddle_candidate_detector_feed(&rec->detector, sample, &window);
    if (det_res == PADDLE_DETECTOR_FEED_INVALID) {
        return PADDLE_RECORDER_ERR_INVALID;
    }
    if (det_res != PADDLE_DETECTOR_FEED_CANDIDATE_READY) {
        return PADDLE_RECORDER_OK;
    }

    /* 3) Build draft feature window from ring buffer samples (TBD pre/post).
     * Static: 512 samples * 24B = 12KB must NOT live on the task stack
     * (loop task stack is only 4KB on this core; stack alloc overflows
     * and crashes the device on the first detected candidate).
     * feed_sample is only called from the single loop task. */
    static paddle_imu_sample_t window_samples[PADDLE_RECORDER_MAX_RING_SAMPLES];
    size_t window_count = recorder_copy_window_samples(
        &rec->ring, window.start_seq, window.end_seq,
        window_samples, PADDLE_RECORDER_MAX_RING_SAMPLES);

    paddle_feature_window_t fw;
    memset(&fw, 0, sizeof(fw));
    fw.start_seq = window.start_seq;
    fw.end_seq = window.end_seq;
    fw.trigger_seq = window.trigger_seq;
    fw.start_timestamp_us = window.start_timestamp_us;
    fw.end_timestamp_us = window.end_timestamp_us;
    fw.samples = window_samples;
    fw.sample_count = window_count;
    /* Real derived mic impact features (no raw audio). */
    if (rec->mic_features.valid) {
        fw.audio_features_valid = true;
        fw.audio_envelope_peak_raw = rec->mic_features.envelope_peak_raw;
        fw.audio_transient_energy_raw = rec->mic_features.transient_energy_raw;
        fw.audio_imu_offset_ms = rec->mic_features.imu_offset_ms;
        fw.post_transient_ringdown_raw = rec->mic_features.post_transient_ringdown_raw;
        fw.pre_event_noise_raw = rec->mic_features.pre_event_noise_raw;
    }

    /* 4) Extract real deterministic features from the window samples. */
    paddle_candidate_features_t features;
    paddle_feature_status_t feat_st = paddle_feature_window_extract(&fw, &features);
    if (feat_st == PADDLE_FEATURE_STATUS_INVALID_ARG) {
        return PADDLE_RECORDER_ERR_INVALID;
    }
    /* If extraction cannot compute (insufficient/legacy not-implemented), keep
     * zeroed features but mark placeholder quality flag explicitly (no fake values). */
    if (feat_st == PADDLE_FEATURE_STATUS_NOT_IMPLEMENTED ||
        feat_st == PADDLE_FEATURE_STATUS_INSUFFICIENT_SAMPLES) {
        features.quality_flags |= PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER;
    }

    /* Detect window truncation: requested pre/post samples not fully present. */
    {
        const paddle_candidate_detector_config_t *dcfg = &rec->detector.config;
        uint32_t want_pre = dcfg->pre_trigger_samples;
        uint32_t want_post = dcfg->post_trigger_samples;
        uint32_t have_pre = (window.trigger_seq >= window.start_seq) ? (window.trigger_seq - window.start_seq) : 0;
        uint32_t have_post = (window.end_seq >= window.trigger_seq) ? (window.end_seq - window.trigger_seq) : 0;
        bool missing_pre = want_pre > 0 && have_pre < want_pre;
        bool missing_post = want_post > 0 && have_post < want_post;
        bool missing_samples = (window_count == 0) ||
            (window_samples[0].seq > window.start_seq) ||
            (window_samples[window_count - 1].seq < window.end_seq);
        if (missing_pre || missing_post || missing_samples) {
            features.quality_flags |= PADDLE_FEATURE_QF_WINDOW_TRUNCATED;
        }
    }

    /* 5) Map to draft candidate_event_v0_t (CRC placeholder via codec on append/encode). */
    paddle_candidate_event_v0_t ev;
    paddle_recorder_build_event(rec, &window, &features, &ev);
    rec->last_features = features;
    rec->last_event = ev;
    rec->has_last_event = true;
    rec->events_produced++;
    rec->next_event_sequence++; /* DRAFT/TBD: advance even if sink append fails */

    /* 6) Append through session_file/journal API where appropriate. */
    if (rec->output.session_file != NULL) {
        paddle_journal_status_t js = paddle_session_file_append_event(rec->output.session_file, &ev);
        if (js != PADDLE_JOURNAL_OK) {
            /* Event produced but not appended; caller can inspect last_event. */
            return PADDLE_RECORDER_ERR_SINK;
        }
        rec->events_appended++;
    }

    return PADDLE_RECORDER_OK;
}

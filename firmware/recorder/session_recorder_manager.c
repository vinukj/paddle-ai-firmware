/*
 * DRAFT / TBD — Phase 1 session recorder manager (host-testable skeleton).
 *
 * Integrates existing draft APIs:
 * - recorder: sample feed -> ring buffer/detector/feature-placeholder -> candidate_event_v0
 * - session_file: framed header/event/checkpoint/trailer records in caller-owned buffer
 * - candidate_event_v0 / session_header_v0 / session_trailer_v0 codecs
 *
 * NOT hardware-validated. NOT protocol-final. CRC/digest/checkpoint semantics are
 * placeholders; detector thresholds/windows/features are TBD.
 */

#include "firmware/recorder/session_recorder_manager.h"

#include <string.h>

static paddle_session_recorder_status_t status_from_journal(paddle_journal_status_t st) {
    return (st == PADDLE_JOURNAL_OK) ? PADDLE_SESSION_RECORDER_OK
                                     : PADDLE_SESSION_RECORDER_ERR_STORAGE;
}

static paddle_session_recorder_status_t status_from_recorder(paddle_recorder_status_t st) {
    switch (st) {
        case PADDLE_RECORDER_OK:
            return PADDLE_SESSION_RECORDER_OK;
        case PADDLE_RECORDER_ERR_INVALID:
        case PADDLE_RECORDER_ERR_NOT_CONFIGURED:
            return PADDLE_SESSION_RECORDER_ERR_RECORDER;
        case PADDLE_RECORDER_ERR_NO_SINK:
        case PADDLE_RECORDER_ERR_SINK:
            return PADDLE_SESSION_RECORDER_ERR_STORAGE;
        default:
            return PADDLE_SESSION_RECORDER_ERR_RECORDER;
    }
}

static void set_status(paddle_session_recorder_manager_t *mgr,
                       paddle_session_recorder_status_t st) {
    if (mgr != NULL) mgr->last_status = st;
}

bool paddle_session_recorder_manager_init(paddle_session_recorder_manager_t *mgr) {
    if (mgr == NULL) return false;
    memset(mgr, 0, sizeof(*mgr));
    if (!paddle_recorder_init(&mgr->recorder)) {
        mgr->state = PADDLE_SESSION_RECORDER_ERROR;
        mgr->last_status = PADDLE_SESSION_RECORDER_ERR_RECORDER;
        return false;
    }
    mgr->initialized = true;
    mgr->state = PADDLE_SESSION_RECORDER_IDLE;
    mgr->last_status = PADDLE_SESSION_RECORDER_OK;

    /* Draft defaults (TBD): caller should override via set_config before start. */
    memcpy(mgr->config.header.header_magic, "PDSH", 4);
    mgr->config.header.record_size_bytes = PADDLE_CE_V0_SIZE;
    memcpy(mgr->config.trailer.trailer_magic, "PDST", 4);
    return true;
}

paddle_session_recorder_status_t paddle_session_recorder_manager_attach_session_file(
    paddle_session_recorder_manager_t *mgr, paddle_session_file_t *sf) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (sf == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }
    mgr->session_file = sf;
    paddle_recorder_set_session_file(&mgr->recorder, sf);
    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

paddle_session_recorder_status_t paddle_session_recorder_manager_configure_detector(
    paddle_session_recorder_manager_t *mgr, const paddle_candidate_detector_config_t *cfg) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (cfg == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }
    if (!paddle_recorder_configure_detector(&mgr->recorder, cfg)) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_RECORDER);
        return PADDLE_SESSION_RECORDER_ERR_RECORDER;
    }
    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

paddle_session_recorder_status_t paddle_session_recorder_manager_set_config(
    paddle_session_recorder_manager_t *mgr, const paddle_session_recorder_config_t *cfg) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (cfg == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }
    mgr->config = *cfg;
    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

static void apply_header_defaults(paddle_session_header_v0_t *hdr) {
    /* DRAFT/TBD: enforce required magic/record size; leave other fields caller-owned. */
    memcpy(hdr->header_magic, "PDSH", 4);
    if (hdr->record_size_bytes == 0) {
        hdr->record_size_bytes = PADDLE_CE_V0_SIZE;
    }
}

static void apply_trailer_defaults(paddle_session_trailer_v0_t *tr,
                                   const paddle_session_header_v0_t *hdr) {
    /* DRAFT/TBD: enforce required magic and copy session identity from header. */
    memcpy(tr->trailer_magic, "PDST", 4);
    if (hdr != NULL) {
        memcpy(tr->device_session_uuid, hdr->device_session_uuid, sizeof(tr->device_session_uuid));
        if (tr->schema_version == 0) tr->schema_version = hdr->schema_version;
    }
}

paddle_session_recorder_status_t paddle_session_recorder_manager_start(
    paddle_session_recorder_manager_t *mgr) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (mgr->session_file == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }
    if (mgr->state == PADDLE_SESSION_RECORDER_RECORDING) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_STATE);
        return PADDLE_SESSION_RECORDER_ERR_STATE;
    }
    if (mgr->session_file->header_written) {
        /* DRAFT/TBD: starting over an existing header is not supported by this skeleton.
         * Use recover() for existing buffers or reinit with a fresh buffer. */
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_STATE);
        return PADDLE_SESSION_RECORDER_ERR_STATE;
    }

    apply_header_defaults(&mgr->config.header);
    /* Real device clock metadata (when provided by caller). */
    if (mgr->config.session_start_unix_ms != 0) {
        mgr->config.header.session_start_unix_ms = mgr->config.session_start_unix_ms;
    }
    mgr->config.header.event_count = 0;

    /* Reset recorder runtime counters but keep detector config/sink attachment. */
    paddle_recorder_reset(&mgr->recorder);
    paddle_recorder_set_session_file(&mgr->recorder, mgr->session_file);
    paddle_recorder_set_output_meta(&mgr->recorder,
                                    mgr->config.header.schema_version,
                                    mgr->config.header.feature_algo_version);

    paddle_journal_status_t js = paddle_session_file_write_header(mgr->session_file, &mgr->config.header);
    if (js != PADDLE_JOURNAL_OK) {
        mgr->state = PADDLE_SESSION_RECORDER_ERROR;
        set_status(mgr, status_from_journal(js));
        return mgr->last_status;
    }

    mgr->state = PADDLE_SESSION_RECORDER_RECORDING;
    mgr->samples_fed = 0;
    mgr->samples_since_checkpoint = 0;
    mgr->checkpoints_written = 0;
    mgr->trailer_written = false;
    mgr->session_start_mono_ms = mgr->config.session_start_mono_ms;
    mgr->last_sample_mono_ms = mgr->config.session_start_mono_ms;
    mgr->session_duration_ms = 0;
    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

paddle_session_recorder_status_t paddle_session_recorder_manager_feed_sample(
    paddle_session_recorder_manager_t *mgr, const paddle_imu_sample_t *sample) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (sample == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }
    if (mgr->state != PADDLE_SESSION_RECORDER_RECORDING &&
        mgr->state != PADDLE_SESSION_RECORDER_RECOVERED) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_STATE);
        return PADDLE_SESSION_RECORDER_ERR_STATE;
    }
    /* DRAFT/TBD: RECOVERED sessions require detector reconfiguration after reboot;
     * feeding promotes state to RECORDING so checkpoint/stop behave normally. */
    if (mgr->state == PADDLE_SESSION_RECORDER_RECOVERED) {
        mgr->state = PADDLE_SESSION_RECORDER_RECORDING;
    }

    paddle_recorder_status_t rs = paddle_recorder_feed_sample(&mgr->recorder, sample);
    if (rs != PADDLE_RECORDER_OK) {
        /* DRAFT/TBD: sink errors leave recorder event produced but not appended; surface status. */
        paddle_session_recorder_status_t mapped = status_from_recorder(rs);
        if (mapped != PADDLE_SESSION_RECORDER_OK) {
            mgr->state = (rs == PADDLE_RECORDER_ERR_SINK) ? PADDLE_SESSION_RECORDER_ERROR
                                                          : mgr->state;
        }
        set_status(mgr, mapped);
        return mapped;
    }

    mgr->samples_fed++;
    mgr->samples_since_checkpoint++;

    /* Real duration from device monotonic sample timestamps/counters. */
    {
        uint32_t sample_mono_ms = sample->timestamp_us / 1000u;
        if (mgr->samples_fed == 1) {
            if (mgr->session_start_mono_ms == 0) mgr->session_start_mono_ms = sample_mono_ms;
            mgr->last_sample_mono_ms = sample_mono_ms;
            mgr->session_duration_ms = 0;
        } else if (sample_mono_ms >= mgr->session_start_mono_ms) {
            mgr->last_sample_mono_ms = sample_mono_ms;
            mgr->session_duration_ms = sample_mono_ms - mgr->session_start_mono_ms;
        }
    }

    if (mgr->config.checkpoint_interval_samples > 0 &&
        mgr->samples_since_checkpoint >= mgr->config.checkpoint_interval_samples) {
        paddle_session_recorder_status_t cs = paddle_session_recorder_manager_checkpoint(mgr);
        if (cs != PADDLE_SESSION_RECORDER_OK) {
            return cs; /* checkpoint sets last_status/state as needed */
        }
    }

    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

paddle_session_recorder_status_t paddle_session_recorder_manager_checkpoint(
    paddle_session_recorder_manager_t *mgr) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (mgr->session_file == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }
    if (mgr->state != PADDLE_SESSION_RECORDER_RECORDING &&
        mgr->state != PADDLE_SESSION_RECORDER_RECOVERED) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_STATE);
        return PADDLE_SESSION_RECORDER_ERR_STATE;
    }
    if (mgr->state == PADDLE_SESSION_RECORDER_RECOVERED) {
        mgr->state = PADDLE_SESSION_RECORDER_RECORDING;
    }

    paddle_journal_status_t js = paddle_session_file_checkpoint(mgr->session_file,
                                                                mgr->config.checkpoint_flags);
    if (js != PADDLE_JOURNAL_OK) {
        mgr->state = PADDLE_SESSION_RECORDER_ERROR;
        set_status(mgr, status_from_journal(js));
        return mgr->last_status;
    }

    mgr->checkpoints_written++;
    mgr->samples_since_checkpoint = 0;
    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

paddle_session_recorder_status_t paddle_session_recorder_manager_stop(
    paddle_session_recorder_manager_t *mgr) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (mgr->session_file == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }
    if (mgr->state != PADDLE_SESSION_RECORDER_RECORDING &&
        mgr->state != PADDLE_SESSION_RECORDER_RECOVERED) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_STATE);
        return PADDLE_SESSION_RECORDER_ERR_STATE;
    }
    if (mgr->session_file->trailer_written) {
        mgr->state = PADDLE_SESSION_RECORDER_STOPPED;
        mgr->trailer_written = true;
        set_status(mgr, PADDLE_SESSION_RECORDER_OK);
        return PADDLE_SESSION_RECORDER_OK;
    }

    paddle_session_file_info_t info;
    paddle_journal_status_t js = paddle_session_file_get_info(mgr->session_file, &info);
    if (js != PADDLE_JOURNAL_OK) {
        set_status(mgr, status_from_journal(js));
        return mgr->last_status;
    }

    paddle_session_trailer_v0_t tr = mgr->config.trailer;
    apply_trailer_defaults(&tr, &mgr->config.header);
    tr.final_event_count = info.event_count;
    mgr->config.header.event_count = info.event_count;
    if (mgr->session_file->has_first_event_seq) {
        tr.first_event_seq = mgr->session_file->first_event_seq;
        tr.last_event_seq = mgr->session_file->last_event_seq;
    } else {
        tr.first_event_seq = 0;
        tr.last_event_seq = 0;
    }
    if (tr.session_status == 0) {
        tr.session_status = 1; /* DRAFT/TBD: 1 = completed/closed */
    }
    /* DRAFT/TBD: session_bytes includes trailer frame after write; compute best-effort. */
    tr.session_bytes = info.write_pos + PADDLE_SESSION_FRAME_OVERHEAD + PADDLE_ST_V0_SIZE;

    js = paddle_session_file_write_trailer(mgr->session_file, &tr);
    if (js != PADDLE_JOURNAL_OK) {
        mgr->state = PADDLE_SESSION_RECORDER_ERROR;
        set_status(mgr, status_from_journal(js));
        return mgr->last_status;
    }

    mgr->config.trailer = tr;
    mgr->trailer_written = true;
    mgr->state = PADDLE_SESSION_RECORDER_STOPPED;
    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

paddle_session_recorder_status_t paddle_session_recorder_manager_recover(
    paddle_session_recorder_manager_t *mgr) {
    if (mgr == NULL || !mgr->initialized) return PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED;
    if (mgr->session_file == NULL) {
        set_status(mgr, PADDLE_SESSION_RECORDER_ERR_INVALID);
        return PADDLE_SESSION_RECORDER_ERR_INVALID;
    }

    paddle_journal_status_t js = paddle_session_file_recover(mgr->session_file);
    if (js != PADDLE_JOURNAL_OK) {
        mgr->state = PADDLE_SESSION_RECORDER_ERROR;
        set_status(mgr, status_from_journal(js));
        return mgr->last_status;
    }

    paddle_session_file_info_t info;
    js = paddle_session_file_get_info(mgr->session_file, &info);
    if (js != PADDLE_JOURNAL_OK) {
        mgr->state = PADDLE_SESSION_RECORDER_ERROR;
        set_status(mgr, status_from_journal(js));
        return mgr->last_status;
    }

    /* DRAFT/TBD: synchronize recorder sink and sequence counters to recovered session_file.
     * Detector configuration is NOT recovered; caller must reconfigure before feeding samples
     * into an active recovered session. */
    paddle_recorder_set_session_file(&mgr->recorder, mgr->session_file);
    mgr->recorder.next_event_sequence = info.next_sequence;
    mgr->recorder.events_appended = info.event_count;
    mgr->recorder.events_produced = info.event_count;
    mgr->recorder.has_last_event = false;

    mgr->trailer_written = info.trailer_written;
    if (info.trailer_written) {
        mgr->state = PADDLE_SESSION_RECORDER_STOPPED;
    } else if (info.header_written || info.event_count > 0 || info.write_pos > 0) {
        mgr->state = PADDLE_SESSION_RECORDER_RECOVERED;
    } else {
        mgr->state = PADDLE_SESSION_RECORDER_IDLE;
    }

    set_status(mgr, PADDLE_SESSION_RECORDER_OK);
    return PADDLE_SESSION_RECORDER_OK;
}

paddle_session_recorder_state_t paddle_session_recorder_manager_state(
    const paddle_session_recorder_manager_t *mgr) {
    if (mgr == NULL) return PADDLE_SESSION_RECORDER_ERROR;
    return mgr->state;
}

const paddle_recorder_t *paddle_session_recorder_manager_recorder(
    const paddle_session_recorder_manager_t *mgr) {
    if (mgr == NULL) return NULL;
    return &mgr->recorder;
}
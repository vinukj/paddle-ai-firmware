#pragma once
/*
 * DRAFT / TBD — Phase 1 session recorder manager (host-testable skeleton).
 *
 * Coordinates session lifecycle around existing draft modules:
 * - recorder (ring buffer + candidate detector + feature placeholder + event build)
 * - session_file (header/event/checkpoint/trailer framing over caller-owned buffer)
 * - candidate_event_v0 / session_header_v0 / session_trailer_v0 draft codecs
 *
 * Scope (DRAFT/TBD, NOT hardware-validated, NOT protocol-final):
 * - start session: initialize recorder + write draft session header
 * - feed IMU samples: delegate to recorder pipeline, append events via session_file sink
 * - periodic checkpoint: explicit or sample-interval driven checkpoint commit
 * - stop/finalize: write draft session trailer with recovered/session counts
 * - recover state: scan session_file buffer and restore manager state
 *
 * Intentional limits / TBD:
 * - No flash erase/program IO; session_file operates on caller-owned RAM/buffer.
 * - CRC/digest/checkpoint formats are placeholders (NOT protocol-final).
 * - Detector thresholds/windows/feature extraction are placeholders/unverified.
 * - Session identity/time/source metadata policy is caller-supplied draft input.
 * - No platformio.ini / src/main.cpp changes.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "firmware/protocol/session_header_v0.h"
#include "firmware/protocol/session_trailer_v0.h"
#include "firmware/recorder/recorder.h"
#include "firmware/storage/session_file.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PADDLE_SESSION_RECORDER_IDLE = 0,      /* initialized, no active recording session */
    PADDLE_SESSION_RECORDER_RECORDING,     /* header written, accepting samples */
    PADDLE_SESSION_RECORDER_STOPPED,       /* trailer written/finalized (DRAFT/TBD) */
    PADDLE_SESSION_RECORDER_RECOVERED,     /* recovered from buffer; may be active/dirty or finalized */
    PADDLE_SESSION_RECORDER_ERROR          /* unrecoverable manager error (DRAFT/TBD) */
} paddle_session_recorder_state_t;

typedef enum {
    PADDLE_SESSION_RECORDER_OK = 0,
    PADDLE_SESSION_RECORDER_ERR_INVALID,
    PADDLE_SESSION_RECORDER_ERR_STATE,
    PADDLE_SESSION_RECORDER_ERR_NOT_INITIALIZED,
    PADDLE_SESSION_RECORDER_ERR_STORAGE,
    PADDLE_SESSION_RECORDER_ERR_RECORDER,
} paddle_session_recorder_status_t;

typedef struct {
    /* Draft session metadata template/input. Caller fills known fields before start.
     * Manager sets/overrides required draft fields (magic, record size, CRC via codec). */
    paddle_session_header_v0_t header;

    /* Draft trailer template/input. Manager overwrites counts/UUID/status on finalize. */
    paddle_session_trailer_v0_t trailer;

    /* Optional periodic checkpoint interval in fed samples (0 = disabled). DRAFT/TBD. */
    uint32_t checkpoint_interval_samples;

    /* Checkpoint flags passed to session_file_checkpoint (DRAFT/TBD). */
    uint8_t checkpoint_flags;

    /* Optional real device clock metadata (set by caller from device clock/counters). */
    uint64_t session_start_unix_ms; /* 0 = leave as-is from header template */
    uint32_t session_start_mono_ms; /* monotonic ms counter at session start (0 if unknown) */
} paddle_session_recorder_config_t;

typedef struct {
    bool initialized;
    paddle_session_recorder_state_t state;
    paddle_session_recorder_status_t last_status;

    paddle_session_file_t *session_file; /* caller-owned, buffer-backed */
    paddle_recorder_t recorder;          /* existing draft recorder pipeline */

    paddle_session_recorder_config_t config;
    uint32_t samples_fed;
    uint32_t samples_since_checkpoint;
    uint32_t checkpoints_written;
    bool trailer_written;

    /* Real session timing metadata (from device monotonic clock/counters). */
    uint32_t session_start_mono_ms;
    uint32_t last_sample_mono_ms;
    uint32_t session_duration_ms; /* updated on feed/stop; 0 if unknown */
} paddle_session_recorder_manager_t;

/* Initialize manager state. Does not touch session_file buffer contents. */
bool paddle_session_recorder_manager_init(paddle_session_recorder_manager_t *mgr);

/* Attach caller-owned session_file (RAM/mock-flash-backed buffer). */
paddle_session_recorder_status_t paddle_session_recorder_manager_attach_session_file(
    paddle_session_recorder_manager_t *mgr, paddle_session_file_t *sf);

/* Configure detector thresholds/windows (DRAFT/TBD, unverified). */
paddle_session_recorder_status_t paddle_session_recorder_manager_configure_detector(
    paddle_session_recorder_manager_t *mgr, const paddle_candidate_detector_config_t *cfg);

/* Set session/config templates and checkpoint policy (DRAFT/TBD). */
paddle_session_recorder_status_t paddle_session_recorder_manager_set_config(
    paddle_session_recorder_manager_t *mgr, const paddle_session_recorder_config_t *cfg);

/*
 * Start a session: writes draft session header into attached session_file and
 * arms recorder sink. Fails if session_file is not in a writable pre-header state.
 */
paddle_session_recorder_status_t paddle_session_recorder_manager_start(
    paddle_session_recorder_manager_t *mgr);

/*
 * Feed one IMU sample. Delegates to recorder pipeline; recorder may append
 * candidate_event_v0 records through session_file sink. If checkpoint_interval_samples
 * is set, manager commits a periodic checkpoint after configured sample count.
 */
paddle_session_recorder_status_t paddle_session_recorder_manager_feed_sample(
    paddle_session_recorder_manager_t *mgr, const paddle_imu_sample_t *sample);

/* Force a checkpoint commit (DRAFT/TBD). Valid while recording. */
paddle_session_recorder_status_t paddle_session_recorder_manager_checkpoint(
    paddle_session_recorder_manager_t *mgr);

/*
 * Stop/finalize: writes draft session trailer with counts derived from session_file.
 * Marks manager STOPPED on success. DRAFT/TBD: does not erase/close flash.
 */
paddle_session_recorder_status_t paddle_session_recorder_manager_stop(
    paddle_session_recorder_manager_t *mgr);

/*
 * Recover state from attached session_file buffer. Calls session_file_recover(),
 * restores manager counters/state, and synchronizes recorder sequence to avoid
 * colliding event_sequence values after reboot/recovery (DRAFT/TBD policy).
 */
paddle_session_recorder_status_t paddle_session_recorder_manager_recover(
    paddle_session_recorder_manager_t *mgr);

paddle_session_recorder_state_t paddle_session_recorder_manager_state(
    const paddle_session_recorder_manager_t *mgr);

const paddle_recorder_t *paddle_session_recorder_manager_recorder(
    const paddle_session_recorder_manager_t *mgr);

#ifdef __cplusplus
}
#endif
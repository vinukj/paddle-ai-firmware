/*
 * DRAFT / TBD — Host cc end-to-end integration test:
 * Session recorder manager writes header/events/trailer into a RAM session_file
 * buffer, then BLE transfer stubs attach the session_file source and serve
 * chunks/commit/delete flow.
 *
 * Scope (DRAFT/TBD, NOT protocol-final, NOT hardware-validated):
 * - Uses existing draft APIs only (session_recorder_manager, session_file,
 *   candidate_event_v0/session_header_v0/session_trailer_v0 codecs, BLE stubs).
 * - RAM-backed session_file buffer (no flash IO).
 * - Detector thresholds/windows/feature extraction are placeholders/TBD.
 * - CRC/digest/checkpoint semantics are placeholders; NOT protocol-final.
 * - BLE UUIDs/layouts/MTU/auth/ACK semantics are draft stubs.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/recorder/session_recorder_manager.c \
 *     firmware/recorder/recorder.c \
 *     firmware/detector/ring_buffer.c \
 *     firmware/detector/candidate_detector.c \
 *     firmware/detector/feature_window.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     firmware/tests/test_session_recorder_ble_e2e.c \
 *     -o /tmp/test_session_recorder_ble_e2e && /tmp/test_session_recorder_ble_e2e
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"
#include "firmware/recorder/session_recorder_manager.h"
#include "firmware/storage/session_file.h"

static paddle_imu_sample_t make_sample(uint32_t seq, uint32_t ts_us, int16_t accel_z_mg) {
    paddle_imu_sample_t s;
    memset(&s, 0, sizeof(s));
    s.seq = seq;
    s.timestamp_us = ts_us;
    s.accel_mg[2] = accel_z_mg; /* DRAFT/TBD: axis meaning depends on mount/profile */
    return s;
}

static void fill_session_id(uint8_t id[PADDLE_BLE_SESSION_ID_LEN], uint8_t seed) {
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) {
        id[i] = (uint8_t)(seed + (uint8_t)i);
    }
}

static void fill_draft_config(paddle_session_recorder_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    memcpy(cfg->header.header_magic, "PDSH", 4);
    cfg->header.header_version = 0; /* DRAFT/TBD */
    cfg->header.schema_version = 0;
    cfg->header.protocol_version = 0;
    memcpy(cfg->header.firmware_version, "draft-e2e-0.0.1", 15);
    cfg->header.imu_accel_range_g = 16;
    cfg->header.imu_gyro_range_dps = 2000;
    cfg->header.imu_odr_hz = 200;
    cfg->header.accel_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    cfg->header.gyro_scale_q16 = 1u << 16;
    cfg->header.accel_rms_scale_q16 = 1u << 16;
    cfg->header.gyro_rms_scale_q16 = 1u << 16;
    cfg->header.jerk_scale_q16 = 1u << 16;
    cfg->header.attitude_delta_scale_q16 = 1u << 16;
    cfg->header.audio_env_scale_q8 = 256;
    cfg->header.audio_transient_scale_q8 = 256;
    cfg->header.audio_ringdown_scale_q8 = 256;
    cfg->header.audio_noise_scale_q8 = 256;
    memcpy(cfg->header.calibration_id, "cal-e2e-draft-01", 16);
    cfg->header.session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    memset(cfg->header.device_session_uuid, 0xC3, sizeof(cfg->header.device_session_uuid));
    cfg->header.record_size_bytes = PADDLE_CE_V0_SIZE;

    memcpy(cfg->trailer.trailer_magic, "PDST", 4);
    cfg->trailer.trailer_version = 0; /* DRAFT/TBD */
    cfg->trailer.schema_version = 0;
    cfg->trailer.session_status = 1; /* DRAFT/TBD: completed */
    cfg->checkpoint_interval_samples = 0;
    cfg->checkpoint_flags = 0;
}

static void configure_tbd_detector(paddle_session_recorder_manager_t *mgr) {
    paddle_candidate_detector_config_t det;
    memset(&det, 0, sizeof(det));
    det.accel_threshold_mg = 1500; /* DRAFT/TBD: test-only, not bench-validated */
    det.gyro_threshold_mdps = 0;   /* DRAFT/TBD */
    det.min_samples_above = 1;     /* DRAFT/TBD */
    det.cooldown_samples = 2;      /* DRAFT/TBD */
    assert(paddle_session_recorder_manager_configure_detector(mgr, &det) ==
           PADDLE_SESSION_RECORDER_OK);
}

static void make_req(paddle_ble_transfer_control_request_t *req,
                     paddle_ble_transfer_cmd_type_t cmd,
                     const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN]) {
    memset(req, 0, sizeof(*req));
    req->version = PADDLE_BLE_TRANSFER_CMD_SER_VER;
    req->cmd = cmd;
    memcpy(req->session_id, session_id, PADDLE_BLE_SESSION_ID_LEN);
}

static void test_session_recorder_manager_to_ble_transfer_e2e(void) {
    /* ---------------------------------------------------------------------
     * Phase A: Session recorder manager writes header/events/trailer into RAM
     * session_file buffer (DRAFT/TBD).
     * --------------------------------------------------------------------- */
    uint8_t file_buf[16384];
    memset(file_buf, 0xFF, sizeof(file_buf)); /* DRAFT/TBD: erased-tail marker style */

    paddle_session_file_t sf;
    assert(paddle_session_file_init(&sf, file_buf, (uint32_t)sizeof(file_buf)) ==
           PADDLE_JOURNAL_OK);

    paddle_session_recorder_manager_t mgr;
    assert(paddle_session_recorder_manager_init(&mgr));
    assert(paddle_session_recorder_manager_attach_session_file(&mgr, &sf) ==
           PADDLE_SESSION_RECORDER_OK);

    paddle_session_recorder_config_t cfg;
    fill_draft_config(&cfg);
    assert(paddle_session_recorder_manager_set_config(&mgr, &cfg) ==
           PADDLE_SESSION_RECORDER_OK);
    configure_tbd_detector(&mgr);

    assert(paddle_session_recorder_manager_start(&mgr) == PADDLE_SESSION_RECORDER_OK);
    assert(paddle_session_recorder_manager_state(&mgr) ==
           PADDLE_SESSION_RECORDER_RECORDING);

    /* Feed a draft sample pattern that produces candidate events (DRAFT/TBD). */
    paddle_imu_sample_t samples[] = {
        make_sample(1, 1000, 100),
        make_sample(2, 20000, 2000), /* candidate */
        make_sample(3, 21000, 0),
        make_sample(4, 22000, 0),
        make_sample(5, 40000, 2500), /* candidate */
        make_sample(6, 41000, 0),
        make_sample(7, 42000, 0),
    };
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        assert(paddle_session_recorder_manager_feed_sample(&mgr, &samples[i]) ==
               PADDLE_SESSION_RECORDER_OK);
    }

    /* DRAFT/TBD: explicit checkpoint exercises checkpoint framing in the buffer. */
    assert(paddle_session_recorder_manager_checkpoint(&mgr) ==
           PADDLE_SESSION_RECORDER_OK);

    assert(paddle_session_recorder_manager_stop(&mgr) == PADDLE_SESSION_RECORDER_OK);
    assert(paddle_session_recorder_manager_state(&mgr) ==
           PADDLE_SESSION_RECORDER_STOPPED);

    paddle_session_file_info_t info;
    assert(paddle_session_file_get_info(&sf, &info) == PADDLE_JOURNAL_OK);
    assert(info.header_written);
    assert(info.trailer_written);
    assert(info.event_count >= 2); /* DRAFT/TBD: depends on draft detector behavior */
    assert(info.committed_pos > 0);
    assert(info.committed_pos <= sizeof(file_buf));

    /* ---------------------------------------------------------------------
     * Phase B: BLE transfer stubs attach session_file source and serve
     * chunks/commit/delete flow (DRAFT/TBD, non-blocking).
     * --------------------------------------------------------------------- */
    uint8_t sid[PADDLE_BLE_SESSION_ID_LEN];
    fill_session_id(sid, 0xD1);

    assert(paddle_ble_init() == 0);
    paddle_ble_gatt_set_negotiated_mtu(247); /* DRAFT/TBD: deterministic sizing */
    paddle_ble_gatt_set_connected(true);

    assert(paddle_ble_transfer_attach_session_file_source(sid, &sf) ==
           PADDLE_BLE_GATT_STATUS_OK);

    paddle_ble_transfer_status_t st;
    paddle_ble_get_transfer_status(&st);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_SESSION_FILE);
    assert(st.source_len == info.committed_pos);

    paddle_ble_transfer_control_request_t req;
    paddle_ble_transfer_control_response_t rsp;
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION, sid);
    req.expected_bytes = info.committed_pos;
    req.chunk_size = 64; /* DRAFT/TBD: may be clamped by MTU-aware sizing */
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    assert(rsp.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);

    /* Delete guard: reject before phone commit ACK (MUST NOT delete unsynced). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) ==
           PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);
    paddle_ble_get_transfer_status(&st);
    assert(!st.phone_commit_acked);
    assert(!st.deleted);

    paddle_ble_get_transfer_status(&st);
    uint16_t chunk_size = st.effective_chunk_size;
    assert(chunk_size > 0);

    uint8_t reassembled[16384];
    memset(reassembled, 0, sizeof(reassembled));
    uint32_t transferred = 0;
    uint32_t chunk_index = 0;

    while (transferred < info.committed_pos) {
        make_req(&req, PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK, sid);
        req.chunk_index = chunk_index;
        req.chunk_size = chunk_size;
        req.resume_cursor = transferred;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) ==
               PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

        paddle_ble_data_chunk_t chunk;
        assert(paddle_ble_transfer_build_chunk(&req, NULL, 0, &chunk) ==
               PADDLE_BLE_GATT_STATUS_OK);
        assert(chunk.header.chunk_index == chunk_index);
        assert(chunk.header.offset == transferred);
        assert(chunk.header.payload_len > 0);
        assert(chunk.header.payload_len <= chunk_size);
        assert(transferred + chunk.header.payload_len <= info.committed_pos);
        assert(paddle_ble_data_chunk_validate(&chunk) == 0); /* DRAFT/TBD CRC */

        memcpy(reassembled + transferred, chunk.payload, chunk.header.payload_len);

        bool is_last = (chunk.header.flags & 0x01u) != 0;
        uint32_t next_transferred = transferred + chunk.header.payload_len;
        if (next_transferred >= info.committed_pos) {
            assert(is_last);
            assert(next_transferred == info.committed_pos);
        } else {
            assert(!is_last);
        }

        /* Enqueue notify/outbox (DRAFT/TBD chunk payload notify intent). */
        assert(paddle_ble_gatt_handle_notify(PADDLE_BLE_UUID_CHAR_DATA_CHUNK,
                                             chunk.payload,
                                             chunk.header.payload_len) ==
               PADDLE_BLE_GATT_STATUS_OK);
        paddle_ble_notify_outbox_status_t os;
        paddle_ble_notify_outbox_get_status(&os);
        assert(os.depth >= 1);

        /* Poll drain (bounded/non-blocking, one item per poll when connected). */
        assert(paddle_ble_poll() == 0);
        paddle_ble_notify_outbox_get_status(&os);
        assert(os.depth == 0);

        make_req(&req, PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK, sid);
        req.chunk_index = chunk_index;
        assert(paddle_ble_transfer_handle_control(&req, &rsp) ==
               PADDLE_BLE_GATT_STATUS_OK);
        assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);

        transferred = next_transferred;
        chunk_index++;

        paddle_ble_get_transfer_status(&st);
        if (transferred >= info.committed_pos) {
            assert(st.sync_state == PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK);
        } else {
            assert(st.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);
        }
    }

    /* Reassembled BLE chunks must match the session_file committed bytes exactly. */
    assert(transferred == info.committed_pos);
    assert(memcmp(reassembled, file_buf, info.committed_pos) == 0);

    /* Delete guard still holds until commit ACK. */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) ==
           PADDLE_BLE_GATT_STATUS_NOT_PERMITTED);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);

    /* Phone commit ACK (DRAFT/TBD: phone verified+committed). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.sync_state == PADDLE_BLE_SYNC_COMPLETE);

    /* Delete allowed after commit ACK (DRAFT/TBD in-memory marker only). */
    make_req(&req, PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION, sid);
    assert(paddle_ble_transfer_handle_control(&req, &rsp) == PADDLE_BLE_GATT_STATUS_OK);
    assert(rsp.status == PADDLE_BLE_TRANSFER_RSP_OK);
    paddle_ble_get_transfer_status(&st);
    assert(st.phone_commit_acked);
    assert(st.delete_requested);
    assert(st.deleted);

    paddle_ble_transfer_detach_source();
    paddle_ble_get_transfer_status(&st);
    assert(st.source_kind == PADDLE_BLE_TRANSFER_SOURCE_NONE);
}

int main(void) {
    test_session_recorder_manager_to_ble_transfer_e2e();
    printf("test_session_recorder_ble_e2e: PASS\r\n");
    return 0;
}

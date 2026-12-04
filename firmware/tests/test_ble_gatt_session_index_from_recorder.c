/*
 * DRAFT / TBD — Host cc integration test:
 * RAM-backed session_file + session_recorder_manager -> BLE session index upsert
 * -> BLE GATT SESSION_INDEX read -> deserialize page and confirm entry present.
 *
 * Scope (DRAFT/TBD, NOT protocol-final, NOT hardware-validated):
 * - Uses existing draft APIs only (session_recorder_manager, session_file,
 *   paddle_ble_session_index_upsert_from_session_file, BLE GATT read stubs).
 * - RAM-backed session_file buffer (no flash IO).
 * - Detector thresholds/windows/feature extraction are placeholders/TBD.
 * - CRC/digest/checkpoint semantics are placeholders; NOT protocol-final.
 * - BLE UUIDs/layouts/MTU/auth semantics are draft stubs.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/ble/ble_session_index.c \
 *     firmware/recorder/session_recorder_manager.c \
 *     firmware/recorder/recorder.c \
 *     firmware/detector/ring_buffer.c \
 *     firmware/detector/candidate_detector.c \
 *     firmware/detector/feature_window.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     firmware/tests/test_ble_gatt_session_index_from_recorder.c \
 *     -o /tmp/test_ble_gatt_session_index_from_recorder && \
 *     /tmp/test_ble_gatt_session_index_from_recorder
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

static void fill_draft_config(paddle_session_recorder_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));

    /* DRAFT/TBD session header template (not protocol-final). */
    memcpy(cfg->header.header_magic, "PDSH", 4);
    cfg->header.header_version = 0;
    cfg->header.schema_version = 0;
    cfg->header.protocol_version = 0;
    memcpy(cfg->header.firmware_version, "draft-gatt-idx-0", 16);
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
    memcpy(cfg->header.calibration_id, "cal-gatt-draft01", 16);
    cfg->header.session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    for (size_t i = 0; i < sizeof(cfg->header.device_session_uuid); ++i) {
        cfg->header.device_session_uuid[i] = (uint8_t)(0xA0u + (uint8_t)i);
    }
    cfg->header.record_size_bytes = PADDLE_CE_V0_SIZE;

    /* DRAFT/TBD session trailer template (manager overwrites counts/UUID on stop). */
    memcpy(cfg->trailer.trailer_magic, "PDST", 4);
    cfg->trailer.trailer_version = 0;
    cfg->trailer.schema_version = 0;
    cfg->trailer.session_status = 1; /* DRAFT/TBD: completed */

    cfg->checkpoint_interval_samples = 0; /* DRAFT/TBD: explicit checkpoint only */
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

static void test_record_finalize_upsert_read_gatt_session_index(void) {
    /* ---------------------------------------------------------------------
     * Phase A: RAM-backed session_file + record/finalize via session_recorder_manager
     * (DRAFT/TBD).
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

    /* DRAFT/TBD sample pattern that triggers candidate events (not bench-validated). */
    const paddle_imu_sample_t samples[] = {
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

    assert(paddle_session_recorder_manager_stop(&mgr) == PADDLE_SESSION_RECORDER_OK);
    assert(paddle_session_recorder_manager_state(&mgr) ==
           PADDLE_SESSION_RECORDER_STOPPED);

    paddle_session_file_info_t info;
    assert(paddle_session_file_get_info(&sf, &info) == PADDLE_JOURNAL_OK);
    assert(info.header_written);
    assert(info.trailer_written);
    assert(info.event_count >= 2); /* DRAFT/TBD: depends on draft detector behavior */
    assert(info.committed_pos > 0);

    /* ---------------------------------------------------------------------
     * Phase B: Upsert session_file metadata into BLE session index (DRAFT/TBD).
     * --------------------------------------------------------------------- */
    assert(paddle_ble_init() == 0);
    assert(paddle_ble_session_index_upsert_from_session_file(&sf, false) == 0);

    /* Sanity check: in-RAM BLE session index snapshot was updated. */
    paddle_ble_session_index_t idx;
    memset(&idx, 0, sizeof(idx));
    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == 1);
    assert(memcmp(idx.entries[0].session_id,
                  cfg.header.device_session_uuid,
                  PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(idx.entries[0].event_count == info.event_count);
    assert(idx.entries[0].byte_length == info.committed_pos);
    assert(idx.entries[0].state == PADDLE_BLE_SESSION_STATE_COMPLETE); /* DRAFT/TBD mapping */
    assert(idx.entries[0].synced == false);

    /* ---------------------------------------------------------------------
     * Phase C: Read BLE GATT SESSION_INDEX characteristic and deserialize page
     * to confirm the session entry is present (DRAFT/TBD).
     * --------------------------------------------------------------------- */
    uint8_t out[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t out_len = 0;
    memset(out, 0, sizeof(out));

    paddle_ble_gatt_status_t st = paddle_ble_gatt_handle_read(
        PADDLE_BLE_UUID_CHAR_SESSION_INDEX,
        0,
        out,
        sizeof(out),
        &out_len);
    assert(st == PADDLE_BLE_GATT_STATUS_OK);
    assert(out_len > 0);
    assert(out_len <= sizeof(out));

    paddle_ble_session_index_page_t page;
    memset(&page, 0, sizeof(page));
    assert(paddle_ble_session_index_page_deserialize(&page, out, out_len) == 0);

    assert(page.total_sessions == 1);
    assert(page.entry_count == 1);
    assert(page.has_more == false);

    const paddle_ble_session_index_entry_t *e = &page.entries[0];
    assert(memcmp(e->session_id, cfg.header.device_session_uuid, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(e->event_count == info.event_count);
    assert(e->byte_length == info.committed_pos);
    assert(e->first_sequence == sf.first_event_seq);
    assert(e->last_sequence == sf.last_event_seq);
    assert(e->state == PADDLE_BLE_SESSION_STATE_COMPLETE); /* DRAFT/TBD mapping */
    assert(e->synced == false);

    /* DRAFT/TBD: read at offset past end is invalid (bounds behavior). */
    size_t out_len2 = 123;
    st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_SESSION_INDEX,
                                     (uint16_t)(out_len + 1u),
                                     out,
                                     sizeof(out),
                                     &out_len2);
    assert(st == PADDLE_BLE_GATT_STATUS_INVALID_ARG);
}

int main(void) {
    test_record_finalize_upsert_read_gatt_session_index();
    printf("PASS: test_ble_gatt_session_index_from_recorder (DRAFT/TBD host integration)\n");
    return 0;
}

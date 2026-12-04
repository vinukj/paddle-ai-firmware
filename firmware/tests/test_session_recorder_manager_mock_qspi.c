/*
 * DRAFT / TBD — Host cc integration test: session_recorder_manager over a
 * mock-QSPI-backed session_file buffer.
 *
 * Scenario (DRAFT/TBD, NOT protocol-final, NOT hardware-validated):
 * 1) Reset mock QSPI flash (NOR-like RAM model) and use its buffer as the
 *    session_file backing region.
 * 2) Start session_recorder_manager: writes draft session_header_v0 frame.
 * 3) Feed IMU samples: recorder pipeline appends candidate_event_v0 frames.
 * 4) Explicit checkpoint (draft checkpoint frame).
 * 5) Simulated reboot: lose RAM manager/session_file structs; mock QSPI buffer
 *    persists. Re-init session_file + manager over same mock-QSPI-backed buffer,
 *    recover, verify committed state.
 * 6) Continue recording: reconfigure detector (DRAFT/TBD: not persisted), feed
 *    more samples producing additional events, checkpoint.
 * 7) Finalize: stop writes draft session_trailer_v0; recover again and verify
 *    header/events/trailer/counts are stable.
 *
 * DRAFT/TBD limitations:
 * - session_file writes via memcpy into caller buffer; it does not issue QSPI
 *   program/erase calls. Mock QSPI provides persistent NOR-like backing storage
 *   for reboot/recover coverage; flash_journal_backend owns QSPI IO separately.
 * - CRC/digest/checkpoint formats are placeholders (NOT protocol-final).
 * - Detector thresholds/windows/feature extraction are placeholders/unverified.
 * - No hardware/SDK dependencies. No platformio.ini / src/main.cpp changes.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/recorder/session_recorder_manager.c \
 *     firmware/recorder/recorder.c \
 *     firmware/detector/ring_buffer.c \
 *     firmware/detector/candidate_detector.c \
 *     firmware/detector/feature_window.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     firmware/tests/mock_qspi_flash.c \
 *     firmware/tests/test_session_recorder_manager_mock_qspi.c \
 *     -o /tmp/test_session_recorder_manager_mock_qspi && \
 *     /tmp/test_session_recorder_manager_mock_qspi
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/recorder/session_recorder_manager.h"
#include "firmware/storage/session_file.h"
#include "firmware/tests/mock_qspi_flash.h"

static int g_failures = 0;

#define ASSERT_TRUE(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_U32(got, want, msg) do { \
    uint32_t _g = (uint32_t)(got); uint32_t _w = (uint32_t)(want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s got=%u want=%u (%s:%d)\n", msg, _g, _w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_INT(got, want, msg) do { \
    int _g = (int)(got); int _w = (int)(want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s got=%d want=%d (%s:%d)\n", msg, _g, _w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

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
    memcpy(cfg->header.header_magic, "PDSH", 4);
    cfg->header.header_version = 0; /* DRAFT/TBD */
    cfg->header.schema_version = 0; /* DRAFT/TBD */
    cfg->header.protocol_version = 0; /* DRAFT/TBD */
    memcpy(cfg->header.firmware_version, "draft-mgr-mockqspi", 18);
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
    memcpy(cfg->header.calibration_id, "cal-mgr-mockqspi", 16);
    cfg->header.session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    memset(cfg->header.device_session_uuid, 0x5C, sizeof(cfg->header.device_session_uuid));
    cfg->header.record_size_bytes = PADDLE_CE_V0_SIZE;

    memcpy(cfg->trailer.trailer_magic, "PDST", 4);
    cfg->trailer.trailer_version = 0; /* DRAFT/TBD */
    cfg->trailer.schema_version = 0; /* DRAFT/TBD */
    cfg->trailer.session_status = 1; /* DRAFT/TBD: completed */
    cfg->checkpoint_interval_samples = 0; /* explicit checkpoints in this test */
    cfg->checkpoint_flags = 0; /* DRAFT/TBD */
}

static void configure_tbd_detector(paddle_session_recorder_manager_t *mgr) {
    paddle_candidate_detector_config_t det;
    memset(&det, 0, sizeof(det));
    det.accel_threshold_mg = 1500; /* DRAFT/TBD: test-only, not bench-validated */
    det.gyro_threshold_mdps = 0;   /* DRAFT/TBD */
    det.min_samples_above = 1;     /* DRAFT/TBD */
    det.cooldown_samples = 2;      /* DRAFT/TBD */
    ASSERT_EQ_INT(paddle_session_recorder_manager_configure_detector(mgr, &det),
                  PADDLE_SESSION_RECORDER_OK, "configure detector (DRAFT/TBD)");
}

static void verify_events_read_back(const paddle_session_file_t *sf, uint32_t expected_count,
                                    uint32_t expected_first_seq) {
    uint32_t off = 0;
    paddle_session_header_v0_t hdr;
    ASSERT_EQ_INT(paddle_session_file_read_header(sf, off, &hdr, &off),
                  PADDLE_JOURNAL_OK, "read header");
    ASSERT_TRUE(memcmp(hdr.header_magic, "PDSH", 4) == 0, "header magic");
    for (uint32_t i = 0; i < expected_count; ++i) {
        paddle_candidate_event_v0_t ev;
        ASSERT_EQ_INT(paddle_session_file_read_event(sf, off, &ev, &off),
                      PADDLE_JOURNAL_OK, "read event");
        ASSERT_EQ_U32(ev.event_sequence, expected_first_seq + i, "event sequence");
        /* DRAFT/TBD: verify codec CRC placeholder hook on re-encoded event. */
        uint8_t enc[PADDLE_CE_V0_SIZE];
        ASSERT_EQ_INT(paddle_candidate_event_v0_encode(enc, &ev), 0, "encode event");
        ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(enc), 1, "event CRC placeholder");
    }
}

static void test_manager_mock_qspi_write_checkpoint_reboot_recover_continue_finalize(void) {
    /*
     * DRAFT/TBD: mock QSPI flash buffer is persistent backing storage. We use a
     * region at offset 0 as the session_file buffer. The mock is NOR-like
     * (erase-to-0xFF, program-clears-bits) but session_file currently writes by
     * memcpy into the caller buffer; this test exercises persistence/reboot
     * recovery over that mock-QSPI-backed buffer.
     */
    const uint32_t flash_cap = 64u * 1024u;
    const uint32_t sf_region_off = 0;
    const uint32_t sf_region_cap = 16u * 1024u;

    mock_qspi_flash_reset(flash_cap, 4096);
    uint8_t *flash = mock_qspi_flash_buffer();
    ASSERT_TRUE(flash != NULL, "mock qspi buffer");
    ASSERT_TRUE(mock_qspi_flash_capacity() >= flash_cap, "mock qspi capacity");

    uint8_t *sf_buf = flash + sf_region_off;
    memset(sf_buf, 0xFF, sf_region_cap); /* DRAFT/TBD: erased NOR tail marker */

    /* Phase 1: write header + events, explicit checkpoint. */
    paddle_session_file_t sf;
    ASSERT_EQ_INT(paddle_session_file_init(&sf, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK, "sf init");

    paddle_session_recorder_manager_t mgr;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr), "mgr init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, &sf),
                  PADDLE_SESSION_RECORDER_OK, "attach");

    paddle_session_recorder_config_t cfg;
    fill_draft_config(&cfg);
    ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg),
                  PADDLE_SESSION_RECORDER_OK, "set config");
    configure_tbd_detector(&mgr);

    ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr), PADDLE_SESSION_RECORDER_OK, "start");
    ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr),
                  PADDLE_SESSION_RECORDER_RECORDING, "recording");

    /* DRAFT/TBD: sample pattern produces 2 candidate events with current draft detector. */
    paddle_imu_sample_t phase1[] = {
        make_sample(1, 1000, 100),
        make_sample(2, 20000, 2000), /* candidate */
        make_sample(3, 21000, 0),
        make_sample(4, 22000, 0),
        make_sample(5, 40000, 2500), /* candidate */
    };
    for (size_t i = 0; i < sizeof(phase1) / sizeof(phase1[0]); ++i) {
        ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &phase1[i]),
                      PADDLE_SESSION_RECORDER_OK, "feed phase1");
    }
    ASSERT_EQ_U32(mgr.samples_fed, 5, "samples fed phase1");
    ASSERT_EQ_U32(mgr.recorder.events_appended, 2, "events appended phase1");

    ASSERT_EQ_INT(paddle_session_recorder_manager_checkpoint(&mgr),
                  PADDLE_SESSION_RECORDER_OK, "checkpoint phase1");
    ASSERT_TRUE(mgr.checkpoints_written >= 1, "checkpoint written");

    paddle_session_file_info_t before_reboot;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &before_reboot), PADDLE_JOURNAL_OK, "info before reboot");
    ASSERT_TRUE(before_reboot.header_written, "header written before reboot");
    ASSERT_TRUE(!before_reboot.trailer_written, "no trailer before reboot");
    ASSERT_EQ_U32(before_reboot.event_count, 2, "event count before reboot");
    ASSERT_TRUE(before_reboot.committed_pos > 0, "committed before reboot");

    uint8_t committed_snapshot[4096];
    ASSERT_TRUE(before_reboot.committed_pos <= sizeof(committed_snapshot), "snapshot fits");
    memcpy(committed_snapshot, sf_buf, before_reboot.committed_pos);

    /* Phase 2: simulated reboot/recover over same mock-QSPI-backed buffer. */
    paddle_session_file_t sf2;
    ASSERT_EQ_INT(paddle_session_file_init(&sf2, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK, "sf2 init");
    paddle_session_recorder_manager_t mgr2;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr2), "mgr2 init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr2, &sf2),
                  PADDLE_SESSION_RECORDER_OK, "attach2");
    ASSERT_EQ_INT(paddle_session_recorder_manager_recover(&mgr2),
                  PADDLE_SESSION_RECORDER_OK, "recover2");
    ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr2),
                  PADDLE_SESSION_RECORDER_RECOVERED, "recovered state");

    paddle_session_file_info_t after_recover;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf2, &after_recover), PADDLE_JOURNAL_OK, "info after recover");
    ASSERT_EQ_U32(after_recover.event_count, before_reboot.event_count, "recovered event count");
    ASSERT_EQ_U32(after_recover.committed_pos, before_reboot.committed_pos, "recovered committed_pos");
    ASSERT_EQ_U32(after_recover.next_sequence, before_reboot.next_sequence, "recovered next_sequence");
    ASSERT_TRUE(after_recover.header_written, "recovered header");
    ASSERT_TRUE(!after_recover.trailer_written, "recovered not finalized");
    ASSERT_TRUE(memcmp(sf_buf, committed_snapshot, before_reboot.committed_pos) == 0,
                "committed bytes preserved across reboot");
    ASSERT_EQ_U32(mgr2.recorder.events_appended, 2, "mgr2 recovered appended count");
    verify_events_read_back(&sf2, 2, 0);

    /* Phase 3: continue recording after recover. DRAFT/TBD: detector not persisted. */
    paddle_session_recorder_config_t cfg2;
    fill_draft_config(&cfg2);
    ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr2, &cfg2),
                  PADDLE_SESSION_RECORDER_OK, "cfg2");
    configure_tbd_detector(&mgr2);

    paddle_imu_sample_t phase3[] = {
        make_sample(6, 50000, 0),
        make_sample(7, 51000, 0),
        make_sample(8, 70000, 3000), /* candidate */
        make_sample(9, 71000, 0),
        make_sample(10, 72000, 0),
    };
    for (size_t i = 0; i < sizeof(phase3) / sizeof(phase3[0]); ++i) {
        ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr2, &phase3[i]),
                      PADDLE_SESSION_RECORDER_OK, "feed phase3");
    }

    ASSERT_EQ_INT(paddle_session_recorder_manager_checkpoint(&mgr2),
                  PADDLE_SESSION_RECORDER_OK, "checkpoint phase3");

    paddle_session_file_info_t after_continue;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf2, &after_continue), PADDLE_JOURNAL_OK, "info after continue");
    ASSERT_TRUE(after_continue.event_count >= 3, "continued event count grew");
    ASSERT_TRUE(!after_continue.trailer_written, "not finalized yet");

    /* Phase 4: finalize/stop. */
    ASSERT_EQ_INT(paddle_session_recorder_manager_stop(&mgr2),
                  PADDLE_SESSION_RECORDER_OK, "stop/finalize");
    ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr2),
                  PADDLE_SESSION_RECORDER_STOPPED, "stopped");
    ASSERT_TRUE(mgr2.trailer_written, "mgr2 trailer written");

    paddle_session_file_info_t finalized;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf2, &finalized), PADDLE_JOURNAL_OK, "info finalized");
    ASSERT_TRUE(finalized.header_written, "finalized header");
    ASSERT_TRUE(finalized.trailer_written, "finalized trailer");
    ASSERT_TRUE(!finalized.dirty, "finalized not dirty");
    ASSERT_EQ_U32(finalized.event_count, after_continue.event_count, "finalized event count stable");

    /* Phase 5: recover finalized session from same mock-QSPI-backed buffer. */
    paddle_session_file_t sf3;
    ASSERT_EQ_INT(paddle_session_file_init(&sf3, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK, "sf3 init");
    paddle_session_recorder_manager_t mgr3;
    ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr3), "mgr3 init");
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr3, &sf3),
                  PADDLE_SESSION_RECORDER_OK, "attach3");
    ASSERT_EQ_INT(paddle_session_recorder_manager_recover(&mgr3),
                  PADDLE_SESSION_RECORDER_OK, "recover3");
    ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr3),
                  PADDLE_SESSION_RECORDER_STOPPED, "recovered finalized state");

    paddle_session_file_info_t recovered_final;
    ASSERT_EQ_INT(paddle_session_file_get_info(&sf3, &recovered_final), PADDLE_JOURNAL_OK, "info recovered final");
    ASSERT_EQ_U32(recovered_final.event_count, finalized.event_count, "final recovered event count");
    ASSERT_EQ_U32(recovered_final.committed_pos, finalized.committed_pos, "final recovered committed_pos");
    ASSERT_TRUE(recovered_final.header_written, "final recovered header");
    ASSERT_TRUE(recovered_final.trailer_written, "final recovered trailer");

    verify_events_read_back(&sf3, finalized.event_count, 0);

    uint32_t tr_off = 0;
    paddle_session_trailer_v0_t tr;
    ASSERT_EQ_INT(paddle_session_file_read_trailer(&sf3, tr_off, &tr, &tr_off),
                  PADDLE_JOURNAL_OK, "read trailer");
    ASSERT_TRUE(memcmp(tr.trailer_magic, "PDST", 4) == 0, "trailer magic");
    ASSERT_EQ_U32(tr.final_event_count, finalized.event_count, "trailer final_event_count");
    ASSERT_EQ_U32(tr.first_event_seq, 0, "trailer first_event_seq");
    ASSERT_EQ_U32(tr.last_event_seq, finalized.event_count - 1, "trailer last_event_seq");
    /* DRAFT/TBD: CRC16 placeholder verification (not protocol-final). */
    uint8_t tr_enc[PADDLE_ST_V0_SIZE];
    ASSERT_EQ_INT(paddle_session_trailer_v0_encode(tr_enc, &tr), 0, "encode trailer");
    ASSERT_EQ_INT(paddle_session_trailer_v0_verify_crc16_placeholder(tr_enc), 1, "trailer CRC placeholder");
}

int main(void) {
    printf("DRAFT/TBD: test_session_recorder_manager_mock_qspi (session_recorder_manager over mock-QSPI-backed session_file buffer)\n");

    test_manager_mock_qspi_write_checkpoint_reboot_recover_continue_finalize();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: session_recorder_manager mock-QSPI-backed session_file (write, checkpoint, reboot/recover, continue, finalize; DRAFT/TBD)\n");
    return 0;
}

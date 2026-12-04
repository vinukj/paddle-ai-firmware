/*
 * DRAFT / TBD — Host cc integration test: multiple reboot/recover cycles across
 * session_file writes (header, events, checkpoints, trailer) using a mock
 * QSPI-backed buffer.
 *
 * Scenario (DRAFT/TBD, NOT protocol-final, NOT hardware-validated):
 * - Boot 1: init mock QSPI buffer, start session_recorder_manager, write draft
 *   session_header_v0 frame, then simulate reboot.
 * - Boot 2: recover, reconfigure detector (DRAFT/TBD: not persisted), feed IMU
 *   samples to append candidate_event_v0 frames, write explicit checkpoint,
 *   simulate reboot.
 * - Boot 3: recover, feed more samples/events, write checkpoint, simulate reboot.
 * - Boot 4: recover, feed more samples/events, stop/finalize to write draft
 *   session_trailer_v0, simulate reboot.
 * - Boot 5: recover finalized session and verify header/events/checkpoints/trailer
 *   counts and committed bytes are stable.
 *
 * DRAFT/TBD limitations:
 * - session_file currently writes via memcpy into caller-owned buffer; mock QSPI
 *   provides persistent NOR-like backing storage for reboot/recover coverage.
 *   flash_journal_backend owns QSPI program/erase IO separately.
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
 *     firmware/tests/test_session_recorder_multi_reboot_recover_mock_qspi.c \
 *     -o /tmp/test_session_recorder_multi_reboot_recover_mock_qspi && \
 *     /tmp/test_session_recorder_multi_reboot_recover_mock_qspi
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
    memcpy(cfg->header.firmware_version, "draft-multi-reboot", 18);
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
    memcpy(cfg->header.calibration_id, "cal-multi-reboot", 16);
    cfg->header.session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    memset(cfg->header.device_session_uuid, 0xA5, sizeof(cfg->header.device_session_uuid));
    cfg->header.record_size_bytes = PADDLE_CE_V0_SIZE;

    memcpy(cfg->trailer.trailer_magic, "PDST", 4);
    cfg->trailer.trailer_version = 0; /* DRAFT/TBD */
    cfg->trailer.schema_version = 0; /* DRAFT/TBD */
    cfg->trailer.session_status = 1; /* DRAFT/TBD: completed */
    cfg->checkpoint_interval_samples = 0; /* explicit checkpoints in this test */
    cfg->checkpoint_flags = 0; /* DRAFT/TBD */
}

static void configure_tbd_detector(paddle_session_recorder_manager_t *mgr, const char *msg) {
    paddle_candidate_detector_config_t det;
    memset(&det, 0, sizeof(det));
    det.accel_threshold_mg = 1500; /* DRAFT/TBD: test-only, not bench-validated */
    det.gyro_threshold_mdps = 0;   /* DRAFT/TBD */
    det.min_samples_above = 1;     /* DRAFT/TBD */
    det.cooldown_samples = 2;      /* DRAFT/TBD */
    ASSERT_EQ_INT(paddle_session_recorder_manager_configure_detector(mgr, &det),
                  PADDLE_SESSION_RECORDER_OK, msg);
}

static void verify_events_read_back(const paddle_session_file_t *sf, uint32_t expected_count,
                                    uint32_t expected_first_seq, const char *ctx) {
    uint32_t off = 0;
    paddle_session_header_v0_t hdr;
    char msg[128];
    snprintf(msg, sizeof(msg), "%s: read header", ctx);
    ASSERT_EQ_INT(paddle_session_file_read_header(sf, off, &hdr, &off), PADDLE_JOURNAL_OK, msg);
    snprintf(msg, sizeof(msg), "%s: header magic", ctx);
    ASSERT_TRUE(memcmp(hdr.header_magic, "PDSH", 4) == 0, msg);

    for (uint32_t i = 0; i < expected_count; ++i) {
        paddle_candidate_event_v0_t ev;
        snprintf(msg, sizeof(msg), "%s: read event %u", ctx, (unsigned)i);
        ASSERT_EQ_INT(paddle_session_file_read_event(sf, off, &ev, &off), PADDLE_JOURNAL_OK, msg);
        snprintf(msg, sizeof(msg), "%s: event seq %u", ctx, (unsigned)i);
        ASSERT_EQ_U32(ev.event_sequence, expected_first_seq + i, msg);

        /* DRAFT/TBD: verify codec CRC placeholder hook on re-encoded event. */
        uint8_t enc[PADDLE_CE_V0_SIZE];
        snprintf(msg, sizeof(msg), "%s: encode event %u", ctx, (unsigned)i);
        ASSERT_EQ_INT(paddle_candidate_event_v0_encode(enc, &ev), 0, msg);
        snprintf(msg, sizeof(msg), "%s: event CRC placeholder %u", ctx, (unsigned)i);
        ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(enc), 1, msg);
    }
}

static void recover_mgr_from_mock_qspi(paddle_session_file_t *sf,
                                       paddle_session_recorder_manager_t *mgr,
                                       uint8_t *sf_buf, uint32_t sf_region_cap,
                                       paddle_session_file_info_t *out_info,
                                       const char *ctx) {
    char msg[128];
    snprintf(msg, sizeof(msg), "%s: sf init", ctx);
    ASSERT_EQ_INT(paddle_session_file_init(sf, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK, msg);
    snprintf(msg, sizeof(msg), "%s: mgr init", ctx);
    ASSERT_TRUE(paddle_session_recorder_manager_init(mgr), msg);
    snprintf(msg, sizeof(msg), "%s: attach", ctx);
    ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(mgr, sf),
                  PADDLE_SESSION_RECORDER_OK, msg);
    snprintf(msg, sizeof(msg), "%s: recover", ctx);
    ASSERT_EQ_INT(paddle_session_recorder_manager_recover(mgr),
                  PADDLE_SESSION_RECORDER_OK, msg);
    snprintf(msg, sizeof(msg), "%s: info", ctx);
    ASSERT_EQ_INT(paddle_session_file_get_info(sf, out_info), PADDLE_JOURNAL_OK, msg);
}

static void test_multi_reboot_recover_cycles_mock_qspi(void) {
    /*
     * DRAFT/TBD: mock QSPI flash buffer is persistent backing storage. We use a
     * region at offset 0 as the session_file buffer. The mock is NOR-like
     * (erase-to-0xFF, program-clears-bits) but session_file currently writes by
     * memcpy into the caller buffer; this test exercises persistence/reboot
     * recovery across multiple cycles over that mock-QSPI-backed buffer.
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

    paddle_session_file_info_t info;
    uint8_t snapshot[16384];

    /* ---------------------------------------------------------------------
     * Boot 1: start session, write header, simulate reboot before events.
     * --------------------------------------------------------------------- */
    {
        paddle_session_file_t sf;
        ASSERT_EQ_INT(paddle_session_file_init(&sf, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK,
                      "boot1: sf init");
        paddle_session_recorder_manager_t mgr;
        ASSERT_TRUE(paddle_session_recorder_manager_init(&mgr), "boot1: mgr init");
        ASSERT_EQ_INT(paddle_session_recorder_manager_attach_session_file(&mgr, &sf),
                      PADDLE_SESSION_RECORDER_OK, "boot1: attach");

        paddle_session_recorder_config_t cfg;
        fill_draft_config(&cfg);
        ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg),
                      PADDLE_SESSION_RECORDER_OK, "boot1: set config");
        configure_tbd_detector(&mgr, "boot1: configure detector");

        ASSERT_EQ_INT(paddle_session_recorder_manager_start(&mgr),
                      PADDLE_SESSION_RECORDER_OK, "boot1: start");
        ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr),
                      PADDLE_SESSION_RECORDER_RECORDING, "boot1: recording");

        ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK,
                      "boot1: info");
        ASSERT_TRUE(info.header_written, "boot1: header written");
        ASSERT_TRUE(!info.trailer_written, "boot1: no trailer");
        ASSERT_EQ_U32(info.event_count, 0, "boot1: no events");
        /* DRAFT/TBD: header append does not advance committed_pos until checkpoint/trailer. */
        ASSERT_TRUE(info.write_pos > 0, "boot1: header bytes written");

        ASSERT_TRUE(info.write_pos <= sizeof(snapshot), "boot1: snapshot fits");
        memcpy(snapshot, sf_buf, info.write_pos);
    }

    /* ---------------------------------------------------------------------
     * Boot 2: recover header-only session, append events, checkpoint, reboot.
     * --------------------------------------------------------------------- */
    uint32_t boot1_write_pos = 0;
    uint32_t boot2_event_count = 0;
    {
        paddle_session_file_t sf;
        paddle_session_recorder_manager_t mgr;
        recover_mgr_from_mock_qspi(&sf, &mgr, sf_buf, sf_region_cap, &info, "boot2");
        ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr),
                      PADDLE_SESSION_RECORDER_RECOVERED, "boot2: recovered state");
        ASSERT_TRUE(info.header_written, "boot2: header preserved");
        ASSERT_TRUE(!info.trailer_written, "boot2: no trailer");
        ASSERT_EQ_U32(info.event_count, 0, "boot2: event count preserved");
        /* DRAFT/TBD: recover scans written frames; write_pos should include header frame. */
        ASSERT_TRUE(info.write_pos > 0, "boot2: recovered write_pos");
        boot1_write_pos = info.write_pos;
        ASSERT_TRUE(boot1_write_pos <= sizeof(snapshot), "boot2: snapshot range");
        ASSERT_TRUE(memcmp(sf_buf, snapshot, boot1_write_pos) == 0,
                    "boot2: header bytes preserved");

        paddle_session_recorder_config_t cfg;
        fill_draft_config(&cfg);
        ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg),
                      PADDLE_SESSION_RECORDER_OK, "boot2: set config");
        configure_tbd_detector(&mgr, "boot2: configure detector");

        /* DRAFT/TBD: sample pattern produces candidate events with current draft detector. */
        paddle_imu_sample_t phase[] = {
            make_sample(1, 1000, 100),
            make_sample(2, 20000, 2000), /* candidate */
            make_sample(3, 21000, 0),
            make_sample(4, 22000, 0),
            make_sample(5, 40000, 2500), /* candidate */
        };
        for (size_t i = 0; i < sizeof(phase) / sizeof(phase[0]); ++i) {
            ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &phase[i]),
                          PADDLE_SESSION_RECORDER_OK, "boot2: feed sample");
        }
        ASSERT_EQ_INT(paddle_session_recorder_manager_checkpoint(&mgr),
                      PADDLE_SESSION_RECORDER_OK, "boot2: checkpoint");
        ASSERT_TRUE(mgr.checkpoints_written >= 1, "boot2: checkpoint count");

        ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK,
                      "boot2: info after checkpoint");
        ASSERT_TRUE(info.header_written, "boot2: header still written");
        ASSERT_TRUE(!info.trailer_written, "boot2: still no trailer");
        ASSERT_TRUE(info.event_count >= 2, "boot2: events appended");
        boot2_event_count = info.event_count;

        ASSERT_TRUE(info.committed_pos <= sizeof(snapshot), "boot2: snapshot fits");
        memcpy(snapshot, sf_buf, info.committed_pos);
        verify_events_read_back(&sf, boot2_event_count, 0, "boot2");
    }

    /* ---------------------------------------------------------------------
     * Boot 3: recover after checkpoint, append more events, checkpoint, reboot.
     * DRAFT/TBD: detector config is not persisted across reboot.
     * --------------------------------------------------------------------- */
    uint32_t boot3_event_count = 0;
    {
        paddle_session_file_t sf;
        paddle_session_recorder_manager_t mgr;
        recover_mgr_from_mock_qspi(&sf, &mgr, sf_buf, sf_region_cap, &info, "boot3");
        ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr),
                      PADDLE_SESSION_RECORDER_RECOVERED, "boot3: recovered state");
        ASSERT_EQ_U32(info.event_count, boot2_event_count, "boot3: event count preserved");
        ASSERT_TRUE(!info.trailer_written, "boot3: no trailer");
        ASSERT_TRUE(memcmp(sf_buf, snapshot, info.committed_pos) == 0,
                    "boot3: committed bytes preserved");
        ASSERT_EQ_U32(mgr.recorder.events_appended, boot2_event_count,
                      "boot3: recorder appended count restored");
        verify_events_read_back(&sf, boot2_event_count, 0, "boot3-after-recover");

        paddle_session_recorder_config_t cfg;
        fill_draft_config(&cfg);
        ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg),
                      PADDLE_SESSION_RECORDER_OK, "boot3: set config");
        configure_tbd_detector(&mgr, "boot3: configure detector");

        paddle_imu_sample_t phase[] = {
            make_sample(6, 50000, 0),
            make_sample(7, 51000, 0),
            make_sample(8, 70000, 3000), /* candidate */
            make_sample(9, 71000, 0),
            make_sample(10, 72000, 0),
            make_sample(11, 90000, 2800), /* candidate */
            make_sample(12, 91000, 0),
        };
        for (size_t i = 0; i < sizeof(phase) / sizeof(phase[0]); ++i) {
            ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &phase[i]),
                          PADDLE_SESSION_RECORDER_OK, "boot3: feed sample");
        }
        ASSERT_EQ_INT(paddle_session_recorder_manager_checkpoint(&mgr),
                      PADDLE_SESSION_RECORDER_OK, "boot3: checkpoint");

        ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK,
                      "boot3: info after checkpoint");
        ASSERT_TRUE(info.event_count >= boot2_event_count + 2, "boot3: events grew");
        ASSERT_TRUE(!info.trailer_written, "boot3: still no trailer");
        boot3_event_count = info.event_count;

        ASSERT_TRUE(info.committed_pos <= sizeof(snapshot), "boot3: snapshot fits");
        memcpy(snapshot, sf_buf, info.committed_pos);
        verify_events_read_back(&sf, boot3_event_count, 0, "boot3");
    }

    /* ---------------------------------------------------------------------
     * Boot 4: recover, append final events, finalize (trailer), reboot.
     * --------------------------------------------------------------------- */
    uint32_t final_event_count = 0;
    uint32_t final_committed_pos = 0;
    {
        paddle_session_file_t sf;
        paddle_session_recorder_manager_t mgr;
        recover_mgr_from_mock_qspi(&sf, &mgr, sf_buf, sf_region_cap, &info, "boot4");
        ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr),
                      PADDLE_SESSION_RECORDER_RECOVERED, "boot4: recovered state");
        ASSERT_EQ_U32(info.event_count, boot3_event_count, "boot4: event count preserved");
        ASSERT_TRUE(!info.trailer_written, "boot4: no trailer yet");
        ASSERT_TRUE(memcmp(sf_buf, snapshot, info.committed_pos) == 0,
                    "boot4: committed bytes preserved");
        verify_events_read_back(&sf, boot3_event_count, 0, "boot4-after-recover");

        paddle_session_recorder_config_t cfg;
        fill_draft_config(&cfg);
        ASSERT_EQ_INT(paddle_session_recorder_manager_set_config(&mgr, &cfg),
                      PADDLE_SESSION_RECORDER_OK, "boot4: set config");
        configure_tbd_detector(&mgr, "boot4: configure detector");

        paddle_imu_sample_t phase[] = {
            make_sample(13, 100000, 0),
            make_sample(14, 101000, 0),
            make_sample(15, 120000, 2600), /* candidate */
            make_sample(16, 121000, 0),
        };
        for (size_t i = 0; i < sizeof(phase) / sizeof(phase[0]); ++i) {
            ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &phase[i]),
                          PADDLE_SESSION_RECORDER_OK, "boot4: feed sample");
        }

        ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK,
                      "boot4: info before stop");
        ASSERT_TRUE(info.event_count >= boot3_event_count + 1, "boot4: events grew before stop");

        /* DRAFT/TBD: stop writes draft session_trailer_v0 and finalizes session. */
        ASSERT_EQ_INT(paddle_session_recorder_manager_stop(&mgr),
                      PADDLE_SESSION_RECORDER_OK, "boot4: stop/finalize");
        ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr),
                      PADDLE_SESSION_RECORDER_STOPPED, "boot4: stopped");
        ASSERT_TRUE(mgr.trailer_written, "boot4: trailer written flag");

        ASSERT_EQ_INT(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK,
                      "boot4: info after stop");
        ASSERT_TRUE(info.header_written, "boot4: header written");
        ASSERT_TRUE(info.trailer_written, "boot4: trailer written");
        ASSERT_TRUE(!info.dirty, "boot4: not dirty");
        final_event_count = info.event_count;
        final_committed_pos = info.committed_pos;
        ASSERT_TRUE(final_event_count >= 1, "boot4: final event count");
        ASSERT_TRUE(final_committed_pos > 0, "boot4: final committed pos");

        ASSERT_TRUE(final_committed_pos <= sizeof(snapshot), "boot4: snapshot fits");
        memcpy(snapshot, sf_buf, final_committed_pos);
        verify_events_read_back(&sf, final_event_count, 0, "boot4-finalized");
    }

    /* ---------------------------------------------------------------------
     * Boot 5: recover finalized session; verify stable header/events/trailer.
     * DRAFT/TBD: finalized session should recover as STOPPED; no further writes.
     * --------------------------------------------------------------------- */
    {
        paddle_session_file_t sf;
        paddle_session_recorder_manager_t mgr;
        recover_mgr_from_mock_qspi(&sf, &mgr, sf_buf, sf_region_cap, &info, "boot5");
        ASSERT_EQ_INT(paddle_session_recorder_manager_state(&mgr),
                      PADDLE_SESSION_RECORDER_STOPPED, "boot5: stopped state");
        ASSERT_TRUE(info.header_written, "boot5: header written");
        ASSERT_TRUE(info.trailer_written, "boot5: trailer written");
        ASSERT_TRUE(!info.dirty, "boot5: not dirty");
        ASSERT_EQ_U32(info.event_count, final_event_count, "boot5: event count stable");
        ASSERT_EQ_U32(info.committed_pos, final_committed_pos, "boot5: committed_pos stable");
        ASSERT_TRUE(memcmp(sf_buf, snapshot, final_committed_pos) == 0,
                    "boot5: committed bytes preserved");

        /* DRAFT/TBD: verify header reads back. */
        uint32_t off = 0;
        paddle_session_header_v0_t hdr;
        ASSERT_EQ_INT(paddle_session_file_read_header(&sf, off, &hdr, &off),
                      PADDLE_JOURNAL_OK, "boot5: read header");
        ASSERT_TRUE(memcmp(hdr.header_magic, "PDSH", 4) == 0, "boot5: header magic");
        ASSERT_EQ_U32(hdr.record_size_bytes, PADDLE_CE_V0_SIZE, "boot5: record size");
        ASSERT_TRUE(memcmp(hdr.firmware_version, "draft-multi-reboot", 18) == 0,
                    "boot5: firmware version");

        /* DRAFT/TBD: verify all events read back with contiguous sequences. */
        verify_events_read_back(&sf, final_event_count, 0, "boot5");

        /* DRAFT/TBD: verify trailer reads back and matches recovered counts. */
        paddle_session_trailer_v0_t tr;
        ASSERT_EQ_INT(paddle_session_file_read_trailer(&sf, 0, &tr, &off),
                      PADDLE_JOURNAL_OK, "boot5: read trailer");
        ASSERT_TRUE(memcmp(tr.trailer_magic, "PDST", 4) == 0, "boot5: trailer magic");
        ASSERT_EQ_U32(tr.final_event_count, final_event_count, "boot5: trailer final_event_count");
        ASSERT_EQ_U32(tr.first_event_seq, 0, "boot5: trailer first_event_seq");
        if (final_event_count > 0) {
            ASSERT_EQ_U32(tr.last_event_seq, final_event_count - 1, "boot5: trailer last_event_seq");
        }
        ASSERT_TRUE(memcmp(tr.device_session_uuid, hdr.device_session_uuid,
                           sizeof(tr.device_session_uuid)) == 0,
                    "boot5: trailer session uuid matches header");

        /* DRAFT/TBD: trailer CRC16 placeholder verification (not protocol-final). */
        uint8_t tr_enc[PADDLE_ST_V0_SIZE];
        ASSERT_EQ_INT(paddle_session_trailer_v0_encode(tr_enc, &tr), 0, "boot5: encode trailer");
        ASSERT_EQ_INT(paddle_session_trailer_v0_verify_crc16_placeholder(tr_enc), 1,
                      "boot5: trailer CRC placeholder");

        /* DRAFT/TBD: finalized session should reject new sample feeds. */
        paddle_imu_sample_t late = make_sample(999, 999000, 3000);
        ASSERT_EQ_INT(paddle_session_recorder_manager_feed_sample(&mgr, &late),
                      PADDLE_SESSION_RECORDER_ERR_STATE, "boot5: feed rejected after finalize");
    }
}

int main(void) {
    printf("DRAFT/TBD: test_session_recorder_multi_reboot_recover_mock_qspi "
           "(multiple reboot/recover cycles across header/events/checkpoints/trailer)\n");

    test_multi_reboot_recover_cycles_mock_qspi();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: session_recorder_manager multi-reboot/recover over mock-QSPI-backed session_file "
           "(header, events, checkpoints, trailer; DRAFT/TBD)\n");
    return 0;
}

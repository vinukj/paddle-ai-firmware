/*
 * Draft host tests for firmware/storage/session_file.c (Phase 1 session framing skeleton).
 *
 * DRAFT / NOT FROZEN:
 * - Tests composition of session header + candidate event records + trailer/checkpoint
 *   using existing draft codecs, with CRC placeholder verification hooks.
 * - Uses RAM buffers and mock flash buffer (via mock_qspi_flash) for "mock flash or RAM buffer" coverage.
 * - CRC/digest parameters are NOT protocol-final (marked DRAFT/TBD).
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     firmware/tests/mock_qspi_flash.c \
 *     firmware/tests/test_session_file.c \
 *     -o /tmp/test_session_file && /tmp/test_session_file
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_header_v0.h"
#include "firmware/protocol/session_trailer_v0.h"
#include "firmware/storage/session_file.h"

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

#define ASSERT_STATUS(got, want, msg) do { \
    paddle_journal_status_t _g = (got); paddle_journal_status_t _w = (want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s status got=%d want=%d (%s:%d)\n", msg, (int)_g, (int)_w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

static void fill_header(paddle_session_header_v0_t *hdr, uint32_t event_count_hint) {
    memset(hdr, 0, sizeof(*hdr));
    memcpy(hdr->header_magic, "PDSH", 4);
    hdr->header_version = 0; /* DRAFT/TBD */
    hdr->schema_version = 0;
    hdr->protocol_version = 0;
    memcpy(hdr->firmware_version, "draft-fw-0.0.1", 14);
    hdr->feature_algo_version = 0;
    hdr->sensor_profile_id = 0;
    hdr->imu_accel_range_g = 16;
    hdr->imu_gyro_range_dps = 2000;
    hdr->imu_odr_hz = 200;
    hdr->accel_scale_q16 = 1u << 16; /* DRAFT/TBD placeholder */
    hdr->gyro_scale_q16 = 1u << 16;
    hdr->accel_rms_scale_q16 = 1u << 16;
    hdr->gyro_rms_scale_q16 = 1u << 16;
    hdr->jerk_scale_q16 = 1u << 16;
    hdr->attitude_delta_scale_q16 = 1u << 16;
    hdr->audio_env_scale_q8 = 256;
    hdr->audio_transient_scale_q8 = 256;
    hdr->audio_ringdown_scale_q8 = 256;
    hdr->audio_noise_scale_q8 = 256;
    hdr->axis_map_id = 0;
    memcpy(hdr->calibration_id, "cal-draft-000001", 16);
    hdr->sport_selected = 0;
    hdr->session_start_unix_ms = 1700000000000ULL;
    memset(hdr->device_session_uuid, 0xAB, sizeof(hdr->device_session_uuid));
    hdr->event_count = event_count_hint;
    hdr->record_size_bytes = PADDLE_CE_V0_SIZE;
    hdr->supported_flags_mask = 0;
    hdr->session_status = 0; /* DRAFT/TBD */
}

static void fill_candidate_event(paddle_candidate_event_v0_t *ev, uint32_t seq) {
    memset(ev, 0, sizeof(*ev));
    ev->schema_version = 0;
    ev->event_flags = (uint8_t)(seq & 0xFFu);
    ev->event_sequence = seq;
    ev->event_start_ms = 1000u + seq * 10u;
    ev->total_event_duration_ms = 200;
    ev->preparation_duration_ms = 50;
    ev->forward_phase_duration_ms = 80;
    ev->follow_through_duration_ms = 70;
    ev->peak_gyro_xyz[0] = (int16_t)(100 + (int)seq);
    ev->peak_gyro_xyz[1] = -200;
    ev->peak_gyro_xyz[2] = 300;
    ev->peak_accel_xyz[0] = 1000;
    ev->peak_accel_xyz[1] = -1000;
    ev->peak_accel_xyz[2] = 16000;
    ev->gyro_rms_xyz[0] = 10;
    ev->gyro_rms_xyz[1] = 20;
    ev->gyro_rms_xyz[2] = 30;
    ev->accel_rms_xyz[0] = 100;
    ev->accel_rms_xyz[1] = 200;
    ev->accel_rms_xyz[2] = 300;
    ev->peak_jerk_proxy_raw = 55;
    ev->attitude_delta_xyz[0] = 1;
    ev->attitude_delta_xyz[1] = -2;
    ev->attitude_delta_xyz[2] = 3;
    ev->audio_envelope_peak_raw = 900;
    ev->audio_transient_band_energy_raw = 800;
    ev->audio_imu_transient_offset_ms = -12;
    ev->post_transient_ringdown_raw = 77;
    ev->pre_event_noise_energy_raw = 11;
    ev->quality_flags = 0x0001;
}

static void fill_trailer(paddle_session_trailer_v0_t *tr, uint32_t final_count, uint32_t first_seq, uint32_t last_seq) {
    memset(tr, 0, sizeof(*tr));
    memcpy(tr->trailer_magic, "PDST", 4);
    tr->trailer_version = 0; /* DRAFT/TBD */
    tr->schema_version = 0;
    tr->session_status = 1; /* DRAFT/TBD: completed */
    memset(tr->device_session_uuid, 0xAB, sizeof(tr->device_session_uuid));
    tr->final_event_count = final_count;
    tr->first_event_seq = first_seq;
    tr->last_event_seq = last_seq;
    tr->session_bytes = 0; /* DRAFT/TBD */
    tr->session_crc32_placeholder = 0; /* DRAFT/TBD digest placeholder */
    tr->checkpoint_index = 0;
    tr->checkpoint_offset = 0;
    tr->flags = 0;
}

static void test_init_and_empty_info(void) {
    uint8_t buf[8192];
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init ok");

    paddle_session_file_info_t info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "get_info ok");
    ASSERT_EQ_U32(info.event_count, 0, "event_count 0");
    ASSERT_EQ_U32(info.write_pos, 0, "write_pos 0");
    ASSERT_TRUE(info.header_written == false, "no header");
    ASSERT_TRUE(info.trailer_written == false, "no trailer");
}

static void test_write_header_events_checkpoint_trailer_and_recover(void) {
    uint8_t buf[8192];
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init");

    paddle_session_header_v0_t hdr;
    fill_header(&hdr, 0);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "write header");

    for (uint32_t i = 0; i < 5; ++i) {
        paddle_candidate_event_v0_t ev;
        fill_candidate_event(&ev, 100 + i);
        ASSERT_STATUS(paddle_session_file_append_event(&sf, &ev), PADDLE_JOURNAL_OK, "append event");
    }

    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "checkpoint");

    paddle_session_trailer_v0_t tr;
    fill_trailer(&tr, 5, 100, 104);
    ASSERT_STATUS(paddle_session_file_write_trailer(&sf, &tr), PADDLE_JOURNAL_OK, "write trailer");

    paddle_session_file_info_t info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info");
    ASSERT_EQ_U32(info.event_count, 5, "event_count 5");
    ASSERT_TRUE(info.header_written == true, "header written");
    ASSERT_TRUE(info.trailer_written == true, "trailer written");
    ASSERT_TRUE(info.overflowed == false, "not overflowed");

    /* Recover from same buffer (simulate reopen). */
    paddle_session_file_t sf2;
    ASSERT_STATUS(paddle_session_file_init(&sf2, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init sf2");
    ASSERT_STATUS(paddle_session_file_recover(&sf2), PADDLE_JOURNAL_OK, "recover");
    paddle_session_file_info_t info2;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &info2), PADDLE_JOURNAL_OK, "info2");
    ASSERT_EQ_U32(info2.event_count, 5, "recovered event_count 5");
    ASSERT_TRUE(info2.header_written == true, "recovered header_written");
    ASSERT_TRUE(info2.trailer_written == true, "recovered trailer_written");
}

static void test_read_back_header_events_trailer(void) {
    uint8_t buf[8192];
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init");

    paddle_session_header_v0_t hdr;
    fill_header(&hdr, 0);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "write header");

    for (uint32_t i = 0; i < 3; ++i) {
        paddle_candidate_event_v0_t ev;
        fill_candidate_event(&ev, 200 + i);
        ASSERT_STATUS(paddle_session_file_append_event(&sf, &ev), PADDLE_JOURNAL_OK, "append");
    }
    paddle_session_trailer_v0_t tr;
    fill_trailer(&tr, 3, 200, 202);
    ASSERT_STATUS(paddle_session_file_write_trailer(&sf, &tr), PADDLE_JOURNAL_OK, "write trailer");

    /* Read header */
    uint32_t off = 0;
    paddle_session_header_v0_t hdr2;
    ASSERT_STATUS(paddle_session_file_read_header(&sf, off, &hdr2, &off), PADDLE_JOURNAL_OK, "read header");
    ASSERT_TRUE(memcmp(hdr2.header_magic, "PDSH", 4) == 0, "header magic");

    /* Read events and verify CRC placeholder hooks via re-encode path. */
    for (uint32_t i = 0; i < 3; ++i) {
        paddle_candidate_event_v0_t ev2;
        ASSERT_STATUS(paddle_session_file_read_event(&sf, off, &ev2, &off), PADDLE_JOURNAL_OK, "read event");
        ASSERT_EQ_U32(ev2.event_sequence, 200u + i, "event seq");
        uint8_t reenc[PADDLE_CE_V0_SIZE];
        ASSERT_TRUE(paddle_candidate_event_v0_encode(reenc, &ev2) == 0, "reencode event");
        ASSERT_TRUE(paddle_candidate_event_v0_verify_crc_placeholder(reenc) == 1, "event CRC placeholder verifies");
    }

    /* Read trailer */
    paddle_session_trailer_v0_t tr2;
    ASSERT_STATUS(paddle_session_file_read_trailer(&sf, off, &tr2, &off), PADDLE_JOURNAL_OK, "read trailer");
    ASSERT_TRUE(memcmp(tr2.trailer_magic, "PDST", 4) == 0, "trailer magic");
    ASSERT_EQ_U32(tr2.final_event_count, 3, "trailer final count");
}

static void test_overflow(void) {
    uint8_t buf[256]; /* small buffer to force overflow */
    memset(buf, 0xFF, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init");
    paddle_session_header_v0_t hdr;
    fill_header(&hdr, 0);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "header fits");

    paddle_candidate_event_v0_t ev;
    fill_candidate_event(&ev, 1);
    paddle_journal_status_t st = PADDLE_JOURNAL_OK;
    int appended = 0;
    for (int i = 0; i < 100; ++i) {
        st = paddle_session_file_append_event(&sf, &ev);
        if (st == PADDLE_JOURNAL_ERR_FULL) break;
        ASSERT_STATUS(st, PADDLE_JOURNAL_OK, "append before full");
        appended++;
    }
    ASSERT_TRUE(st == PADDLE_JOURNAL_ERR_FULL, "overflow returns FULL");
    ASSERT_TRUE(appended >= 0, "some may fit");
    paddle_session_file_info_t info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info");
    ASSERT_TRUE(info.overflowed == true, "overflowed flag");
}

static void test_recover_torn_tail(void) {
    uint8_t buf[4096];
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init");

    paddle_session_header_v0_t hdr;
    fill_header(&hdr, 0);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "header");

    paddle_candidate_event_v0_t ev;
    fill_candidate_event(&ev, 50);
    ASSERT_STATUS(paddle_session_file_append_event(&sf, &ev), PADDLE_JOURNAL_OK, "event");
    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "checkpoint");

    paddle_session_file_info_t info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info");
    uint32_t good_end = info.write_pos;

    /* Corrupt one byte in the middle of last frame to simulate torn/corrupt tail. */
    if (good_end > 10) {
        buf[good_end - 5] ^= 0xFF; /* corrupt */
    }

    paddle_session_file_t sf2;
    ASSERT_STATUS(paddle_session_file_init(&sf2, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init sf2");
    ASSERT_STATUS(paddle_session_file_recover(&sf2), PADDLE_JOURNAL_OK, "recover");
    paddle_session_file_info_t info2;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &info2), PADDLE_JOURNAL_OK, "info2");
    ASSERT_TRUE(info2.recovered_from_torn_tail == true, "torn tail detected");
    ASSERT_TRUE(info2.write_pos <= good_end, "write_pos not past valid committed region in practice");
}

static void test_frame_crc_verification_hooks(void) {
    uint8_t buf[4096];
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init");

    paddle_session_header_v0_t hdr;
    fill_header(&hdr, 0);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "header");

    paddle_candidate_event_v0_t ev;
    fill_candidate_event(&ev, 7);
    ASSERT_STATUS(paddle_session_file_append_event(&sf, &ev), PADDLE_JOURNAL_OK, "append");

    paddle_session_frame_view_t frame;
    ASSERT_STATUS(paddle_session_file_read_frame(&sf, 0, &frame), PADDLE_JOURNAL_OK, "read frame 0");
    ASSERT_TRUE(paddle_session_file_verify_frame_crc(sf.buf, frame.frame_size) == 1, "frame CRC hook verifies");
    ASSERT_TRUE(paddle_session_file_verify_payload_crc(sf.buf, frame.frame_size) == 1, "payload CRC hook verifies");

    /* Corrupt payload byte; both hooks should detect corruption on that frame. */
    uint8_t saved = sf.buf[PADDLE_SESSION_FRAME_HEADER_SIZE];
    sf.buf[PADDLE_SESSION_FRAME_HEADER_SIZE] ^= 0x01u;
    ASSERT_TRUE(paddle_session_file_verify_payload_crc(sf.buf, frame.frame_size) == 0, "payload CRC hook detects corruption");
    ASSERT_TRUE(paddle_session_file_verify_frame_crc(sf.buf, frame.frame_size) == 0, "frame CRC hook detects corruption");
    sf.buf[PADDLE_SESSION_FRAME_HEADER_SIZE] = saved;

    /* Reader should reject corrupt frame when corruption is present. */
    sf.buf[PADDLE_SESSION_FRAME_HEADER_SIZE] ^= 0x01u;
    paddle_session_header_v0_t hdr_bad;
    ASSERT_STATUS(paddle_session_file_read_header(&sf, 0, &hdr_bad, NULL), PADDLE_JOURNAL_ERR_CORRUPT, "read_header rejects corrupt frame");
}

/* Demonstrate usage with mock flash buffer style (RAM-backed mock QSPI buffer). */
extern void mock_qspi_flash_reset(uint32_t capacity_bytes, uint32_t erase_sector_bytes);
extern uint8_t *mock_qspi_flash_buffer(void);

static void test_with_mock_flash_buffer(void) {
    mock_qspi_flash_reset(4096, 4096);
    uint8_t *m = mock_qspi_flash_buffer();
    /* Mock flash buffer is erased to 0xFF by reset; session_file treats 0xFFFF header as end-of-data. */
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, m, 4096), PADDLE_JOURNAL_OK, "init on mock flash buffer");
    paddle_session_header_v0_t hdr;
    fill_header(&hdr, 0);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "header on mock flash buffer");
    paddle_candidate_event_v0_t ev;
    fill_candidate_event(&ev, 1);
    ASSERT_STATUS(paddle_session_file_append_event(&sf, &ev), PADDLE_JOURNAL_OK, "event on mock flash buffer");
    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "checkpoint on mock flash buffer");

    /* Recover by rescanning same mock flash buffer. */
    paddle_session_file_t sf2;
    ASSERT_STATUS(paddle_session_file_init(&sf2, m, 4096), PADDLE_JOURNAL_OK, "reinit mock flash buffer");
    ASSERT_STATUS(paddle_session_file_recover(&sf2), PADDLE_JOURNAL_OK, "recover mock flash buffer");
    paddle_session_file_info_t info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &info), PADDLE_JOURNAL_OK, "info");
    ASSERT_TRUE(info.header_written == true, "header recovered from mock flash buffer");
    ASSERT_EQ_U32(info.event_count, 1, "event recovered from mock flash buffer");
}

int main(void) {
    test_init_and_empty_info();
    test_write_header_events_checkpoint_trailer_and_recover();
    test_read_back_header_events_trailer();
    test_overflow();
    test_recover_torn_tail();
    test_frame_crc_verification_hooks();
    test_with_mock_flash_buffer();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: session_file draft tests (header+events+checkpoint+trailer composition, CRC placeholder verification hooks, recover, overflow, torn tail)\n");
    return 0;
}

/*
 * DRAFT/TBD — Host cc integration test: flash_journal_backend mock QSPI +
 * session_file framing.
 *
 * Combines:
 * - flash_journal_backend configured/formatted on mock QSPI flash (NOR-like RAM
 *   model, erase-to-0xFF, program-clears-bits). DRAFT: NOT hardware-verified.
 * - session_file framing (header/event/checkpoint/trailer frames, CRC placeholder
 *   verification hooks) written into a mock-QSPI-backed buffer region.
 *
 * Scenario (DRAFT/TBD, NOT protocol-final):
 * 1) Reset mock QSPI, configure+format flash_journal_backend region, init backend.
 * 2) Write session_file header/events/checkpoint into mock-QSPI-backed buffer.
 * 3) Simulate reboot: lose RAM session_file/backend runtime state; mock QSPI persists.
 * 4) Re-init flash_journal_backend (recovery scan) and recover session_file.
 * 5) Continue session: append more events, checkpoint, write trailer.
 * 6) Reboot/recover again and verify committed bytes/counts are stable.
 *
 * DRAFT/TBD limitations:
 * - session_file writes by memcpy into caller buffer; it does not issue qspi
 *   program/erase calls. Mock QSPI buffer provides persistent backing and NOR
 *   semantics are covered separately by flash_journal_backend/mock tests.
 * - flash_journal_backend and session_file use different on-flash frame formats;
 *   this test keeps them in separate mock-QSPI regions to avoid format collision.
 * - CRC/digest/checkpoint params are placeholders (NOT protocol-final).
 * - Detector/threshold semantics are not involved; events are synthetic.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/storage/flash_journal_backend.c \
 *     firmware/storage/session_file.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/tests/mock_qspi_flash.c \
 *     firmware/tests/test_flash_journal_session_file_integration.c \
 *     -o /tmp/test_flash_journal_session_file_integration && \
 *     /tmp/test_flash_journal_session_file_integration
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_header_v0.h"
#include "firmware/protocol/session_trailer_v0.h"
#include "firmware/storage/flash_journal_backend.h"
#include "firmware/storage/session_file.h"
#include "firmware/tests/mock_qspi_flash.h"

/* Test-only helpers exposed by flash_journal_backend.c (DRAFT/TBD). */
extern void paddle_flash_journal_test_reset_state(void);
extern void paddle_flash_journal_test_simulate_reboot(void);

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

#define ASSERT_STATUS(got, want, msg) ASSERT_EQ_INT((int)(got), (int)(want), msg)
#define ASSERT_QSPI_STATUS(got, want, msg) ASSERT_EQ_INT((int)(got), (int)(want), msg)

static paddle_flash_journal_config_t make_fj_cfg(uint32_t region_addr, uint32_t size_bytes) {
    paddle_flash_journal_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.region_addr = region_addr;
    cfg.region_size_bytes = size_bytes;
    cfg.erase_unit_bytes = 4096;
    cfg.write_align_bytes = 1;
    cfg.reserved_margin_bytes = size_bytes / 5u; /* DRAFT/TBD: 20% planning margin */
    return cfg;
}

static void fill_draft_header(paddle_session_header_v0_t *hdr) {
    memset(hdr, 0, sizeof(*hdr));
    memcpy(hdr->header_magic, "PDSH", 4);
    hdr->header_version = 0; /* DRAFT/TBD */
    hdr->schema_version = 0; /* DRAFT/TBD */
    hdr->protocol_version = 0; /* DRAFT/TBD */
    memcpy(hdr->firmware_version, "draft-fj-sf-intg", 16);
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
    memcpy(hdr->calibration_id, "cal-fj-sf-intg01", 16);
    hdr->session_start_unix_ms = 1700000000000ULL; /* DRAFT/TBD */
    memset(hdr->device_session_uuid, 0xC7, sizeof(hdr->device_session_uuid));
    hdr->record_size_bytes = PADDLE_CE_V0_SIZE;
}

static void fill_draft_event(paddle_candidate_event_v0_t *ev, uint32_t seq) {
    memset(ev, 0, sizeof(*ev));
    ev->schema_version = 0; /* DRAFT/TBD */
    ev->event_flags = (uint8_t)(seq & 0xFFu);
    ev->event_sequence = seq;
    ev->event_start_ms = 1000u + seq * 25u;
    ev->total_event_duration_ms = 200;
    ev->preparation_duration_ms = 50;
    ev->forward_phase_duration_ms = 80;
    ev->follow_through_duration_ms = 70;
    ev->peak_gyro_xyz[0] = (int16_t)(100 + (int)seq);
    ev->peak_accel_xyz[2] = 16000;
    ev->audio_imu_transient_offset_ms = -10;
    ev->quality_flags = 0x0001;
}

static void fill_draft_trailer(paddle_session_trailer_v0_t *tr, uint32_t final_count,
                               uint32_t first_seq, uint32_t last_seq) {
    memset(tr, 0, sizeof(*tr));
    memcpy(tr->trailer_magic, "PDST", 4);
    tr->trailer_version = 0; /* DRAFT/TBD */
    tr->schema_version = 0; /* DRAFT/TBD */
    tr->session_status = 1; /* DRAFT/TBD: completed */
    memset(tr->device_session_uuid, 0xC7, sizeof(tr->device_session_uuid));
    tr->final_event_count = final_count;
    tr->first_event_seq = first_seq;
    tr->last_event_seq = last_seq;
    /* DRAFT/TBD: digest/checkpoint fields are placeholders. */
}

static void append_events(paddle_session_file_t *sf, uint32_t start_seq, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        paddle_candidate_event_v0_t ev;
        fill_draft_event(&ev, start_seq + i);
        ASSERT_STATUS(paddle_session_file_append_event(sf, &ev), PADDLE_JOURNAL_OK, "append event");
    }
}

static void verify_events_read_back(const paddle_session_file_t *sf, uint32_t expected_count,
                                    uint32_t expected_first_seq) {
    uint32_t off = 0;
    paddle_session_header_v0_t hdr;
    ASSERT_STATUS(paddle_session_file_read_header(sf, off, &hdr, &off), PADDLE_JOURNAL_OK, "read header");
    ASSERT_TRUE(memcmp(hdr.header_magic, "PDSH", 4) == 0, "header magic");
    for (uint32_t i = 0; i < expected_count; ++i) {
        paddle_candidate_event_v0_t ev;
        ASSERT_STATUS(paddle_session_file_read_event(sf, off, &ev, &off), PADDLE_JOURNAL_OK, "read event");
        ASSERT_EQ_U32(ev.event_sequence, expected_first_seq + i, "event sequence");
        /* DRAFT/TBD: verify codec CRC placeholder hook on re-encoded event. */
        uint8_t enc[PADDLE_CE_V0_SIZE];
        ASSERT_EQ_INT(paddle_candidate_event_v0_encode(enc, &ev), 0, "encode event");
        ASSERT_EQ_INT(paddle_candidate_event_v0_verify_crc_placeholder(enc), 1, "event CRC placeholder");
    }
}

static void test_flash_journal_backend_mock_qspi_with_session_file_framing(void) {
    /*
     * DRAFT/TBD: mock QSPI is the shared persistent NOR-like medium. We partition
     * it into two regions so flash_journal_backend and session_file (different frame
     * formats) do not collide:
     *   [0, 16KB)       flash_journal_backend region (formatted/managed by backend)
     *   [16KB, 32KB)    session_file framing region (backed by mock QSPI buffer)
     */
    const uint32_t flash_cap = 64u * 1024u;
    const uint32_t fj_region_addr = 0;
    const uint32_t fj_region_size = 16u * 1024u;
    const uint32_t sf_region_off = 16u * 1024u;
    const uint32_t sf_region_cap = 16u * 1024u;

    paddle_flash_journal_test_reset_state();
    mock_qspi_flash_reset(flash_cap, 4096);
    uint8_t *flash = mock_qspi_flash_buffer();
    ASSERT_TRUE(flash != NULL, "mock qspi buffer");
    ASSERT_TRUE(mock_qspi_flash_capacity() >= flash_cap, "mock qspi capacity");

    /* Phase 1: configure+format flash_journal_backend on mock QSPI. */
    paddle_flash_journal_config_t fj_cfg = make_fj_cfg(fj_region_addr, fj_region_size);
    ASSERT_STATUS(paddle_flash_journal_configure(&fj_cfg), PADDLE_JOURNAL_OK, "fj configure");
    ASSERT_QSPI_STATUS(paddle_qspi_init(), PADDLE_QSPI_OK, "qspi init");
    ASSERT_STATUS(paddle_flash_journal_format(), PADDLE_JOURNAL_OK, "fj format");
    ASSERT_STATUS(paddle_flash_journal_init(), PADDLE_JOURNAL_OK, "fj init");

    /* Append a small backend record so the backend region is not empty (DRAFT/TBD). */
    uint8_t fj_rec[32];
    memset(fj_rec, 0xA5, sizeof(fj_rec));
    ASSERT_STATUS(paddle_flash_journal_append_event(fj_rec, sizeof(fj_rec)), PADDLE_JOURNAL_OK, "fj append");
    ASSERT_STATUS(paddle_flash_journal_checkpoint(), PADDLE_JOURNAL_OK, "fj checkpoint");
    paddle_flash_journal_info_t fj_before;
    ASSERT_STATUS(paddle_flash_journal_get_info(&fj_before), PADDLE_JOURNAL_OK, "fj info before");
    ASSERT_EQ_U32(fj_before.event_count, 1, "fj event count before");

    /* Phase 2: write session_file framing into mock-QSPI-backed region. */
    uint8_t *sf_buf = flash + sf_region_off;
    memset(sf_buf, 0xFF, sf_region_cap); /* DRAFT/TBD: erased NOR tail marker */
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK, "sf init");

    paddle_session_header_v0_t hdr;
    fill_draft_header(&hdr);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "sf write header");
    append_events(&sf, 1000, 3);
    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0), PADDLE_JOURNAL_OK, "sf checkpoint");

    paddle_session_file_info_t sf_before;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &sf_before), PADDLE_JOURNAL_OK, "sf info before reboot");
    ASSERT_EQ_U32(sf_before.event_count, 3, "sf events before reboot");
    ASSERT_TRUE(sf_before.header_written, "sf header written");
    ASSERT_TRUE(sf_before.dirty == false, "sf clean after checkpoint");
    ASSERT_TRUE(sf_before.committed_pos > 0, "sf committed");

    uint8_t committed_snapshot[4096];
    ASSERT_TRUE(sf_before.committed_pos <= sizeof(committed_snapshot), "snapshot fits");
    memcpy(committed_snapshot, sf_buf, sf_before.committed_pos);

    /* Phase 3: simulated reboot - lose RAM state, mock QSPI persists. */
    paddle_flash_journal_test_simulate_reboot();
    /* Re-init flash_journal_backend: recovery scan over mock QSPI region. */
    ASSERT_STATUS(paddle_flash_journal_init(), PADDLE_JOURNAL_OK, "fj reinit after reboot");
    paddle_flash_journal_info_t fj_after;
    ASSERT_STATUS(paddle_flash_journal_get_info(&fj_after), PADDLE_JOURNAL_OK, "fj info after reboot");
    ASSERT_EQ_U32(fj_after.event_count, fj_before.event_count, "fj recovered count");
    ASSERT_EQ_U32(fj_after.used_bytes, fj_before.used_bytes, "fj recovered used_bytes");
    ASSERT_TRUE(fj_after.recovered_from_power_loss == false, "fj no torn tail");

    /* Recover session_file from the same mock-QSPI-backed buffer. */
    paddle_session_file_t sf2;
    ASSERT_STATUS(paddle_session_file_init(&sf2, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK, "sf2 init");
    ASSERT_STATUS(paddle_session_file_recover(&sf2), PADDLE_JOURNAL_OK, "sf2 recover");
    paddle_session_file_info_t sf_after;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &sf_after), PADDLE_JOURNAL_OK, "sf2 info after reboot");
    ASSERT_EQ_U32(sf_after.event_count, sf_before.event_count, "sf recovered event count");
    ASSERT_EQ_U32(sf_after.committed_pos, sf_before.committed_pos, "sf recovered committed_pos");
    ASSERT_EQ_U32(sf_after.write_pos, sf_before.write_pos, "sf recovered write_pos");
    ASSERT_TRUE(sf_after.header_written, "sf recovered header");
    ASSERT_TRUE(sf_after.recovered_from_torn_tail == false, "sf no torn tail");
    ASSERT_TRUE(memcmp(sf_buf, committed_snapshot, sf_before.committed_pos) == 0, "committed bytes preserved across reboot");
    verify_events_read_back(&sf2, 3, 1000);

    /* Phase 4: continue session after reboot/recover. */
    append_events(&sf2, 1003, 2);
    ASSERT_STATUS(paddle_session_file_checkpoint(&sf2, 0), PADDLE_JOURNAL_OK, "sf2 checkpoint after continue");

    paddle_session_file_info_t sf_cont;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &sf_cont), PADDLE_JOURNAL_OK, "sf2 info after continue");
    ASSERT_EQ_U32(sf_cont.event_count, 5, "sf continued event count");
    ASSERT_TRUE(sf_cont.dirty == false, "sf clean after continued checkpoint");

    paddle_session_trailer_v0_t tr;
    fill_draft_trailer(&tr, sf_cont.event_count, 1000, 1004);
    ASSERT_STATUS(paddle_session_file_write_trailer(&sf2, &tr), PADDLE_JOURNAL_OK, "sf2 write trailer");

    paddle_session_file_info_t sf_final;
    ASSERT_STATUS(paddle_session_file_get_info(&sf2, &sf_final), PADDLE_JOURNAL_OK, "sf2 final info");
    ASSERT_TRUE(sf_final.trailer_written, "sf trailer written");
    ASSERT_TRUE(sf_final.dirty == false, "sf clean after trailer");
    ASSERT_EQ_U32(sf_final.event_count, 5, "sf final event count");

    /* Phase 5: reboot/recover again; verify trailer and all events persist. */
    paddle_flash_journal_test_simulate_reboot();
    ASSERT_STATUS(paddle_flash_journal_init(), PADDLE_JOURNAL_OK, "fj reinit after final reboot");

    paddle_session_file_t sf3;
    ASSERT_STATUS(paddle_session_file_init(&sf3, sf_buf, sf_region_cap), PADDLE_JOURNAL_OK, "sf3 init");
    ASSERT_STATUS(paddle_session_file_recover(&sf3), PADDLE_JOURNAL_OK, "sf3 recover");
    paddle_session_file_info_t sf3_info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf3, &sf3_info), PADDLE_JOURNAL_OK, "sf3 info");
    ASSERT_EQ_U32(sf3_info.event_count, 5, "sf3 recovered event count");
    ASSERT_TRUE(sf3_info.header_written, "sf3 recovered header");
    ASSERT_TRUE(sf3_info.trailer_written, "sf3 recovered trailer");
    ASSERT_TRUE(sf3_info.recovered_from_torn_tail == false, "sf3 no torn tail");
    verify_events_read_back(&sf3, 5, 1000);

    uint32_t off = 0;
    paddle_session_trailer_v0_t tr2;
    ASSERT_STATUS(paddle_session_file_read_trailer(&sf3, off, &tr2, &off), PADDLE_JOURNAL_OK, "sf3 read trailer");
    ASSERT_EQ_U32(tr2.final_event_count, 5, "trailer final_event_count");
    ASSERT_EQ_U32(tr2.first_event_seq, 1000, "trailer first_event_seq");
    ASSERT_EQ_U32(tr2.last_event_seq, 1004, "trailer last_event_seq");

    /* Sanity: flash_journal_backend region still intact after session_file activity. */
    paddle_flash_journal_info_t fj_final;
    ASSERT_STATUS(paddle_flash_journal_get_info(&fj_final), PADDLE_JOURNAL_OK, "fj final info");
    ASSERT_EQ_U32(fj_final.event_count, 1, "fj still has 1 event");
}

int main(void) {
    printf("DRAFT/TBD: test_flash_journal_session_file_integration\n");
    test_flash_journal_backend_mock_qspi_with_session_file_framing();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: flash_journal_backend mock QSPI + session_file framing integration (write header/events/checkpoint, reboot, recover, continue; DRAFT/TBD)\n");
    return 0;
}

/*
 * Native C parity test for draft session-file golden vector.
 *
 * DRAFT / NOT FROZEN. Framing, CRC params, digest coverage, and checkpoint
 * semantics are placeholders and MUST NOT be treated as protocol-final.
 *
 * Composes/verifies using existing draft codecs/session_file APIs:
 * - firmware/protocol/session_header_v0.{h,c}
 * - firmware/protocol/candidate_event_v0.{h,c}
 * - firmware/protocol/session_trailer_v0.{h,c}
 * - firmware/storage/session_file.{h,c}
 *
 * Run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     test/native/test_session_file_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/storage/session_file.c \
 *     -o /tmp/test_session_file_v0_native
 *   /tmp/test_session_file_v0_native
 *
 * Optional: pass golden .bin path as argv[1].
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_header_v0.h"
#include "firmware/protocol/session_trailer_v0.h"
#include "firmware/storage/session_file.h"

#define GOLDEN_BIN_DEFAULT "protocol/golden/session-file-v0-example.bin"

static int g_failures = 0;

static void failf(const char *file, int line, const char *msg) {
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, msg);
    g_failures++;
}

#define ASSERT_TRUE(expr, msg) do { if (!(expr)) { failf(__FILE__, __LINE__, (msg)); } } while (0)
#define ASSERT_EQ_U32(got, want, name) do { \
    uint32_t _g = (uint32_t)(got); uint32_t _w = (uint32_t)(want); \
    if (_g != _w) { char _m[160]; snprintf(_m,sizeof(_m),"%s: got %u want %u",(name),(unsigned)_g,(unsigned)_w); failf(__FILE__,__LINE__,_m); } \
} while (0)
#define ASSERT_EQ_I32(got, want, name) do { \
    int32_t _g = (int32_t)(got); int32_t _w = (int32_t)(want); \
    if (_g != _w) { char _m[160]; snprintf(_m,sizeof(_m),"%s: got %d want %d",(name),(int)_g,(int)_w); failf(__FILE__,__LINE__,_m); } \
} while (0)
#define ASSERT_EQ_U64(got, want, name) do { \
    uint64_t _g = (uint64_t)(got); uint64_t _w = (uint64_t)(want); \
    if (_g != _w) { char _m[200]; snprintf(_m,sizeof(_m),"%s: got %llu want %llu",(name),(unsigned long long)_g,(unsigned long long)_w); failf(__FILE__,__LINE__,_m); } \
} while (0)
#define ASSERT_STATUS(got, want, name) do { \
    int _g = (int)(got); int _w = (int)(want); \
    if (_g != _w) { char _m[160]; snprintf(_m,sizeof(_m),"%s: status got %d want %d",(name),_g,_w); failf(__FILE__,__LINE__,_m); } \
} while (0)

static int read_file(const char *path, uint8_t *buf, size_t cap, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -2; }
    long n = ftell(f);
    if (n < 0) { fclose(f); return -3; }
    if ((size_t)n > cap) { fclose(f); return -4; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return -5; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) return -6;
    *out_len = got;
    return 0;
}

static void fill_golden_header(paddle_session_header_v0_t *hdr) {
    memset(hdr, 0, sizeof(*hdr));
    memcpy(hdr->header_magic, "PDSH", 4);
    hdr->header_version = 0;
    hdr->schema_version = 0;
    hdr->protocol_version = 0;
    memcpy(hdr->firmware_version, "fw0.0.0-draft", 13);
    hdr->feature_algo_version = 1;
    hdr->sensor_profile_id = 1;
    hdr->imu_accel_range_g = 16;
    hdr->imu_gyro_range_dps = 2000;
    hdr->imu_odr_hz = 200;
    hdr->accel_scale_q16 = 1048576u;
    hdr->gyro_scale_q16 = 1048576u;
    hdr->accel_rms_scale_q16 = 1048576u;
    hdr->gyro_rms_scale_q16 = 1048576u;
    hdr->jerk_scale_q16 = 1048576u;
    hdr->attitude_delta_scale_q16 = 1048576u;
    hdr->audio_env_scale_q8 = 256;
    hdr->audio_transient_scale_q8 = 256;
    hdr->audio_ringdown_scale_q8 = 256;
    hdr->audio_noise_scale_q8 = 256;
    hdr->axis_map_id = 1;
    memcpy(hdr->calibration_id, "cal-draft-001", 13);
    hdr->sport_selected = 0;
    hdr->session_start_unix_ms = 1735689600000ULL;
    const uint8_t uuid[16] = {0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef};
    memcpy(hdr->device_session_uuid, uuid, 16);
    hdr->event_count = 1; /* consistent single-event session */
    hdr->record_size_bytes = 64;
    hdr->supported_flags_mask = 0;
    hdr->session_status = 1;
}

static void fill_golden_event(paddle_candidate_event_v0_t *ev) {
    memset(ev, 0, sizeof(*ev));
    ev->schema_version = 0;
    ev->event_flags = 0;
    ev->event_sequence = 1;
    ev->event_start_ms = 12345;
    ev->total_event_duration_ms = 420;
    ev->preparation_duration_ms = 120;
    ev->forward_phase_duration_ms = 140;
    ev->follow_through_duration_ms = 160;
    ev->peak_gyro_xyz[0] = 1000; ev->peak_gyro_xyz[1] = -200; ev->peak_gyro_xyz[2] = 300;
    ev->peak_accel_xyz[0] = 4000; ev->peak_accel_xyz[1] = 100; ev->peak_accel_xyz[2] = -800;
    ev->gyro_rms_xyz[0] = 300; ev->gyro_rms_xyz[1] = 120; ev->gyro_rms_xyz[2] = 90;
    ev->accel_rms_xyz[0] = 900; ev->accel_rms_xyz[1] = 200; ev->accel_rms_xyz[2] = 300;
    ev->peak_jerk_proxy_raw = 450;
    ev->attitude_delta_xyz[0] = 10; ev->attitude_delta_xyz[1] = -5; ev->attitude_delta_xyz[2] = 20;
    ev->audio_envelope_peak_raw = 0;
    ev->audio_transient_band_energy_raw = 0;
    ev->audio_imu_transient_offset_ms = -32768;
    ev->post_transient_ringdown_raw = 0;
    ev->pre_event_noise_energy_raw = 0;
    ev->quality_flags = 0;
}

static void fill_golden_trailer(paddle_session_trailer_v0_t *tr, uint32_t session_bytes, uint32_t digest) {
    memset(tr, 0, sizeof(*tr));
    memcpy(tr->trailer_magic, "PDST", 4);
    tr->trailer_version = 0;
    tr->schema_version = 0;
    tr->session_status = 1;
    const uint8_t uuid[16] = {0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef};
    memcpy(tr->device_session_uuid, uuid, 16);
    tr->final_event_count = 1;
    tr->first_event_seq = 1;
    tr->last_event_seq = 1;
    tr->session_bytes = session_bytes; /* DRAFT/TBD example coverage */
    tr->session_crc32_placeholder = digest; /* DRAFT/TBD placeholder */
    tr->checkpoint_index = 0;
    tr->checkpoint_offset = 0;
    tr->flags = 0;
}

static void test_compose_matches_golden(const uint8_t *golden, size_t golden_len) {
    uint8_t buf[512];
    memset(buf, 0, sizeof(buf));
    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)), PADDLE_JOURNAL_OK, "init");

    paddle_session_header_v0_t hdr;
    fill_golden_header(&hdr);
    ASSERT_STATUS(paddle_session_file_write_header(&sf, &hdr), PADDLE_JOURNAL_OK, "write_header");

    paddle_candidate_event_v0_t ev;
    fill_golden_event(&ev);
    ASSERT_STATUS(paddle_session_file_append_event(&sf, &ev), PADDLE_JOURNAL_OK, "append_event");

    ASSERT_STATUS(paddle_session_file_checkpoint(&sf, 0 /* flags DRAFT/TBD */), PADDLE_JOURNAL_OK, "checkpoint");

    /* Trailer session_bytes/digest match golden's draft example values. */
    paddle_session_trailer_v0_t tr;
    fill_golden_trailer(&tr, 322u, 0x0A739D70u); /* DRAFT/TBD: digest placeholder value from golden */
    ASSERT_STATUS(paddle_session_file_write_trailer(&sf, &tr), PADDLE_JOURNAL_OK, "write_trailer");

    ASSERT_EQ_U32(sf.write_pos, (uint32_t)golden_len, "write_pos matches golden size");
    ASSERT_TRUE(memcmp(buf, golden, golden_len) == 0, "composed bytes match golden");
}

static void test_recover_and_read_golden(const uint8_t *golden, size_t golden_len) {
    uint8_t buf[512];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, golden, golden_len);

    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)golden_len), PADDLE_JOURNAL_OK, "init");
    ASSERT_STATUS(paddle_session_file_recover(&sf), PADDLE_JOURNAL_OK, "recover");

    paddle_session_file_info_t info;
    ASSERT_STATUS(paddle_session_file_get_info(&sf, &info), PADDLE_JOURNAL_OK, "info");
    ASSERT_TRUE(info.header_written, "header_written");
    ASSERT_TRUE(info.trailer_written, "trailer_written");
    ASSERT_EQ_U32(info.event_count, 1u, "event_count");
    ASSERT_TRUE(!info.recovered_from_torn_tail, "no torn tail");
    ASSERT_TRUE(!info.overflowed, "not overflowed");

    uint32_t off = 0;
    paddle_session_header_v0_t hdr;
    ASSERT_STATUS(paddle_session_file_read_header(&sf, off, &hdr, &off), PADDLE_JOURNAL_OK, "read_header");
    ASSERT_TRUE(memcmp(hdr.header_magic, "PDSH", 4) == 0, "header magic");
    ASSERT_EQ_U32(hdr.event_count, 1u, "header event_count");
    ASSERT_EQ_U64(hdr.session_start_unix_ms, 1735689600000ULL, "session_start_unix_ms");

    paddle_candidate_event_v0_t ev;
    ASSERT_STATUS(paddle_session_file_read_event(&sf, off, &ev, &off), PADDLE_JOURNAL_OK, "read_event");
    ASSERT_EQ_U32(ev.event_sequence, 1u, "event_sequence");
    ASSERT_EQ_U32(ev.event_start_ms, 12345u, "event_start_ms");
    ASSERT_EQ_U32(ev.total_event_duration_ms, 420u, "total_event_duration_ms");

    paddle_session_trailer_v0_t tr;
    ASSERT_STATUS(paddle_session_file_read_trailer(&sf, off, &tr, &off), PADDLE_JOURNAL_OK, "read_trailer");
    ASSERT_TRUE(memcmp(tr.trailer_magic, "PDST", 4) == 0, "trailer magic");
    ASSERT_EQ_U32(tr.final_event_count, 1u, "final_event_count");
    ASSERT_EQ_U32(tr.first_event_seq, 1u, "first_event_seq");
    ASSERT_EQ_U32(tr.last_event_seq, 1u, "last_event_seq");
    ASSERT_EQ_U32(tr.session_bytes, 322u, "session_bytes");
    ASSERT_EQ_U32(tr.session_crc32_placeholder, 0x0A739D70u, "session_crc32_placeholder");
}

static void test_frame_crc_hooks_detect_corruption(const uint8_t *golden, size_t golden_len) {
    uint8_t buf[512];
    memcpy(buf, golden, golden_len);

    paddle_session_file_t sf;
    ASSERT_STATUS(paddle_session_file_init(&sf, buf, (uint32_t)golden_len), PADDLE_JOURNAL_OK, "init");
    ASSERT_STATUS(paddle_session_file_recover(&sf), PADDLE_JOURNAL_OK, "recover");

    /* First frame is header at offset 0. */
    paddle_session_frame_view_t frame;
    ASSERT_STATUS(paddle_session_file_read_frame(&sf, 0, &frame), PADDLE_JOURNAL_OK, "read_frame");
    ASSERT_EQ_I32(paddle_session_file_verify_frame_crc(sf.buf, frame.frame_size), 1, "frame CRC ok");
    ASSERT_EQ_I32(paddle_session_file_verify_payload_crc(sf.buf, frame.frame_size), 1, "payload CRC ok");

    /* Corrupt payload byte in header frame. */
    uint8_t saved = sf.buf[PADDLE_SESSION_FRAME_HEADER_SIZE];
    sf.buf[PADDLE_SESSION_FRAME_HEADER_SIZE] ^= 0x01u;
    ASSERT_EQ_I32(paddle_session_file_verify_payload_crc(sf.buf, frame.frame_size), 0, "payload CRC detects");
    ASSERT_EQ_I32(paddle_session_file_verify_frame_crc(sf.buf, frame.frame_size), 0, "frame CRC detects");
    sf.buf[PADDLE_SESSION_FRAME_HEADER_SIZE] = saved;
}

int main(int argc, char **argv) {
    const char *path = (argc > 1) ? argv[1] : GOLDEN_BIN_DEFAULT;
    uint8_t golden[512];
    size_t golden_len = 0;
    int rc = read_file(path, golden, sizeof(golden), &golden_len);
    if (rc != 0) {
        fprintf(stderr, "FAIL: could not read golden bin '%s' (rc=%d)\n", path, rc);
        fprintf(stderr, "Hint: run from repo root, or pass golden .bin path as argv[1].\n");
        return 1;
    }

    test_compose_matches_golden(golden, golden_len);
    test_recover_and_read_golden(golden, golden_len);
    test_frame_crc_hooks_detect_corruption(golden, golden_len);

    if (g_failures != 0) {
        fprintf(stderr, "FAILED: %d assertion(s)\n", g_failures);
        return 1;
    }

    printf("PASS: session-file v0 golden parity (compose/recover/read via session_file APIs; CRC placeholders NOT FINAL)\n");
    return 0;
}

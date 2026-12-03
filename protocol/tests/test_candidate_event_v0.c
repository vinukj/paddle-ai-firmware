/*
 * Draft v0 candidate-event codec test harness (C).
 *
 * DRAFT / NOT FROZEN.
 * - Explicit little-endian encoding/decoding for the 64-byte record.
 * - CRC-16 uses PLACEHOLDER params (CRC-16/CCITT-FALSE) and is NOT
 *   protocol-final. Replace when protocol/schema/v0.md fixes CRC params.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     protocol/tests/test_candidate_event_v0.c -o /tmp/test_candidate_event_v0
 *   /tmp/test_candidate_event_v0
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECORD_SIZE 64
#define CRC_COVER_START 0
#define CRC_COVER_END_EXCLUSIVE 62
#define CRC_OFFSET 62

/* PLACEHOLDER ONLY - NOT PROTOCOL-FINAL. */
#define CRC16_PLACEHOLDER_POLY 0x1021u
#define CRC16_PLACEHOLDER_INIT 0xFFFFu
#define CRC16_PLACEHOLDER_XOROUT 0x0000u

typedef struct {
    uint8_t schema_version;
    uint8_t event_flags;
    uint32_t event_sequence;
    uint32_t event_start_ms;
    uint16_t total_duration_ms;
    uint16_t preparation_duration_ms;
    uint16_t forward_duration_ms;
    uint16_t follow_through_duration_ms;
    int16_t peak_gyro_xyz_raw[3];
    int16_t peak_accel_xyz_raw[3];
    uint16_t gyro_rms_xyz_raw[3];
    uint16_t accel_rms_xyz_raw[3];
    uint16_t peak_jerk_proxy_raw;
    int16_t attitude_delta_xyz_raw[3];
    uint16_t audio_envelope_peak_raw;
    uint16_t audio_transient_band_energy_raw;
    int16_t audio_imu_transient_offset_ms;
    uint16_t post_transient_ringdown_raw;
    uint16_t pre_event_noise_energy_raw;
    uint16_t quality_flags;
    uint16_t crc16;
} candidate_event_v0_t;

static uint16_t rd_u16_le(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}
static int16_t rd_i16_le(const uint8_t *b) { return (int16_t)rd_u16_le(b); }
static uint32_t rd_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}
static void wr_u16_le(uint8_t *b, uint16_t v) { b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)(v >> 8); }
static void wr_i16_le(uint8_t *b, int16_t v) { wr_u16_le(b, (uint16_t)v); }
static void wr_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF); b[3] = (uint8_t)((v >> 24) & 0xFF);
}

static uint16_t crc16_placeholder(const uint8_t *data, size_t len) {
    /* PLACEHOLDER ONLY - NOT PROTOCOL-FINAL. */
    uint16_t crc = CRC16_PLACEHOLDER_INIT;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int bit = 0; bit < 8; bit++) {
            if (crc & 0x8000u) crc = (uint16_t)((crc << 1) ^ CRC16_PLACEHOLDER_POLY);
            else crc = (uint16_t)(crc << 1);
        }
    }
    return (uint16_t)(crc ^ CRC16_PLACEHOLDER_XOROUT);
}

static int decode_candidate_event_v0(const uint8_t *bytes, size_t len, candidate_event_v0_t *out) {
    if (len != RECORD_SIZE) return -1;
    memset(out, 0, sizeof(*out));
    out->schema_version = bytes[0];
    out->event_flags = bytes[1];
    out->event_sequence = rd_u32_le(bytes + 2);
    out->event_start_ms = rd_u32_le(bytes + 6);
    out->total_duration_ms = rd_u16_le(bytes + 10);
    out->preparation_duration_ms = rd_u16_le(bytes + 12);
    out->forward_duration_ms = rd_u16_le(bytes + 14);
    out->follow_through_duration_ms = rd_u16_le(bytes + 16);
    for (int i = 0; i < 3; i++) {
        out->peak_gyro_xyz_raw[i] = rd_i16_le(bytes + 18 + i * 2);
        out->peak_accel_xyz_raw[i] = rd_i16_le(bytes + 24 + i * 2);
        out->gyro_rms_xyz_raw[i] = rd_u16_le(bytes + 30 + i * 2);
        out->accel_rms_xyz_raw[i] = rd_u16_le(bytes + 36 + i * 2);
        out->attitude_delta_xyz_raw[i] = rd_i16_le(bytes + 44 + i * 2);
    }
    out->peak_jerk_proxy_raw = rd_u16_le(bytes + 42);
    out->audio_envelope_peak_raw = rd_u16_le(bytes + 50);
    out->audio_transient_band_energy_raw = rd_u16_le(bytes + 52);
    out->audio_imu_transient_offset_ms = rd_i16_le(bytes + 54);
    out->post_transient_ringdown_raw = rd_u16_le(bytes + 56);
    out->pre_event_noise_energy_raw = rd_u16_le(bytes + 58);
    out->quality_flags = rd_u16_le(bytes + 60);
    out->crc16 = rd_u16_le(bytes + 62);
    return 0;
}

static void encode_candidate_event_v0(const candidate_event_v0_t *in, uint8_t out[RECORD_SIZE]) {
    memset(out, 0, RECORD_SIZE);
    out[0] = in->schema_version;
    out[1] = in->event_flags;
    wr_u32_le(out + 2, in->event_sequence);
    wr_u32_le(out + 6, in->event_start_ms);
    wr_u16_le(out + 10, in->total_duration_ms);
    wr_u16_le(out + 12, in->preparation_duration_ms);
    wr_u16_le(out + 14, in->forward_duration_ms);
    wr_u16_le(out + 16, in->follow_through_duration_ms);
    for (int i = 0; i < 3; i++) {
        wr_i16_le(out + 18 + i * 2, in->peak_gyro_xyz_raw[i]);
        wr_i16_le(out + 24 + i * 2, in->peak_accel_xyz_raw[i]);
        wr_u16_le(out + 30 + i * 2, in->gyro_rms_xyz_raw[i]);
        wr_u16_le(out + 36 + i * 2, in->accel_rms_xyz_raw[i]);
        wr_i16_le(out + 44 + i * 2, in->attitude_delta_xyz_raw[i]);
    }
    wr_u16_le(out + 42, in->peak_jerk_proxy_raw);
    wr_u16_le(out + 50, in->audio_envelope_peak_raw);
    wr_u16_le(out + 52, in->audio_transient_band_energy_raw);
    wr_i16_le(out + 54, in->audio_imu_transient_offset_ms);
    wr_u16_le(out + 56, in->post_transient_ringdown_raw);
    wr_u16_le(out + 58, in->pre_event_noise_energy_raw);
    wr_u16_le(out + 60, in->quality_flags);
    uint16_t crc = crc16_placeholder(out, CRC_COVER_END_EXCLUSIVE);
    wr_u16_le(out + CRC_OFFSET, crc);
}

static int read_file(const char *path, uint8_t *buf, size_t cap, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || (size_t)n > cap) { fclose(f); return -2; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) return -3;
    *out_len = got;
    return 0;
}

static int fail(const char *msg) { fprintf(stderr, "FAIL: %s\n", msg); return 1; }

int main(void) {
    const char *path = "protocol/golden/candidate-event-v0-example.bin";
    uint8_t bin[RECORD_SIZE];
    size_t n = 0;
    if (read_file(path, bin, sizeof(bin), &n) != 0) return fail("could not read golden .bin");
    if (n != RECORD_SIZE) return fail("golden .bin size != 64");

    candidate_event_v0_t ev;
    if (decode_candidate_event_v0(bin, n, &ev) != 0) return fail("decode failed");

    if (ev.schema_version != 0) return fail("schema_version");
    if (ev.event_sequence != 1) return fail("event_sequence");
    if (ev.event_start_ms != 12345) return fail("event_start_ms");
    if (ev.total_duration_ms != 420) return fail("total_duration_ms");
    if (ev.preparation_duration_ms != 120) return fail("preparation_duration_ms");
    if (ev.forward_duration_ms != 140) return fail("forward_duration_ms");
    if (ev.follow_through_duration_ms != 160) return fail("follow_through_duration_ms");
    if (ev.peak_gyro_xyz_raw[0] != 1000 || ev.peak_gyro_xyz_raw[1] != -200 || ev.peak_gyro_xyz_raw[2] != 300) return fail("peak_gyro");
    if (ev.peak_accel_xyz_raw[0] != 4000 || ev.peak_accel_xyz_raw[1] != 100 || ev.peak_accel_xyz_raw[2] != -800) return fail("peak_accel");
    if (ev.gyro_rms_xyz_raw[0] != 300 || ev.gyro_rms_xyz_raw[1] != 120 || ev.gyro_rms_xyz_raw[2] != 90) return fail("gyro_rms");
    if (ev.accel_rms_xyz_raw[0] != 900 || ev.accel_rms_xyz_raw[1] != 200 || ev.accel_rms_xyz_raw[2] != 300) return fail("accel_rms");
    if (ev.peak_jerk_proxy_raw != 450) return fail("jerk");
    if (ev.attitude_delta_xyz_raw[0] != 10 || ev.attitude_delta_xyz_raw[1] != -5 || ev.attitude_delta_xyz_raw[2] != 20) return fail("attitude");
    if (ev.audio_imu_transient_offset_ms != -32768) return fail("audio transient sentinel");
    if (ev.quality_flags != 0) return fail("quality_flags");

    uint16_t computed = crc16_placeholder(bin, CRC_COVER_END_EXCLUSIVE);
    if (computed != ev.crc16) return fail("placeholder CRC mismatch (draft params)");
    if (ev.crc16 != 0x994Bu) return fail("expected draft placeholder CRC value");

    uint8_t enc[RECORD_SIZE];
    encode_candidate_event_v0(&ev, enc);
    if (memcmp(enc, bin, RECORD_SIZE) != 0) return fail("encode round-trip mismatch");

    /* Corruption check - placeholder CRC detects accidental change. */
    uint8_t corrupt[RECORD_SIZE];
    memcpy(corrupt, bin, RECORD_SIZE);
    corrupt[10] ^= 1;
    uint16_t corrupt_crc = crc16_placeholder(corrupt, CRC_COVER_END_EXCLUSIVE);
    if (corrupt_crc == rd_u16_le(corrupt + CRC_OFFSET)) return fail("corruption not detected");

    printf("PASS: draft v0 candidate event codec (CRC placeholder=%s, NOT FINAL)\n", "CRC-16/CCITT-FALSE");
    return 0;
}

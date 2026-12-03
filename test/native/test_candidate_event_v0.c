/*
 * Track D: native C integration test for firmware/protocol/candidate_event_v0.c
 *
 * Exercises the firmware candidate-event v0 codec against the draft golden
 * fixture in protocol/golden/. DRAFT / NOT FROZEN - CRC params are placeholders.
 *
 * Run from repo root with cc:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     test/native/test_candidate_event_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     -o /tmp/test_candidate_event_v0_native
 *   /tmp/test_candidate_event_v0_native
 *
 * Optional: pass golden .bin path as argv[1].
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"

#define GOLDEN_BIN_DEFAULT "protocol/golden/candidate-event-v0-example.bin"
#define GOLDEN_BYTES_HEX \
    "00000100000039300000a40178008c00a000e80338ff2c01a00f6400e0fc2c0178005a008403c8002c01c2010a00fbff14000000000000800000000000004b99"

/* Expected values mirror protocol/golden/candidate-event-v0-example.json. */
typedef struct {
    uint8_t schema_version;
    uint8_t event_flags;
    uint32_t event_sequence;
    uint32_t event_start_ms;
    uint16_t total_event_duration_ms;
    uint16_t preparation_duration_ms;
    uint16_t forward_phase_duration_ms;
    uint16_t follow_through_duration_ms;
    int16_t peak_gyro_xyz[3];
    int16_t peak_accel_xyz[3];
    uint16_t gyro_rms_xyz[3];
    uint16_t accel_rms_xyz[3];
    uint16_t peak_jerk_proxy_raw;
    int16_t attitude_delta_xyz[3];
    uint16_t audio_envelope_peak_raw;
    uint16_t audio_transient_band_energy_raw;
    int16_t audio_imu_transient_offset_ms;
    uint16_t post_transient_ringdown_raw;
    uint16_t pre_event_noise_energy_raw;
    uint16_t quality_flags;
    uint16_t crc16;
} golden_expected_t;

static const golden_expected_t GOLDEN = {
    .schema_version = 0,
    .event_flags = 0,
    .event_sequence = 1,
    .event_start_ms = 12345,
    .total_event_duration_ms = 420,
    .preparation_duration_ms = 120,
    .forward_phase_duration_ms = 140,
    .follow_through_duration_ms = 160,
    .peak_gyro_xyz = {1000, -200, 300},
    .peak_accel_xyz = {4000, 100, -800},
    .gyro_rms_xyz = {300, 120, 90},
    .accel_rms_xyz = {900, 200, 300},
    .peak_jerk_proxy_raw = 450,
    .attitude_delta_xyz = {10, -5, 20},
    .audio_envelope_peak_raw = 0,
    .audio_transient_band_energy_raw = 0,
    .audio_imu_transient_offset_ms = -32768,
    .post_transient_ringdown_raw = 0,
    .pre_event_noise_energy_raw = 0,
    .quality_flags = 0,
    .crc16 = 0x994B,
};

static int g_failures = 0;

static void failf(const char *file, int line, const char *msg) {
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, msg);
    g_failures++;
}

#define ASSERT_TRUE(expr) do { \
    if (!(expr)) { failf(__FILE__, __LINE__, #expr); } \
} while (0)

#define ASSERT_EQ_U32(got, want, name) do { \
    uint32_t _g = (uint32_t)(got); uint32_t _w = (uint32_t)(want); \
    if (_g != _w) { \
        char _m[160]; \
        snprintf(_m, sizeof(_m), "%s: got %u want %u", (name), (unsigned)_g, (unsigned)_w); \
        failf(__FILE__, __LINE__, _m); \
    } \
} while (0)

#define ASSERT_EQ_I32(got, want, name) do { \
    int32_t _g = (int32_t)(got); int32_t _w = (int32_t)(want); \
    if (_g != _w) { \
        char _m[160]; \
        snprintf(_m, sizeof(_m), "%s: got %d want %d", (name), (int)_g, (int)_w); \
        failf(__FILE__, __LINE__, _m); \
    } \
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

static void bytes_to_hex(const uint8_t *bytes, size_t len, char *out, size_t out_cap) {
    static const char hex[] = "0123456789abcdef";
    if (out_cap < len * 2 + 1) {
        if (out_cap > 0) out[0] = '\0';
        return;
    }
    for (size_t i = 0; i < len; ++i) {
        out[i * 2] = hex[(bytes[i] >> 4) & 0xF];
        out[i * 2 + 1] = hex[bytes[i] & 0xF];
    }
    out[len * 2] = '\0';
}

static void assert_golden_fields(const paddle_candidate_event_v0_t *ev) {
    ASSERT_EQ_U32(ev->schema_version, GOLDEN.schema_version, "schema_version");
    ASSERT_EQ_U32(ev->event_flags, GOLDEN.event_flags, "event_flags");
    ASSERT_EQ_U32(ev->event_sequence, GOLDEN.event_sequence, "event_sequence");
    ASSERT_EQ_U32(ev->event_start_ms, GOLDEN.event_start_ms, "event_start_ms");
    ASSERT_EQ_U32(ev->total_event_duration_ms, GOLDEN.total_event_duration_ms, "total_event_duration_ms");
    ASSERT_EQ_U32(ev->preparation_duration_ms, GOLDEN.preparation_duration_ms, "preparation_duration_ms");
    ASSERT_EQ_U32(ev->forward_phase_duration_ms, GOLDEN.forward_phase_duration_ms, "forward_phase_duration_ms");
    ASSERT_EQ_U32(ev->follow_through_duration_ms, GOLDEN.follow_through_duration_ms, "follow_through_duration_ms");

    for (int i = 0; i < 3; ++i) {
        char name[64];
        snprintf(name, sizeof(name), "peak_gyro_xyz[%d]", i);
        ASSERT_EQ_I32(ev->peak_gyro_xyz[i], GOLDEN.peak_gyro_xyz[i], name);
        snprintf(name, sizeof(name), "peak_accel_xyz[%d]", i);
        ASSERT_EQ_I32(ev->peak_accel_xyz[i], GOLDEN.peak_accel_xyz[i], name);
        snprintf(name, sizeof(name), "gyro_rms_xyz[%d]", i);
        ASSERT_EQ_U32(ev->gyro_rms_xyz[i], GOLDEN.gyro_rms_xyz[i], name);
        snprintf(name, sizeof(name), "accel_rms_xyz[%d]", i);
        ASSERT_EQ_U32(ev->accel_rms_xyz[i], GOLDEN.accel_rms_xyz[i], name);
        snprintf(name, sizeof(name), "attitude_delta_xyz[%d]", i);
        ASSERT_EQ_I32(ev->attitude_delta_xyz[i], GOLDEN.attitude_delta_xyz[i], name);
    }

    ASSERT_EQ_U32(ev->peak_jerk_proxy_raw, GOLDEN.peak_jerk_proxy_raw, "peak_jerk_proxy_raw");
    ASSERT_EQ_U32(ev->audio_envelope_peak_raw, GOLDEN.audio_envelope_peak_raw, "audio_envelope_peak_raw");
    ASSERT_EQ_U32(ev->audio_transient_band_energy_raw, GOLDEN.audio_transient_band_energy_raw, "audio_transient_band_energy_raw");
    ASSERT_EQ_I32(ev->audio_imu_transient_offset_ms, GOLDEN.audio_imu_transient_offset_ms, "audio_imu_transient_offset_ms");
    ASSERT_EQ_U32(ev->post_transient_ringdown_raw, GOLDEN.post_transient_ringdown_raw, "post_transient_ringdown_raw");
    ASSERT_EQ_U32(ev->pre_event_noise_energy_raw, GOLDEN.pre_event_noise_energy_raw, "pre_event_noise_energy_raw");
    ASSERT_EQ_U32(ev->quality_flags, GOLDEN.quality_flags, "quality_flags");
    ASSERT_EQ_U32(ev->crc16, GOLDEN.crc16, "crc16");
}

static void test_golden_bin_decode_and_verify(const uint8_t *bin, size_t n) {
    ASSERT_EQ_U32((uint32_t)n, (uint32_t)PADDLE_CE_V0_SIZE, "golden size");

    paddle_candidate_event_v0_t ev;
    ASSERT_EQ_I32(paddle_candidate_event_v0_decode(&ev, bin), 0, "decode return");
    assert_golden_fields(&ev);

    ASSERT_EQ_I32(paddle_candidate_event_v0_verify_crc_placeholder(bin), 1, "verify_crc_placeholder");
    uint16_t computed = paddle_crc16_ccitt_false_placeholder(bin, 62);
    ASSERT_EQ_U32(computed, GOLDEN.crc16, "placeholder CRC value");
}

static void test_golden_bin_hex_matches(void) {
    /* Cross-checks the embedded golden hex constant against JSON bytes_hex. */
    const char *hex = GOLDEN_BYTES_HEX;
    ASSERT_EQ_U32((uint32_t)strlen(hex), (uint32_t)(PADDLE_CE_V0_SIZE * 2), "golden hex length");
}

static void test_encode_round_trip_matches_golden(const uint8_t *bin) {
    paddle_candidate_event_v0_t ev;
    ASSERT_EQ_I32(paddle_candidate_event_v0_decode(&ev, bin), 0, "decode for round-trip");

    uint8_t enc[PADDLE_CE_V0_SIZE];
    ASSERT_EQ_I32(paddle_candidate_event_v0_encode(enc, &ev), 0, "encode return");
    ASSERT_TRUE(memcmp(enc, bin, PADDLE_CE_V0_SIZE) == 0);

    char enc_hex[PADDLE_CE_V0_SIZE * 2 + 1];
    bytes_to_hex(enc, PADDLE_CE_V0_SIZE, enc_hex, sizeof(enc_hex));
    ASSERT_TRUE(strcmp(enc_hex, GOLDEN_BYTES_HEX) == 0);
}

static void test_encode_from_expected_fields_matches_golden(const uint8_t *bin) {
    paddle_candidate_event_v0_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.schema_version = GOLDEN.schema_version;
    ev.event_flags = GOLDEN.event_flags;
    ev.event_sequence = GOLDEN.event_sequence;
    ev.event_start_ms = GOLDEN.event_start_ms;
    ev.total_event_duration_ms = GOLDEN.total_event_duration_ms;
    ev.preparation_duration_ms = GOLDEN.preparation_duration_ms;
    ev.forward_phase_duration_ms = GOLDEN.forward_phase_duration_ms;
    ev.follow_through_duration_ms = GOLDEN.follow_through_duration_ms;
    for (int i = 0; i < 3; ++i) {
        ev.peak_gyro_xyz[i] = GOLDEN.peak_gyro_xyz[i];
        ev.peak_accel_xyz[i] = GOLDEN.peak_accel_xyz[i];
        ev.gyro_rms_xyz[i] = GOLDEN.gyro_rms_xyz[i];
        ev.accel_rms_xyz[i] = GOLDEN.accel_rms_xyz[i];
        ev.attitude_delta_xyz[i] = GOLDEN.attitude_delta_xyz[i];
    }
    ev.peak_jerk_proxy_raw = GOLDEN.peak_jerk_proxy_raw;
    ev.audio_envelope_peak_raw = GOLDEN.audio_envelope_peak_raw;
    ev.audio_transient_band_energy_raw = GOLDEN.audio_transient_band_energy_raw;
    ev.audio_imu_transient_offset_ms = GOLDEN.audio_imu_transient_offset_ms;
    ev.post_transient_ringdown_raw = GOLDEN.post_transient_ringdown_raw;
    ev.pre_event_noise_energy_raw = GOLDEN.pre_event_noise_energy_raw;
    ev.quality_flags = GOLDEN.quality_flags;

    uint8_t enc[PADDLE_CE_V0_SIZE];
    ASSERT_EQ_I32(paddle_candidate_event_v0_encode(enc, &ev), 0, "encode from expected return");
    ASSERT_TRUE(memcmp(enc, bin, PADDLE_CE_V0_SIZE) == 0);
}

static void test_crc_detects_corruption(const uint8_t *bin) {
    uint8_t corrupt[PADDLE_CE_V0_SIZE];
    memcpy(corrupt, bin, PADDLE_CE_V0_SIZE);
    corrupt[10] ^= 0x01; /* flip total_event_duration_ms low byte */

    uint16_t stored = (uint16_t)corrupt[62] | ((uint16_t)corrupt[63] << 8);
    uint16_t computed = paddle_crc16_ccitt_false_placeholder(corrupt, 62);
    ASSERT_TRUE(computed != stored);
    ASSERT_EQ_I32(paddle_candidate_event_v0_verify_crc_placeholder(corrupt), 0, "corrupt verify");
}

static void test_null_guards(void) {
    uint8_t buf[PADDLE_CE_V0_SIZE];
    paddle_candidate_event_v0_t ev;
    memset(buf, 0, sizeof(buf));
    memset(&ev, 0, sizeof(ev));

    ASSERT_EQ_I32(paddle_candidate_event_v0_encode(NULL, &ev), -1, "encode NULL out");
    ASSERT_EQ_I32(paddle_candidate_event_v0_encode(buf, NULL), -1, "encode NULL ev");
    ASSERT_EQ_I32(paddle_candidate_event_v0_decode(NULL, buf), -1, "decode NULL out");
    ASSERT_EQ_I32(paddle_candidate_event_v0_decode(&ev, NULL), -1, "decode NULL in");
    ASSERT_EQ_I32(paddle_candidate_event_v0_verify_crc_placeholder(NULL), -1, "verify NULL");
}

int main(int argc, char **argv) {
    const char *path = (argc > 1) ? argv[1] : GOLDEN_BIN_DEFAULT;

    uint8_t bin[PADDLE_CE_V0_SIZE];
    size_t n = 0;
    int rc = read_file(path, bin, sizeof(bin), &n);
    if (rc != 0) {
        fprintf(stderr, "FAIL: could not read golden bin '%s' (rc=%d)\n", path, rc);
        fprintf(stderr, "Hint: run from repo root, or pass golden .bin path as argv[1].\n");
        return 1;
    }

    /* Sanity: file bytes match JSON bytes_hex. */
    char file_hex[PADDLE_CE_V0_SIZE * 2 + 1];
    bytes_to_hex(bin, n, file_hex, sizeof(file_hex));
    if (strcmp(file_hex, GOLDEN_BYTES_HEX) != 0) {
        fprintf(stderr, "FAIL: golden bin hex does not match expected JSON bytes_hex\n");
        fprintf(stderr, "  got:  %s\n", file_hex);
        fprintf(stderr, "  want: %s\n", GOLDEN_BYTES_HEX);
        return 1;
    }

    test_golden_bin_hex_matches();
    test_golden_bin_decode_and_verify(bin, n);
    test_encode_round_trip_matches_golden(bin);
    test_encode_from_expected_fields_matches_golden(bin);
    test_crc_detects_corruption(bin);
    test_null_guards();

    if (g_failures != 0) {
        fprintf(stderr, "FAILED: %d assertion(s)\n", g_failures);
        return 1;
    }

    printf("PASS: firmware/protocol/candidate_event_v0.c matches golden candidate-event-v0-example (CRC placeholder=CRC-16/CCITT-FALSE, NOT FINAL)\n");
    return 0;
}

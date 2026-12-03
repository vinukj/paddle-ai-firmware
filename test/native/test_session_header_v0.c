/*
 * Native C test for firmware/protocol/session_header_v0.c
 * DRAFT / NOT FROZEN. CRC16 is placeholder (CCITT-FALSE over bytes 0-123).
 *
 * Run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     test/native/test_session_header_v0.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     -o /tmp/test_session_header_v0_native
 *   /tmp/test_session_header_v0_native
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_header_v0.h"

#define GOLDEN_BIN_DEFAULT "protocol/golden/session-header-v0-example.bin"

static int g_failures = 0;

static void failf(const char *file, int line, const char *msg) {
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, msg);
    g_failures++;
}

#define ASSERT_TRUE(expr) do { if (!(expr)) { failf(__FILE__, __LINE__, #expr); } } while (0)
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

static void assert_fixed_ascii(const char *got, const char *want, size_t n, const char *name) {
    if (strncmp(got, want, n) != 0) {
        char _m[200];
        snprintf(_m, sizeof(_m), "%s: mismatch", name);
        failf(__FILE__, __LINE__, _m);
    }
}

static void test_golden_decode_verify(const uint8_t *bin, size_t n) {
    ASSERT_EQ_U32((uint32_t)n, (uint32_t)PADDLE_SH_V0_SIZE, "header size");
    ASSERT_EQ_I32(paddle_session_header_v0_verify_crc_placeholder(bin), 1, "header crc verify");

    paddle_session_header_v0_t hdr;
    ASSERT_EQ_I32(paddle_session_header_v0_decode(&hdr, bin), 0, "decode");
    ASSERT_TRUE(memcmp(hdr.header_magic, "PDSH", 4) == 0);
    ASSERT_EQ_U32(hdr.header_version, 0, "header_version");
    ASSERT_EQ_U32(hdr.schema_version, 0, "schema_version");
    ASSERT_EQ_U32(hdr.protocol_version, 0, "protocol_version");
    assert_fixed_ascii(hdr.firmware_version, "fw0.0.0-draft\0\0\0", 16, "firmware_version");
    ASSERT_EQ_U32(hdr.feature_algo_version, 1, "feature_algo_version");
    ASSERT_EQ_U32(hdr.sensor_profile_id, 1, "sensor_profile_id");
    ASSERT_EQ_U32(hdr.imu_accel_range_g, 16, "imu_accel_range_g");
    ASSERT_EQ_U32(hdr.imu_gyro_range_dps, 2000, "imu_gyro_range_dps");
    ASSERT_EQ_U32(hdr.imu_odr_hz, 200, "imu_odr_hz");
    ASSERT_EQ_U32(hdr.accel_scale_q16, 1048576u, "accel_scale_q16");
    ASSERT_EQ_U32(hdr.gyro_scale_q16, 1048576u, "gyro_scale_q16");
    ASSERT_EQ_U32(hdr.accel_rms_scale_q16, 1048576u, "accel_rms_scale_q16");
    ASSERT_EQ_U32(hdr.gyro_rms_scale_q16, 1048576u, "gyro_rms_scale_q16");
    ASSERT_EQ_U32(hdr.jerk_scale_q16, 1048576u, "jerk_scale_q16");
    ASSERT_EQ_U32(hdr.attitude_delta_scale_q16, 1048576u, "attitude_delta_scale_q16");
    ASSERT_EQ_U32(hdr.audio_env_scale_q8, 256u, "audio_env_scale_q8");
    ASSERT_EQ_U32(hdr.audio_transient_scale_q8, 256u, "audio_transient_scale_q8");
    ASSERT_EQ_U32(hdr.audio_ringdown_scale_q8, 256u, "audio_ringdown_scale_q8");
    ASSERT_EQ_U32(hdr.audio_noise_scale_q8, 256u, "audio_noise_scale_q8");
    ASSERT_EQ_U32(hdr.axis_map_id, 1, "axis_map_id");
    assert_fixed_ascii(hdr.calibration_id, "cal-draft-001\0\0\0", 16, "calibration_id");
    ASSERT_EQ_U32(hdr.sport_selected, 0, "sport_selected");
    for (int i = 0; i < 3; ++i) ASSERT_EQ_U32(hdr.reserved0[i], 0, "reserved0[i]");
    ASSERT_EQ_U64(hdr.session_start_unix_ms, 1735689600000ULL, "session_start_unix_ms");
    const uint8_t expected_uuid[16] = {0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef};
    ASSERT_TRUE(memcmp(hdr.device_session_uuid, expected_uuid, 16) == 0);
    ASSERT_EQ_U32(hdr.event_count, 3, "event_count");
    ASSERT_EQ_U32(hdr.record_size_bytes, 64, "record_size_bytes");
    ASSERT_EQ_U32(hdr.supported_flags_mask, 0, "supported_flags_mask");
    ASSERT_EQ_U32(hdr.session_status, 1, "session_status");
    for (int i = 0; i < 3; ++i) ASSERT_EQ_U32(hdr.reserved1[i], 0, "reserved1[i]");
    ASSERT_EQ_U32(hdr.header_crc16, 43262u, "header_crc16");
    for (int i = 0; i < 2; ++i) ASSERT_EQ_U32(hdr.reserved2[i], 0, "reserved2[i]");

    uint16_t computed = paddle_crc16_ccitt_false_placeholder(bin, PADDLE_SH_V0_CRC_COVER_BYTES);
    ASSERT_EQ_U32(computed, 43262u, "computed crc16");
}

static void test_roundtrip(const uint8_t *bin) {
    paddle_session_header_v0_t hdr;
    ASSERT_EQ_I32(paddle_session_header_v0_decode(&hdr, bin), 0, "decode for roundtrip");
    uint8_t enc[PADDLE_SH_V0_SIZE];
    ASSERT_EQ_I32(paddle_session_header_v0_encode(enc, &hdr), 0, "encode");
    ASSERT_TRUE(memcmp(enc, bin, PADDLE_SH_V0_SIZE) == 0);
}

static void test_encode_from_fields_matches_golden(const uint8_t *bin) {
    paddle_session_header_v0_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.header_magic, "PDSH", 4);
    hdr.header_version = 0;
    hdr.schema_version = 0;
    hdr.protocol_version = 0;
    memcpy(hdr.firmware_version, "fw0.0.0-draft", 13);
    hdr.feature_algo_version = 1;
    hdr.sensor_profile_id = 1;
    hdr.imu_accel_range_g = 16;
    hdr.imu_gyro_range_dps = 2000;
    hdr.imu_odr_hz = 200;
    hdr.accel_scale_q16 = 1048576u;
    hdr.gyro_scale_q16 = 1048576u;
    hdr.accel_rms_scale_q16 = 1048576u;
    hdr.gyro_rms_scale_q16 = 1048576u;
    hdr.jerk_scale_q16 = 1048576u;
    hdr.attitude_delta_scale_q16 = 1048576u;
    hdr.audio_env_scale_q8 = 256;
    hdr.audio_transient_scale_q8 = 256;
    hdr.audio_ringdown_scale_q8 = 256;
    hdr.audio_noise_scale_q8 = 256;
    hdr.axis_map_id = 1;
    memcpy(hdr.calibration_id, "cal-draft-001", 13);
    hdr.sport_selected = 0;
    hdr.session_start_unix_ms = 1735689600000ULL;
    const uint8_t uuid[16] = {0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef};
    memcpy(hdr.device_session_uuid, uuid, 16);
    hdr.event_count = 3;
    hdr.record_size_bytes = 64;
    hdr.supported_flags_mask = 0;
    hdr.session_status = 1;

    uint8_t enc[PADDLE_SH_V0_SIZE];
    ASSERT_EQ_I32(paddle_session_header_v0_encode(enc, &hdr), 0, "encode from fields");
    ASSERT_TRUE(memcmp(enc, bin, PADDLE_SH_V0_SIZE) == 0);
}

static void test_crc_detects_corruption(const uint8_t *bin) {
    uint8_t corrupt[PADDLE_SH_V0_SIZE];
    memcpy(corrupt, bin, PADDLE_SH_V0_SIZE);
    corrupt[8] ^= 0x01; // flip firmware_version byte
    ASSERT_EQ_I32(paddle_session_header_v0_verify_crc_placeholder(corrupt), 0, "corrupt verify");
}

static void test_null_guards(void) {
    uint8_t buf[PADDLE_SH_V0_SIZE];
    paddle_session_header_v0_t hdr;
    memset(buf, 0, sizeof(buf));
    memset(&hdr, 0, sizeof(hdr));
    ASSERT_EQ_I32(paddle_session_header_v0_encode(NULL, &hdr), -1, "encode NULL out");
    ASSERT_EQ_I32(paddle_session_header_v0_encode(buf, NULL), -1, "encode NULL hdr");
    ASSERT_EQ_I32(paddle_session_header_v0_decode(NULL, buf), -1, "decode NULL out");
    ASSERT_EQ_I32(paddle_session_header_v0_decode(&hdr, NULL), -1, "decode NULL in");
    ASSERT_EQ_I32(paddle_session_header_v0_verify_crc_placeholder(NULL), -1, "verify NULL");
}

int main(int argc, char **argv) {
    const char *path = (argc > 1) ? argv[1] : GOLDEN_BIN_DEFAULT;
    uint8_t bin[PADDLE_SH_V0_SIZE];
    size_t n = 0;
    int rc = read_file(path, bin, sizeof(bin), &n);
    if (rc != 0) {
        fprintf(stderr, "FAIL: could not read golden bin '%s' (rc=%d)\n", path, rc);
        fprintf(stderr, "Hint: run from repo root, or pass golden .bin path as argv[1].\n");
        return 1;
    }
    test_golden_decode_verify(bin, n);
    test_roundtrip(bin);
    test_encode_from_fields_matches_golden(bin);
    test_crc_detects_corruption(bin);
    test_null_guards();

    if (g_failures != 0) {
        fprintf(stderr, "FAILED: %d assertion(s)\n", g_failures);
        return 1;
    }
    printf("PASS: firmware/protocol/session_header_v0.c matches golden session-header-v0-example.bin (CRC placeholder=CRC-16/CCITT-FALSE, NOT FINAL)\n");
    return 0;
}

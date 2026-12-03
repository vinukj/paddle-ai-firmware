/*
 * Native C test for firmware/protocol/session_trailer_v0.c
 * DRAFT / NOT FROZEN. CRC16 is placeholder (CCITT-FALSE over bytes 0-59).
 * session_crc32 is a DRAFT placeholder digest field (NOT protocol-final).
 *
 * Run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     test/native/test_session_trailer_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     -o /tmp/test_session_trailer_v0_native
 *   /tmp/test_session_trailer_v0_native
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_trailer_v0.h"

#define GOLDEN_BIN_DEFAULT "protocol/golden/session-trailer-v0-example.bin"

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

static void test_golden_decode_verify(const uint8_t *bin, size_t n) {
    ASSERT_EQ_U32((uint32_t)n, (uint32_t)PADDLE_ST_V0_SIZE, "trailer size");
    ASSERT_EQ_I32(paddle_session_trailer_v0_verify_crc16_placeholder(bin), 1, "trailer crc16 verify");

    paddle_session_trailer_v0_t tr;
    ASSERT_EQ_I32(paddle_session_trailer_v0_decode(&tr, bin), 0, "decode");
    ASSERT_TRUE(memcmp(tr.trailer_magic, "PDST", 4) == 0);
    ASSERT_EQ_U32(tr.trailer_version, 0, "trailer_version");
    ASSERT_EQ_U32(tr.schema_version, 0, "schema_version");
    ASSERT_EQ_U32(tr.session_status, 1, "session_status");
    const uint8_t expected_uuid[16] = {0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef};
    ASSERT_TRUE(memcmp(tr.device_session_uuid, expected_uuid, 16) == 0);
    ASSERT_EQ_U32(tr.final_event_count, 3, "final_event_count");
    ASSERT_EQ_U32(tr.first_event_seq, 1, "first_event_seq");
    ASSERT_EQ_U32(tr.last_event_seq, 3, "last_event_seq");
    ASSERT_EQ_U32(tr.session_bytes, 192, "session_bytes");
    ASSERT_EQ_U32(tr.session_crc32_placeholder, 2305076201u, "session_crc32_placeholder");
    ASSERT_EQ_U32(tr.checkpoint_index, 0, "checkpoint_index");
    ASSERT_EQ_U32(tr.checkpoint_offset, 0, "checkpoint_offset");
    ASSERT_EQ_U32(tr.flags, 0, "flags");
    for (int i = 0; i < 2; ++i) ASSERT_EQ_U32(tr.reserved0[i], 0, "reserved0[i]");
    for (int i = 0; i < 4; ++i) ASSERT_EQ_U32(tr.reserved1[i], 0, "reserved1[i]");
    ASSERT_EQ_U32(tr.trailer_crc16, 57963u, "trailer_crc16");
    for (int i = 0; i < 2; ++i) ASSERT_EQ_U32(tr.reserved2[i], 0, "reserved2[i]");

    uint16_t computed_crc16 = paddle_crc16_ccitt_false_placeholder(bin, PADDLE_ST_V0_CRC16_COVER_BYTES);
    ASSERT_EQ_U32(computed_crc16, 57963u, "computed crc16");
    uint32_t computed_digest = paddle_session_trailer_v0_compute_digest_placeholder(bin);
    ASSERT_EQ_U32(computed_digest, 2305076201u, "computed digest placeholder");
}

static void test_roundtrip(const uint8_t *bin) {
    paddle_session_trailer_v0_t tr;
    ASSERT_EQ_I32(paddle_session_trailer_v0_decode(&tr, bin), 0, "decode for roundtrip");
    uint8_t enc[PADDLE_ST_V0_SIZE];
    ASSERT_EQ_I32(paddle_session_trailer_v0_encode(enc, &tr), 0, "encode");
    ASSERT_TRUE(memcmp(enc, bin, PADDLE_ST_V0_SIZE) == 0);
}

static void test_encode_from_fields_matches_golden(const uint8_t *bin) {
    paddle_session_trailer_v0_t tr;
    memset(&tr, 0, sizeof(tr));
    memcpy(tr.trailer_magic, "PDST", 4);
    tr.trailer_version = 0;
    tr.schema_version = 0;
    tr.session_status = 1;
    const uint8_t uuid[16] = {0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef};
    memcpy(tr.device_session_uuid, uuid, 16);
    tr.final_event_count = 3;
    tr.first_event_seq = 1;
    tr.last_event_seq = 3;
    tr.session_bytes = 192;
    tr.session_crc32_placeholder = 2305076201u;
    tr.checkpoint_index = 0;
    tr.checkpoint_offset = 0;
    tr.flags = 0;

    uint8_t enc[PADDLE_ST_V0_SIZE];
    ASSERT_EQ_I32(paddle_session_trailer_v0_encode(enc, &tr), 0, "encode from fields");
    ASSERT_TRUE(memcmp(enc, bin, PADDLE_ST_V0_SIZE) == 0);
}

static void test_crc_detects_corruption(const uint8_t *bin) {
    uint8_t corrupt[PADDLE_ST_V0_SIZE];
    memcpy(corrupt, bin, PADDLE_ST_V0_SIZE);
    corrupt[24] ^= 0x01; // flip final_event_count
    ASSERT_EQ_I32(paddle_session_trailer_v0_verify_crc16_placeholder(corrupt), 0, "corrupt verify");
}

static void test_null_guards(void) {
    uint8_t buf[PADDLE_ST_V0_SIZE];
    paddle_session_trailer_v0_t tr;
    memset(buf, 0, sizeof(buf));
    memset(&tr, 0, sizeof(tr));
    ASSERT_EQ_I32(paddle_session_trailer_v0_encode(NULL, &tr), -1, "encode NULL out");
    ASSERT_EQ_I32(paddle_session_trailer_v0_encode(buf, NULL), -1, "encode NULL tr");
    ASSERT_EQ_I32(paddle_session_trailer_v0_decode(NULL, buf), -1, "decode NULL out");
    ASSERT_EQ_I32(paddle_session_trailer_v0_decode(&tr, NULL), -1, "decode NULL in");
    ASSERT_EQ_I32(paddle_session_trailer_v0_verify_crc16_placeholder(NULL), -1, "verify NULL");
}

int main(int argc, char **argv) {
    const char *path = (argc > 1) ? argv[1] : GOLDEN_BIN_DEFAULT;
    uint8_t bin[PADDLE_ST_V0_SIZE];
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
    printf("PASS: firmware/protocol/session_trailer_v0.c matches golden session-trailer-v0-example.bin (CRC16/digest placeholders, NOT FINAL)\n");
    return 0;
}

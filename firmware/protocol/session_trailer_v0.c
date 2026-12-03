#include "session_trailer_v0.h"

#include <string.h>

#include "candidate_event_v0.h" // DRAFT: reuse placeholder CRC16 (CCITT-FALSE, NOT FINAL)

static void put_u16_le(uint8_t *b, uint16_t v) { b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)(v >> 8); }
static void put_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF);
    b[3] = (uint8_t)((v >> 24) & 0xFF);
}
static uint16_t get_u16_le(const uint8_t *b) { return (uint16_t)b[0] | ((uint16_t)b[1] << 8); }
static uint32_t get_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

uint32_t paddle_crc32_iso_hdlc_placeholder(const uint8_t *data, size_t len) {
    // PLACEHOLDER: CRC-32/ISO-HDLC. NOT protocol-final.
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int j = 0; j < 8; ++j) {
            if (crc & 1u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

uint32_t paddle_session_trailer_v0_compute_digest_placeholder(const uint8_t in[PADDLE_ST_V0_SIZE]) {
    // DRAFT example coverage only: bytes 0-39 with digest+CRC16 zeroed.
    // NOT protocol-final - coverage and algorithm must be frozen before Phase 1.
    if (!in) return 0;
    uint8_t tmp[PADDLE_ST_V0_SIZE];
    memcpy(tmp, in, PADDLE_ST_V0_SIZE);
    put_u32_le(tmp + PADDLE_ST_V0_DIGEST_OFFSET, 0);
    put_u16_le(tmp + PADDLE_ST_V0_CRC16_OFFSET, 0);
    return paddle_crc32_iso_hdlc_placeholder(tmp, PADDLE_ST_V0_DIGEST_COVER_BYTES);
}

int paddle_session_trailer_v0_encode(uint8_t out[PADDLE_ST_V0_SIZE], const paddle_session_trailer_v0_t *tr) {
    if (!out || !tr) return -1;
    memset(out, 0, PADDLE_ST_V0_SIZE);

    memcpy(out + 0, tr->trailer_magic, 4);
    put_u16_le(out + 4, tr->trailer_version);
    out[6] = tr->schema_version;
    out[7] = tr->session_status;
    memcpy(out + 8, tr->device_session_uuid, 16);
    put_u32_le(out + 24, tr->final_event_count);
    put_u32_le(out + 28, tr->first_event_seq);
    put_u32_le(out + 32, tr->last_event_seq);
    put_u32_le(out + 36, tr->session_bytes);
    put_u32_le(out + 40, tr->session_crc32_placeholder);
    put_u32_le(out + 44, tr->checkpoint_index);
    put_u32_le(out + 48, tr->checkpoint_offset);
    put_u16_le(out + 52, tr->flags);
    memcpy(out + 54, tr->reserved0, 2);
    memcpy(out + 56, tr->reserved1, 4);

    uint16_t crc = paddle_crc16_ccitt_false_placeholder(out, PADDLE_ST_V0_CRC16_COVER_BYTES);
    put_u16_le(out + PADDLE_ST_V0_CRC16_OFFSET, crc);
    memcpy(out + 62, tr->reserved2, 2);
    return 0;
}

int paddle_session_trailer_v0_decode(paddle_session_trailer_v0_t *out, const uint8_t in[PADDLE_ST_V0_SIZE]) {
    if (!out || !in) return -1;
    memset(out, 0, sizeof(*out));

    memcpy(out->trailer_magic, in + 0, 4);
    out->trailer_version = get_u16_le(in + 4);
    out->schema_version = in[6];
    out->session_status = in[7];
    memcpy(out->device_session_uuid, in + 8, 16);
    out->final_event_count = get_u32_le(in + 24);
    out->first_event_seq = get_u32_le(in + 28);
    out->last_event_seq = get_u32_le(in + 32);
    out->session_bytes = get_u32_le(in + 36);
    out->session_crc32_placeholder = get_u32_le(in + 40);
    out->checkpoint_index = get_u32_le(in + 44);
    out->checkpoint_offset = get_u32_le(in + 48);
    out->flags = get_u16_le(in + 52);
    memcpy(out->reserved0, in + 54, 2);
    memcpy(out->reserved1, in + 56, 4);
    out->trailer_crc16 = get_u16_le(in + PADDLE_ST_V0_CRC16_OFFSET);
    memcpy(out->reserved2, in + 62, 2);
    return 0;
}

int paddle_session_trailer_v0_verify_crc16_placeholder(const uint8_t in[PADDLE_ST_V0_SIZE]) {
    if (!in) return -1;
    uint16_t expected = paddle_crc16_ccitt_false_placeholder(in, PADDLE_ST_V0_CRC16_COVER_BYTES);
    uint16_t got = get_u16_le(in + PADDLE_ST_V0_CRC16_OFFSET);
    return expected == got ? 1 : 0;
}

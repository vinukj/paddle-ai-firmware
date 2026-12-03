#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// DRAFT v0 session trailer/checkpoint (64 bytes). NOT protocol-final.
// Field offsets/CRC/digest params/coverage must match protocol/schema/v0.md.
// CRC-16 is a placeholder (CCITT-FALSE) over bytes 0-59, stored at 60-61.
// session_crc32 is a DRAFT placeholder digest field (NOT protocol-final).

#define PADDLE_ST_V0_SIZE 64
#define PADDLE_ST_V0_CRC16_COVER_BYTES 60
#define PADDLE_ST_V0_CRC16_OFFSET 60
#define PADDLE_ST_V0_DIGEST_OFFSET 40
#define PADDLE_ST_V0_DIGEST_COVER_BYTES 40 /* DRAFT example coverage: bytes 0-39 with digest+CRC16 zeroed */

typedef struct {
    char trailer_magic[4];                 // "PDST"
    uint16_t trailer_version;
    uint8_t schema_version;
    uint8_t session_status;
    uint8_t device_session_uuid[16];
    uint32_t final_event_count;
    uint32_t first_event_seq;
    uint32_t last_event_seq;
    uint32_t session_bytes;
    uint32_t session_crc32_placeholder;    // DRAFT/NOT FINAL
    uint32_t checkpoint_index;
    uint32_t checkpoint_offset;
    uint16_t flags;
    uint8_t reserved0[2];
    uint8_t reserved1[4];
    uint16_t trailer_crc16;
    uint8_t reserved2[2];
} paddle_session_trailer_v0_t;

uint32_t paddle_crc32_iso_hdlc_placeholder(const uint8_t *data, size_t len);
uint32_t paddle_session_trailer_v0_compute_digest_placeholder(const uint8_t in[PADDLE_ST_V0_SIZE]);
int paddle_session_trailer_v0_encode(uint8_t out[PADDLE_ST_V0_SIZE], const paddle_session_trailer_v0_t *tr);
int paddle_session_trailer_v0_decode(paddle_session_trailer_v0_t *out, const uint8_t in[PADDLE_ST_V0_SIZE]);
int paddle_session_trailer_v0_verify_crc16_placeholder(const uint8_t in[PADDLE_ST_V0_SIZE]);

#ifdef __cplusplus
}
#endif

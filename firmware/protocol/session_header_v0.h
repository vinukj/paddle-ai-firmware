#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// DRAFT v0 session header (128 bytes). NOT protocol-final.
// Field offsets/scales/CRC params must match protocol/schema/v0.md.
// CRC-16 is a placeholder (CCITT-FALSE) over bytes 0-123, stored at 124-125.
// All scale/unit values are DRAFT/TBD placeholders.

#define PADDLE_SH_V0_SIZE 128
#define PADDLE_SH_V0_CRC_COVER_BYTES 124
#define PADDLE_SH_V0_CRC_OFFSET 124

typedef struct {
    char header_magic[4];                  // "PDSH"
    uint16_t header_version;
    uint8_t schema_version;
    uint8_t protocol_version;
    char firmware_version[16];             // fixed UTF-8, null-padded
    uint16_t feature_algo_version;
    uint16_t sensor_profile_id;
    uint16_t imu_accel_range_g;
    uint16_t imu_gyro_range_dps;
    uint16_t imu_odr_hz;
    uint32_t accel_scale_q16;
    uint32_t gyro_scale_q16;
    uint32_t accel_rms_scale_q16;
    uint32_t gyro_rms_scale_q16;
    uint32_t jerk_scale_q16;
    uint32_t attitude_delta_scale_q16;
    uint16_t audio_env_scale_q8;
    uint16_t audio_transient_scale_q8;
    uint16_t audio_ringdown_scale_q8;
    uint16_t audio_noise_scale_q8;
    uint16_t axis_map_id;
    char calibration_id[16];               // fixed UTF-8, null-padded
    uint8_t sport_selected;
    uint8_t reserved0[3];
    uint64_t session_start_unix_ms;
    uint8_t device_session_uuid[16];
    uint32_t event_count;
    uint16_t record_size_bytes;
    uint16_t supported_flags_mask;
    uint8_t session_status;
    uint8_t reserved1[3];
    uint16_t header_crc16;
    uint8_t reserved2[2];
} paddle_session_header_v0_t;

int paddle_session_header_v0_encode(uint8_t out[PADDLE_SH_V0_SIZE], const paddle_session_header_v0_t *hdr);
int paddle_session_header_v0_decode(paddle_session_header_v0_t *out, const uint8_t in[PADDLE_SH_V0_SIZE]);
int paddle_session_header_v0_verify_crc_placeholder(const uint8_t in[PADDLE_SH_V0_SIZE]);

#ifdef __cplusplus
}
#endif

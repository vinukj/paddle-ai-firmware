#include "session_header_v0.h"

#include <string.h>

#include "candidate_event_v0.h" // DRAFT: reuse placeholder CRC16 (CCITT-FALSE, NOT FINAL)

static void put_u16_le(uint8_t *b, uint16_t v) { b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)(v >> 8); }
static void put_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF);
    b[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void put_u64_le(uint8_t *b, uint64_t v) {
    for (int i = 0; i < 8; ++i) b[i] = (uint8_t)((v >> (8 * i)) & 0xFF);
}
static uint16_t get_u16_le(const uint8_t *b) { return (uint16_t)b[0] | ((uint16_t)b[1] << 8); }
static uint32_t get_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}
static uint64_t get_u64_le(const uint8_t *b) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= ((uint64_t)b[i]) << (8 * i);
    return v;
}

int paddle_session_header_v0_encode(uint8_t out[PADDLE_SH_V0_SIZE], const paddle_session_header_v0_t *hdr) {
    if (!out || !hdr) return -1;
    memset(out, 0, PADDLE_SH_V0_SIZE);

    memcpy(out + 0, hdr->header_magic, 4);
    put_u16_le(out + 4, hdr->header_version);
    out[6] = hdr->schema_version;
    out[7] = hdr->protocol_version;
    memcpy(out + 8, hdr->firmware_version, 16);
    put_u16_le(out + 24, hdr->feature_algo_version);
    put_u16_le(out + 26, hdr->sensor_profile_id);
    put_u16_le(out + 28, hdr->imu_accel_range_g);
    put_u16_le(out + 30, hdr->imu_gyro_range_dps);
    put_u16_le(out + 32, hdr->imu_odr_hz);
    put_u32_le(out + 34, hdr->accel_scale_q16);
    put_u32_le(out + 38, hdr->gyro_scale_q16);
    put_u32_le(out + 42, hdr->accel_rms_scale_q16);
    put_u32_le(out + 46, hdr->gyro_rms_scale_q16);
    put_u32_le(out + 50, hdr->jerk_scale_q16);
    put_u32_le(out + 54, hdr->attitude_delta_scale_q16);
    put_u16_le(out + 58, hdr->audio_env_scale_q8);
    put_u16_le(out + 60, hdr->audio_transient_scale_q8);
    put_u16_le(out + 62, hdr->audio_ringdown_scale_q8);
    put_u16_le(out + 64, hdr->audio_noise_scale_q8);
    put_u16_le(out + 66, hdr->axis_map_id);
    memcpy(out + 68, hdr->calibration_id, 16);
    out[84] = hdr->sport_selected;
    memcpy(out + 85, hdr->reserved0, 3);
    put_u64_le(out + 88, hdr->session_start_unix_ms);
    memcpy(out + 96, hdr->device_session_uuid, 16);
    put_u32_le(out + 112, hdr->event_count);
    put_u16_le(out + 116, hdr->record_size_bytes);
    put_u16_le(out + 118, hdr->supported_flags_mask);
    out[120] = hdr->session_status;
    memcpy(out + 121, hdr->reserved1, 3);

    uint16_t crc = paddle_crc16_ccitt_false_placeholder(out, PADDLE_SH_V0_CRC_COVER_BYTES);
    put_u16_le(out + PADDLE_SH_V0_CRC_OFFSET, crc);
    memcpy(out + 126, hdr->reserved2, 2);
    return 0;
}

int paddle_session_header_v0_decode(paddle_session_header_v0_t *out, const uint8_t in[PADDLE_SH_V0_SIZE]) {
    if (!out || !in) return -1;
    memset(out, 0, sizeof(*out));

    memcpy(out->header_magic, in + 0, 4);
    out->header_version = get_u16_le(in + 4);
    out->schema_version = in[6];
    out->protocol_version = in[7];
    memcpy(out->firmware_version, in + 8, 16);
    out->feature_algo_version = get_u16_le(in + 24);
    out->sensor_profile_id = get_u16_le(in + 26);
    out->imu_accel_range_g = get_u16_le(in + 28);
    out->imu_gyro_range_dps = get_u16_le(in + 30);
    out->imu_odr_hz = get_u16_le(in + 32);
    out->accel_scale_q16 = get_u32_le(in + 34);
    out->gyro_scale_q16 = get_u32_le(in + 38);
    out->accel_rms_scale_q16 = get_u32_le(in + 42);
    out->gyro_rms_scale_q16 = get_u32_le(in + 46);
    out->jerk_scale_q16 = get_u32_le(in + 50);
    out->attitude_delta_scale_q16 = get_u32_le(in + 54);
    out->audio_env_scale_q8 = get_u16_le(in + 58);
    out->audio_transient_scale_q8 = get_u16_le(in + 60);
    out->audio_ringdown_scale_q8 = get_u16_le(in + 62);
    out->audio_noise_scale_q8 = get_u16_le(in + 64);
    out->axis_map_id = get_u16_le(in + 66);
    memcpy(out->calibration_id, in + 68, 16);
    out->sport_selected = in[84];
    memcpy(out->reserved0, in + 85, 3);
    out->session_start_unix_ms = get_u64_le(in + 88);
    memcpy(out->device_session_uuid, in + 96, 16);
    out->event_count = get_u32_le(in + 112);
    out->record_size_bytes = get_u16_le(in + 116);
    out->supported_flags_mask = get_u16_le(in + 118);
    out->session_status = in[120];
    memcpy(out->reserved1, in + 121, 3);
    out->header_crc16 = get_u16_le(in + PADDLE_SH_V0_CRC_OFFSET);
    memcpy(out->reserved2, in + 126, 2);
    return 0;
}

int paddle_session_header_v0_verify_crc_placeholder(const uint8_t in[PADDLE_SH_V0_SIZE]) {
    if (!in) return -1;
    uint16_t expected = paddle_crc16_ccitt_false_placeholder(in, PADDLE_SH_V0_CRC_COVER_BYTES);
    uint16_t got = get_u16_le(in + PADDLE_SH_V0_CRC_OFFSET);
    return expected == got ? 1 : 0;
}

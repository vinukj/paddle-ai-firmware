#include "candidate_event_v0.h"

#include <string.h>

static void put_u16_le(uint8_t *b, uint16_t v) { b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)(v >> 8); }
static void put_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF); b[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void put_i16_le(uint8_t *b, int16_t v) { put_u16_le(b, (uint16_t)v); }
static uint16_t get_u16_le(const uint8_t *b) { return (uint16_t)b[0] | ((uint16_t)b[1] << 8); }
static uint32_t get_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}
static int16_t get_i16_le(const uint8_t *b) { return (int16_t)get_u16_le(b); }

uint16_t paddle_crc16_ccitt_false_placeholder(const uint8_t *data, size_t len) {
    // PLACEHOLDER: CRC-16/CCITT-FALSE. NOT protocol-final.
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; ++j) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

int paddle_candidate_event_v0_encode(uint8_t out[PADDLE_CE_V0_SIZE], const paddle_candidate_event_v0_t *ev) {
    if (!out || !ev) return -1;
    memset(out, 0, PADDLE_CE_V0_SIZE);
    out[0] = ev->schema_version;
    out[1] = ev->event_flags;
    put_u32_le(out + 2, ev->event_sequence);
    put_u32_le(out + 6, ev->event_start_ms);
    put_u16_le(out + 10, ev->total_event_duration_ms);
    put_u16_le(out + 12, ev->preparation_duration_ms);
    put_u16_le(out + 14, ev->forward_phase_duration_ms);
    put_u16_le(out + 16, ev->follow_through_duration_ms);
    for (int i = 0; i < 3; ++i) put_i16_le(out + 18 + i * 2, ev->peak_gyro_xyz[i]);
    for (int i = 0; i < 3; ++i) put_i16_le(out + 24 + i * 2, ev->peak_accel_xyz[i]);
    for (int i = 0; i < 3; ++i) put_u16_le(out + 30 + i * 2, ev->gyro_rms_xyz[i]);
    for (int i = 0; i < 3; ++i) put_u16_le(out + 36 + i * 2, ev->accel_rms_xyz[i]);
    put_u16_le(out + 42, ev->peak_jerk_proxy_raw);
    for (int i = 0; i < 3; ++i) put_i16_le(out + 44 + i * 2, ev->attitude_delta_xyz[i]);
    put_u16_le(out + 50, ev->audio_envelope_peak_raw);
    put_u16_le(out + 52, ev->audio_transient_band_energy_raw);
    put_i16_le(out + 54, ev->audio_imu_transient_offset_ms);
    put_u16_le(out + 56, ev->post_transient_ringdown_raw);
    put_u16_le(out + 58, ev->pre_event_noise_energy_raw);
    put_u16_le(out + 60, ev->quality_flags);
    uint16_t crc = paddle_crc16_ccitt_false_placeholder(out, 62);
    put_u16_le(out + 62, crc);
    return 0;
}

int paddle_candidate_event_v0_decode(paddle_candidate_event_v0_t *out, const uint8_t in[PADDLE_CE_V0_SIZE]) {
    if (!out || !in) return -1;
    memset(out, 0, sizeof(*out));
    out->schema_version = in[0];
    out->event_flags = in[1];
    out->event_sequence = get_u32_le(in + 2);
    out->event_start_ms = get_u32_le(in + 6);
    out->total_event_duration_ms = get_u16_le(in + 10);
    out->preparation_duration_ms = get_u16_le(in + 12);
    out->forward_phase_duration_ms = get_u16_le(in + 14);
    out->follow_through_duration_ms = get_u16_le(in + 16);
    for (int i = 0; i < 3; ++i) out->peak_gyro_xyz[i] = get_i16_le(in + 18 + i * 2);
    for (int i = 0; i < 3; ++i) out->peak_accel_xyz[i] = get_i16_le(in + 24 + i * 2);
    for (int i = 0; i < 3; ++i) out->gyro_rms_xyz[i] = get_u16_le(in + 30 + i * 2);
    for (int i = 0; i < 3; ++i) out->accel_rms_xyz[i] = get_u16_le(in + 36 + i * 2);
    out->peak_jerk_proxy_raw = get_u16_le(in + 42);
    for (int i = 0; i < 3; ++i) out->attitude_delta_xyz[i] = get_i16_le(in + 44 + i * 2);
    out->audio_envelope_peak_raw = get_u16_le(in + 50);
    out->audio_transient_band_energy_raw = get_u16_le(in + 52);
    out->audio_imu_transient_offset_ms = get_i16_le(in + 54);
    out->post_transient_ringdown_raw = get_u16_le(in + 56);
    out->pre_event_noise_energy_raw = get_u16_le(in + 58);
    out->quality_flags = get_u16_le(in + 60);
    out->crc16 = get_u16_le(in + 62);
    return 0;
}

int paddle_candidate_event_v0_verify_crc_placeholder(const uint8_t in[PADDLE_CE_V0_SIZE]) {
    if (!in) return -1;
    uint16_t expected = paddle_crc16_ccitt_false_placeholder(in, 62);
    uint16_t got = get_u16_le(in + 62);
    return expected == got ? 1 : 0;
}

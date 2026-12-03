#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// DRAFT v0 candidate event record (64 bytes). NOT protocol-final.
// Field offsets/scales/CRC params must match protocol/schema/v0.md.
// CRC-16 is a placeholder (CCITT-FALSE) until frozen.

#define PADDLE_CE_V0_SIZE 64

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
} paddle_candidate_event_v0_t;

uint16_t paddle_crc16_ccitt_false_placeholder(const uint8_t *data, size_t len);
int paddle_candidate_event_v0_encode(uint8_t out[PADDLE_CE_V0_SIZE], const paddle_candidate_event_v0_t *ev);
int paddle_candidate_event_v0_decode(paddle_candidate_event_v0_t *out, const uint8_t in[PADDLE_CE_V0_SIZE]);
int paddle_candidate_event_v0_verify_crc_placeholder(const uint8_t in[PADDLE_CE_V0_SIZE]);

#ifdef __cplusplus
}
#endif

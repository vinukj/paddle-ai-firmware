#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * DRAFT Phase 1 detector skeleton: fixed-capacity IMU ring buffer.
 *
 * Purpose: hold a short pre-trigger/post-trigger window in RAM so candidate
 * segmentation can look back before a threshold crossing. Normal mode does not
 * flush continuous raw streams to flash (docs/paddle.md §5, plan Phase 1).
 *
 * NOT FROZEN / TBD:
 * - Sample field set/units/ranges depend on Phase 0 IMU selection and sensor
 *   profile; current fields are placeholders for the detector skeleton.
 * - Timestamp source/resolution (micros vs ticks) TBD.
 * - Capacity must be derived from selected ODR and required pre/post windows;
 *   no verified default is provided here.
 */

typedef struct {
    uint32_t timestamp_us; /* TBD: monotonic timebase/resolution */
    int16_t accel_mg[3];   /* TBD: raw or scaled units; axis map TBD */
    int32_t gyro_mdps[3];  /* mdps; int32 range needed for real swings (up to +-2000 dps) */
    uint32_t seq;          /* Monotonic sample sequence for gap detection */
    uint16_t flags;        /* TBD: saturation/gap/validity bits */
} paddle_imu_sample_t;

typedef struct {
    paddle_imu_sample_t *storage; /* caller-owned backing array */
    size_t capacity;              /* number of samples storage can hold, > 0 */
    size_t head;                  /* next write index */
    size_t count;                 /* number of valid samples, <= capacity */
    uint32_t total_pushed;        /* monotonic push count, wraps naturally */
} paddle_ring_buffer_t;

/* Initialize buffer over caller-owned storage. Returns false on invalid args. */
bool paddle_ring_buffer_init(paddle_ring_buffer_t *rb,
                             paddle_imu_sample_t *storage,
                             size_t capacity);

/* Reset to empty state; retains storage/capacity. */
void paddle_ring_buffer_reset(paddle_ring_buffer_t *rb);

/* Push sample; overwrites oldest when full. Returns false on invalid args. */
bool paddle_ring_buffer_push(paddle_ring_buffer_t *rb,
                             const paddle_imu_sample_t *sample);

/* Number of valid samples currently stored. */
size_t paddle_ring_buffer_count(const paddle_ring_buffer_t *rb);

/* True when count == capacity. */
bool paddle_ring_buffer_is_full(const paddle_ring_buffer_t *rb);

/*
 * Copy sample at logical index from oldest (0) to newest (count-1).
 * Returns false if rb/sample invalid or index out of range.
 */
bool paddle_ring_buffer_peek(const paddle_ring_buffer_t *rb, size_t index,
                             paddle_imu_sample_t *out);

/*
 * Copy newest sample. Returns false if empty or invalid args.
 */
bool paddle_ring_buffer_peek_newest(const paddle_ring_buffer_t *rb,
                                    paddle_imu_sample_t *out);

#ifdef __cplusplus
}
#endif

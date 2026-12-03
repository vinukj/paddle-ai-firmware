#include "firmware/detector/ring_buffer.h"

#include <string.h>

bool paddle_ring_buffer_init(paddle_ring_buffer_t *rb,
                             paddle_imu_sample_t *storage,
                             size_t capacity) {
    if (rb == NULL || storage == NULL || capacity == 0) return false;
    rb->storage = storage;
    rb->capacity = capacity;
    rb->head = 0;
    rb->count = 0;
    rb->total_pushed = 0;
    return true;
}

void paddle_ring_buffer_reset(paddle_ring_buffer_t *rb) {
    if (rb == NULL) return;
    rb->head = 0;
    rb->count = 0;
    rb->total_pushed = 0;
}

bool paddle_ring_buffer_push(paddle_ring_buffer_t *rb,
                             const paddle_imu_sample_t *sample) {
    if (rb == NULL || rb->storage == NULL || rb->capacity == 0 || sample == NULL) {
        return false;
    }
    rb->storage[rb->head] = *sample;
    rb->head = (rb->head + 1u) % rb->capacity;
    if (rb->count < rb->capacity) rb->count++;
    rb->total_pushed++;
    return true;
}

size_t paddle_ring_buffer_count(const paddle_ring_buffer_t *rb) {
    if (rb == NULL) return 0;
    return rb->count;
}

bool paddle_ring_buffer_is_full(const paddle_ring_buffer_t *rb) {
    if (rb == NULL || rb->capacity == 0) return false;
    return rb->count == rb->capacity;
}

bool paddle_ring_buffer_peek(const paddle_ring_buffer_t *rb, size_t index,
                             paddle_imu_sample_t *out) {
    if (rb == NULL || rb->storage == NULL || rb->capacity == 0 || out == NULL) {
        return false;
    }
    if (index >= rb->count) return false;
    /* Oldest sample is at (head - count) mod capacity. */
    size_t oldest = (rb->head + rb->capacity - rb->count) % rb->capacity;
    size_t pos = (oldest + index) % rb->capacity;
    *out = rb->storage[pos];
    return true;
}

bool paddle_ring_buffer_peek_newest(const paddle_ring_buffer_t *rb,
                                    paddle_imu_sample_t *out) {
    if (rb == NULL || rb->count == 0) return false;
    return paddle_ring_buffer_peek(rb, rb->count - 1u, out);
}

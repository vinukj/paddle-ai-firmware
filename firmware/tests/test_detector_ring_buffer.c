/*
 * Draft host tests for firmware/detector/ring_buffer.c (Phase 1 skeleton).
 *
 * DRAFT / NOT HARDWARE-VERIFIED.
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Werror -I. \
 *     firmware/detector/ring_buffer.c \
 *     firmware/tests/test_detector_ring_buffer.c \
 *     -o /tmp/test_detector_ring_buffer && /tmp/test_detector_ring_buffer
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/detector/ring_buffer.h"

static int g_failures = 0;

#define ASSERT_TRUE(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_U32(got, want, msg) do { \
    uint32_t _g = (uint32_t)(got); uint32_t _w = (uint32_t)(want); \
    if (_g != _w) { \
        fprintf(stderr, "FAIL: %s got=%u want=%u (%s:%d)\n", msg, _g, _w, __FILE__, __LINE__); \
        g_failures++; \
        return; \
    } \
} while (0)

static paddle_imu_sample_t make_sample(uint32_t seq) {
    paddle_imu_sample_t s;
    memset(&s, 0, sizeof(s));
    s.timestamp_us = seq * 1000u;
    s.accel_mg[0] = (int16_t)(seq & 0x7FFFu);
    s.gyro_mdps[1] = (int16_t)(seq % 1000u);
    s.seq = seq;
    return s;
}

static void test_init_invalid_args(void) {
    paddle_ring_buffer_t rb;
    paddle_imu_sample_t storage[4];
    ASSERT_TRUE(!paddle_ring_buffer_init(NULL, storage, 4), "NULL rb rejected");
    ASSERT_TRUE(!paddle_ring_buffer_init(&rb, NULL, 4), "NULL storage rejected");
    ASSERT_TRUE(!paddle_ring_buffer_init(&rb, storage, 0), "zero capacity rejected");
    ASSERT_TRUE(paddle_ring_buffer_init(&rb, storage, 4), "valid init");
    ASSERT_EQ_U32((uint32_t)paddle_ring_buffer_count(&rb), 0, "empty after init");
}

static void test_push_peek_and_overwrite(void) {
    paddle_ring_buffer_t rb;
    paddle_imu_sample_t storage[3];
    ASSERT_TRUE(paddle_ring_buffer_init(&rb, storage, 3), "init");

    for (uint32_t i = 1; i <= 3; ++i) {
        paddle_imu_sample_t s = make_sample(i);
        ASSERT_TRUE(paddle_ring_buffer_push(&rb, &s), "push within capacity");
    }
    ASSERT_TRUE(paddle_ring_buffer_is_full(&rb), "full after 3 pushes");
    ASSERT_EQ_U32((uint32_t)paddle_ring_buffer_count(&rb), 3, "count 3");

    paddle_imu_sample_t out;
    ASSERT_TRUE(paddle_ring_buffer_peek(&rb, 0, &out), "peek oldest");
    ASSERT_EQ_U32(out.seq, 1, "oldest is seq 1");
    ASSERT_TRUE(paddle_ring_buffer_peek(&rb, 2, &out), "peek newest index");
    ASSERT_EQ_U32(out.seq, 3, "newest is seq 3");

    /* Overwrite oldest. */
    paddle_imu_sample_t s4 = make_sample(4);
    ASSERT_TRUE(paddle_ring_buffer_push(&rb, &s4), "push overwrite");
    ASSERT_EQ_U32((uint32_t)paddle_ring_buffer_count(&rb), 3, "count stays at capacity");
    ASSERT_TRUE(paddle_ring_buffer_peek(&rb, 0, &out), "peek oldest after overwrite");
    ASSERT_EQ_U32(out.seq, 2, "oldest became seq 2");
    ASSERT_TRUE(paddle_ring_buffer_peek_newest(&rb, &out), "peek newest");
    ASSERT_EQ_U32(out.seq, 4, "newest is seq 4");
}

static void test_peek_bounds_and_reset(void) {
    paddle_ring_buffer_t rb;
    paddle_imu_sample_t storage[2];
    paddle_imu_sample_t out;
    ASSERT_TRUE(paddle_ring_buffer_init(&rb, storage, 2), "init");
    ASSERT_TRUE(!paddle_ring_buffer_peek(&rb, 0, &out), "peek empty fails");
    ASSERT_TRUE(!paddle_ring_buffer_peek_newest(&rb, &out), "peek newest empty fails");

    paddle_imu_sample_t s = make_sample(7);
    ASSERT_TRUE(paddle_ring_buffer_push(&rb, &s), "push");
    ASSERT_TRUE(!paddle_ring_buffer_peek(&rb, 1, &out), "out of range fails");
    ASSERT_TRUE(paddle_ring_buffer_peek(&rb, 0, &out), "in range ok");
    ASSERT_EQ_U32(out.seq, 7, "seq matches");

    paddle_ring_buffer_reset(&rb);
    ASSERT_EQ_U32((uint32_t)paddle_ring_buffer_count(&rb), 0, "count 0 after reset");
    ASSERT_TRUE(!paddle_ring_buffer_peek(&rb, 0, &out), "peek after reset fails");
}

int main(void) {
    test_init_invalid_args();
    test_push_peek_and_overwrite();
    test_peek_bounds_and_reset();

    if (g_failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: detector ring buffer draft tests\n");
    return 0;
}

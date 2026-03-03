/**
 * @file test_http2_flow_window_pbt.c
 * @brief Property-based tests for HTTP/2 flow control window invariants
 * 
 * Feature: http2-support
 * Property 7: 流量控制窗口不变量
 * 
 * For any connection and stream, after sending DATA frames the connection-level
 * and stream-level send windows should decrease by the corresponding byte count;
 * after receiving WINDOW_UPDATE frames the corresponding window should increase
 * by the specified increment. Window size should never exceed 2^31-1.
 * 
 * **Validates: Requirements 6.1, 6.2, 6.3, 6.5**
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "http2_flow.h"
#include "http2_stream.h"
#include "http2_types.h"

/*============================================================================
 * Minimal Property-Based Testing Framework
 *============================================================================*/

#define PBT_TRIALS 100

typedef enum {
    PBT_PASS,
    PBT_FAIL,
    PBT_SKIP,
    PBT_ERROR
} pbt_result_t;

typedef struct {
    const char *name;
    int trials;
    int passed;
    int failed;
    int skipped;
} pbt_config_t;

static uint64_t pbt_rng_state;

static void pbt_seed(uint64_t seed) {
    pbt_rng_state = seed;
}

static uint64_t pbt_rand64(void) {
    uint64_t x = pbt_rng_state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    pbt_rng_state = x;
    return x;
}

static uint32_t pbt_rand32(void) {
    return (uint32_t)(pbt_rand64() & 0xFFFFFFFF);
}

static uint32_t pbt_rand_range(uint32_t lo, uint32_t hi) {
    if (lo >= hi) return lo;
    return lo + (pbt_rand32() % (hi - lo + 1));
}

/* Helper: create a simple stream for testing */
static http2_stream_t *create_test_stream(uint32_t id, int32_t window) {
    http2_stream_t *s = calloc(1, sizeof(http2_stream_t));
    if (s == NULL) return NULL;
    s->id = id;
    s->state = STREAM_STATE_OPEN;
    s->send_window = window;
    s->recv_window = window;
    return s;
}

/*============================================================================
 * Property 7: Flow Control Window Invariants
 *============================================================================*/

/**
 * 7a. consume_send decreases both connection and stream windows by exact amount.
 */
static pbt_result_t prop_consume_send_decreases_windows(int trial) {
    int32_t init_window = (int32_t)pbt_rand_range(1000, 65535);
    flow_control_t *fc = flow_control_create(init_window);
    if (fc == NULL) return PBT_ERROR;

    http2_stream_t *stream = create_test_stream(1, init_window);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    size_t consume = pbt_rand_range(1, (uint32_t)init_window);
    int ret = flow_control_consume_send(fc, stream, consume);
    if (ret != 0) {
        printf("  Trial %d: consume_send failed for size=%zu, window=%d\n",
               trial, consume, init_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    int32_t expected = init_window - (int32_t)consume;
    if (fc->connection_send_window != expected) {
        printf("  Trial %d: conn window expected %d, got %d\n",
               trial, expected, fc->connection_send_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }
    if (stream->send_window != expected) {
        printf("  Trial %d: stream window expected %d, got %d\n",
               trial, expected, stream->send_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 7b. consume_send fails when window is insufficient (no state change).
 */
static pbt_result_t prop_consume_send_fails_insufficient_window(int trial) {
    int32_t init_window = (int32_t)pbt_rand_range(1, 1000);
    flow_control_t *fc = flow_control_create(init_window);
    if (fc == NULL) return PBT_ERROR;

    http2_stream_t *stream = create_test_stream(1, init_window);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    size_t too_large = (size_t)init_window + pbt_rand_range(1, 1000);
    int ret = flow_control_consume_send(fc, stream, too_large);
    if (ret == 0) {
        printf("  Trial %d: consume_send should have failed for size=%zu, window=%d\n",
               trial, too_large, init_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    /* Windows should be unchanged */
    if (fc->connection_send_window != init_window) {
        printf("  Trial %d: conn window changed on failure: %d != %d\n",
               trial, fc->connection_send_window, init_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }
    if (stream->send_window != init_window) {
        printf("  Trial %d: stream window changed on failure: %d != %d\n",
               trial, stream->send_window, init_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 7c. update_window increases the send window by the increment.
 */
static pbt_result_t prop_update_window_increases(int trial) {
    int32_t init_window = (int32_t)pbt_rand_range(0, 30000);
    flow_control_t *fc = flow_control_create(init_window);
    if (fc == NULL) return PBT_ERROR;

    /* Test connection-level update */
    int32_t increment = (int32_t)pbt_rand_range(1, 30000);
    int ret = flow_control_update_window(fc, NULL, increment);
    if (ret != 0) {
        printf("  Trial %d: update_window failed\n", trial);
        flow_control_destroy(fc);
        return PBT_FAIL;
    }

    int32_t expected = init_window + increment;
    if (fc->connection_send_window != expected) {
        printf("  Trial %d: conn window expected %d, got %d\n",
               trial, expected, fc->connection_send_window);
        flow_control_destroy(fc);
        return PBT_FAIL;
    }

    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 7d. update_window on stream increases stream send window.
 */
static pbt_result_t prop_update_window_stream(int trial) {
    int32_t init_window = (int32_t)pbt_rand_range(0, 30000);
    flow_control_t *fc = flow_control_create(init_window);
    if (fc == NULL) return PBT_ERROR;

    http2_stream_t *stream = create_test_stream(1, init_window);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    int32_t increment = (int32_t)pbt_rand_range(1, 30000);
    int ret = flow_control_update_window(fc, stream, increment);
    if (ret != 0) {
        printf("  Trial %d: stream update_window failed\n", trial);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    int32_t expected = init_window + increment;
    if (stream->send_window != expected) {
        printf("  Trial %d: stream window expected %d, got %d\n",
               trial, expected, stream->send_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    /* Connection window should be unchanged */
    if (fc->connection_send_window != init_window) {
        printf("  Trial %d: conn window changed during stream update: %d != %d\n",
               trial, fc->connection_send_window, init_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 7e. Window overflow detection: update that would exceed 2^31-1 returns error.
 */
static pbt_result_t prop_window_overflow_detected(int trial) {
    /* Start with a large window close to max */
    int32_t init_window = HTTP2_MAX_WINDOW_SIZE - (int32_t)pbt_rand_range(0, 1000);
    flow_control_t *fc = flow_control_create(init_window);
    if (fc == NULL) return PBT_ERROR;

    /* Increment that would overflow */
    int32_t increment = (int32_t)pbt_rand_range(1001, 50000);
    int64_t would_be = (int64_t)init_window + increment;

    if (would_be <= HTTP2_MAX_WINDOW_SIZE) {
        /* Not actually an overflow case, skip */
        flow_control_destroy(fc);
        return PBT_SKIP;
    }

    int ret = flow_control_update_window(fc, NULL, increment);
    if (ret != HTTP2_FLOW_CONTROL_ERROR) {
        printf("  Trial %d: expected FLOW_CONTROL_ERROR for overflow "
               "(window=%d, increment=%d, sum=%lld)\n",
               trial, init_window, increment, (long long)would_be);
        flow_control_destroy(fc);
        return PBT_FAIL;
    }

    /* Window should be unchanged after error */
    if (fc->connection_send_window != init_window) {
        printf("  Trial %d: conn window changed on overflow: %d != %d\n",
               trial, fc->connection_send_window, init_window);
        flow_control_destroy(fc);
        return PBT_FAIL;
    }

    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 7f. Consume then update roundtrip: consume N, update N, window restored.
 */
static pbt_result_t prop_consume_update_roundtrip(int trial) {
    int32_t init_window = (int32_t)pbt_rand_range(1000, 65535);
    flow_control_t *fc = flow_control_create(init_window);
    if (fc == NULL) return PBT_ERROR;

    http2_stream_t *stream = create_test_stream(1, init_window);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    size_t consume = pbt_rand_range(1, (uint32_t)init_window);
    flow_control_consume_send(fc, stream, consume);

    /* Update connection window back */
    flow_control_update_window(fc, NULL, (int32_t)consume);
    /* Update stream window back */
    flow_control_update_window(fc, stream, (int32_t)consume);

    if (fc->connection_send_window != init_window) {
        printf("  Trial %d: conn window not restored: %d != %d\n",
               trial, fc->connection_send_window, init_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }
    if (stream->send_window != init_window) {
        printf("  Trial %d: stream window not restored: %d != %d\n",
               trial, stream->send_window, init_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/*============================================================================
 * Test Runner
 *============================================================================*/

typedef pbt_result_t (*property_fn)(int trial);

static int run_property_test(pbt_config_t *config, property_fn prop) {
    printf("\n--- Property Test: %s ---\n", config->name);
    printf("Trials: %d\n", config->trials);

    config->passed = 0;
    config->failed = 0;
    config->skipped = 0;

    for (int i = 0; i < config->trials; i++) {
        pbt_result_t result = prop(i + 1);
        switch (result) {
            case PBT_PASS:   config->passed++; break;
            case PBT_FAIL:   config->failed++;
                printf("  Stopping after first failure.\n");
                goto done;
            case PBT_SKIP:   config->skipped++; break;
            case PBT_ERROR:  config->failed++; goto done;
        }
    }
done:
    printf("Results: %d passed, %d failed, %d skipped\n",
           config->passed, config->failed, config->skipped);
    return config->failed > 0 ? 1 : 0;
}

/*============================================================================
 * Main
 *============================================================================*/

int main(void) {
    printf("========================================\n");
    printf("HTTP/2 Flow Control Window Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 7: 流量控制窗口不变量\n");
    printf("\n");
    printf("**Validates: Requirements 6.1, 6.2, 6.3, 6.5**\n");

    int total_failures = 0;
    pbt_seed((uint64_t)time(NULL));

    pbt_config_t config;

    config.name = "consume_send_decreases_windows";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_consume_send_decreases_windows);

    config.name = "consume_send_fails_insufficient_window";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_consume_send_fails_insufficient_window);

    config.name = "update_window_increases_connection";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_update_window_increases);

    config.name = "update_window_increases_stream";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_update_window_stream);

    config.name = "window_overflow_detected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_window_overflow_detected);

    config.name = "consume_update_roundtrip";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_consume_update_roundtrip);

    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

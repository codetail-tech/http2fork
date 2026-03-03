/**
 * @file test_http2_flow_block_pbt.c
 * @brief Property-based tests for HTTP/2 flow control blocking behavior
 * 
 * Feature: http2-support
 * Property 8: 流量控制阻塞行为
 * 
 * For any connection or stream with send window size W, when attempting to
 * send data of size S > W, the send operation should be blocked until
 * sufficient WINDOW_UPDATE frames are received to make window >= S.
 * 
 * **Validates: Requirements 6.4**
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
 * Property 8: Flow Control Blocking Behavior
 *============================================================================*/

/**
 * 8a. can_send returns 1 when window is sufficient.
 */
static pbt_result_t prop_can_send_when_sufficient(int trial) {
    int32_t window = (int32_t)pbt_rand_range(1, 65535);
    flow_control_t *fc = flow_control_create(window);
    if (fc == NULL) return PBT_ERROR;

    http2_stream_t *stream = create_test_stream(1, window);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    size_t size = pbt_rand_range(1, (uint32_t)window);
    int result = flow_control_can_send(fc, stream, size);
    if (result != 1) {
        printf("  Trial %d: can_send returned %d for size=%zu, window=%d\n",
               trial, result, size, window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 8b. can_send returns 0 when connection window is insufficient.
 */
static pbt_result_t prop_blocked_by_connection_window(int trial) {
    int32_t window = (int32_t)pbt_rand_range(1, 1000);
    flow_control_t *fc = flow_control_create(window);
    if (fc == NULL) return PBT_ERROR;

    /* Stream has plenty of window, but connection is limited */
    http2_stream_t *stream = create_test_stream(1, 65535);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    size_t too_large = (size_t)window + pbt_rand_range(1, 1000);
    int result = flow_control_can_send(fc, stream, too_large);
    if (result != 0) {
        printf("  Trial %d: can_send should be 0 (conn window=%d, size=%zu)\n",
               trial, window, too_large);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 8c. can_send returns 0 when stream window is insufficient.
 */
static pbt_result_t prop_blocked_by_stream_window(int trial) {
    int32_t stream_window = (int32_t)pbt_rand_range(1, 1000);
    flow_control_t *fc = flow_control_create(65535);
    if (fc == NULL) return PBT_ERROR;

    http2_stream_t *stream = create_test_stream(1, stream_window);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    size_t too_large = (size_t)stream_window + pbt_rand_range(1, 1000);
    int result = flow_control_can_send(fc, stream, too_large);
    if (result != 0) {
        printf("  Trial %d: can_send should be 0 (stream window=%d, size=%zu)\n",
               trial, stream_window, too_large);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 8d. After exhausting window, can_send blocks; after WINDOW_UPDATE, unblocks.
 */
static pbt_result_t prop_unblocked_after_window_update(int trial) {
    int32_t init_window = (int32_t)pbt_rand_range(100, 10000);
    flow_control_t *fc = flow_control_create(init_window);
    if (fc == NULL) return PBT_ERROR;

    http2_stream_t *stream = create_test_stream(1, init_window);
    if (stream == NULL) { flow_control_destroy(fc); return PBT_ERROR; }

    /* Exhaust the window */
    flow_control_consume_send(fc, stream, (size_t)init_window);

    /* Now blocked */
    size_t want = pbt_rand_range(1, 5000);
    if (flow_control_can_send(fc, stream, want) != 0) {
        printf("  Trial %d: should be blocked after exhausting window\n", trial);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    /* Send WINDOW_UPDATE for both connection and stream */
    int32_t increment = (int32_t)(want + pbt_rand_range(0, 1000));
    flow_control_update_window(fc, NULL, increment);
    flow_control_update_window(fc, stream, increment);

    /* Now should be unblocked */
    if (flow_control_can_send(fc, stream, want) != 1) {
        printf("  Trial %d: should be unblocked after WINDOW_UPDATE "
               "(want=%zu, conn=%d, stream=%d)\n",
               trial, want, fc->connection_send_window, stream->send_window);
        free(stream); flow_control_destroy(fc);
        return PBT_FAIL;
    }

    free(stream);
    flow_control_destroy(fc);
    return PBT_PASS;
}

/**
 * 8e. can_send with NULL stream only checks connection window.
 */
static pbt_result_t prop_can_send_connection_only(int trial) {
    int32_t window = (int32_t)pbt_rand_range(1, 65535);
    flow_control_t *fc = flow_control_create(window);
    if (fc == NULL) return PBT_ERROR;

    size_t ok_size = pbt_rand_range(1, (uint32_t)window);
    if (flow_control_can_send(fc, NULL, ok_size) != 1) {
        printf("  Trial %d: can_send(NULL stream) should be 1 for size=%zu, window=%d\n",
               trial, ok_size, window);
        flow_control_destroy(fc);
        return PBT_FAIL;
    }

    size_t too_large = (size_t)window + pbt_rand_range(1, 1000);
    if (flow_control_can_send(fc, NULL, too_large) != 0) {
        printf("  Trial %d: can_send(NULL stream) should be 0 for size=%zu, window=%d\n",
               trial, too_large, window);
        flow_control_destroy(fc);
        return PBT_FAIL;
    }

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
    printf("HTTP/2 Flow Control Blocking Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 8: 流量控制阻塞行为\n");
    printf("\n");
    printf("**Validates: Requirements 6.4**\n");

    int total_failures = 0;
    pbt_seed((uint64_t)time(NULL));

    pbt_config_t config;

    config.name = "can_send_when_sufficient";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_can_send_when_sufficient);

    config.name = "blocked_by_connection_window";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_blocked_by_connection_window);

    config.name = "blocked_by_stream_window";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_blocked_by_stream_window);

    config.name = "unblocked_after_window_update";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_unblocked_after_window_update);

    config.name = "can_send_connection_only";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_can_send_connection_only);

    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

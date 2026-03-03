/**
 * @file test_http2_stream_concurrent_pbt.c
 * @brief Property-based tests for HTTP/2 concurrent stream limits
 * 
 * Feature: http2-support
 * Property 6: 并发流数量限制
 * 
 * For any stream manager configured with max_concurrent_streams value N,
 * the number of active streams should never exceed N. When the active
 * stream count reaches N, new stream creation requests should be rejected.
 * 
 * **Validates: Requirements 4.7**
 * 
 * This file implements property-based testing using a minimal PBT framework
 * compatible with the theft library interface patterns.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "http2_stream.h"
#include "http2_types.h"

/*============================================================================
 * Minimal Property-Based Testing Framework
 * (Compatible with theft library patterns)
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
    uint64_t seed;
    int passed;
    int failed;
    int skipped;
} pbt_config_t;

/* Simple PRNG state */
static uint64_t pbt_rng_state;

static void pbt_seed(uint64_t seed) {
    pbt_rng_state = seed;
}

/* xorshift64 PRNG */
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

/* Generate a random uint32 in [lo, hi] inclusive */
static uint32_t pbt_rand_range(uint32_t lo, uint32_t hi) {
    if (lo >= hi) return lo;
    return lo + (pbt_rand32() % (hi - lo + 1));
}

/*============================================================================
 * Property 6: Concurrent Stream Limit
 * 
 * For any stream manager configured with max_concurrent_streams value N,
 * the number of active streams should never exceed N. When the active
 * stream count reaches N, new stream creation requests should be rejected.
 * 
 * **Validates: Requirements 4.7**
 *============================================================================*/

/**
 * 1. prop_active_count_never_exceeds_max:
 *    Create a stream_manager with a random max_concurrent_streams N (1-20).
 *    Create N streams with valid odd increasing IDs.
 *    After each creation, verify active_count <= N.
 *    All N creations should succeed.
 *    The (N+1)th creation should fail (return NULL).
 */
static pbt_result_t prop_active_count_never_exceeds_max(int trial) {
    uint32_t N = pbt_rand_range(1, 20);
    stream_manager_t *mgr = stream_manager_create(N, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) return PBT_ERROR;

    /* Create N streams with odd increasing IDs: 1, 3, 5, ... */
    for (uint32_t i = 0; i < N; i++) {
        uint32_t stream_id = 1 + i * 2;
        http2_stream_t *s = stream_manager_create_stream(mgr, stream_id);
        if (s == NULL) {
            printf("  Trial %d: Failed to create stream %u (i=%u, N=%u)\n",
                   trial, stream_id, i, N);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }

        size_t active = stream_manager_active_count(mgr);
        if (active > N) {
            printf("  Trial %d: active_count %zu exceeds max %u after creating stream %u\n",
                   trial, active, N, stream_id);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
    }

    /* The (N+1)th creation should fail */
    uint32_t extra_id = 1 + N * 2;
    http2_stream_t *extra = stream_manager_create_stream(mgr, extra_id);
    if (extra != NULL) {
        printf("  Trial %d: (N+1)th stream creation succeeded (N=%u, id=%u, active=%zu)\n",
               trial, N, extra_id, stream_manager_active_count(mgr));
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    /* Verify active count is exactly N */
    size_t final_active = stream_manager_active_count(mgr);
    if (final_active != N) {
        printf("  Trial %d: Expected active_count=%u, got %zu\n",
               trial, N, final_active);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 2. prop_closed_streams_free_slots:
 *    Create a manager with max_concurrent_streams = N (random 1-10).
 *    Fill it to capacity with N streams.
 *    Close some streams (random number, at least 1) using stream_reset.
 *    Verify that new streams can now be created (up to the number closed).
 *    Verify active_count stays <= N throughout.
 */
static pbt_result_t prop_closed_streams_free_slots(int trial) {
    uint32_t N = pbt_rand_range(1, 10);
    stream_manager_t *mgr = stream_manager_create(N, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) return PBT_ERROR;

    /* Fill to capacity */
    uint32_t next_id = 1;
    for (uint32_t i = 0; i < N; i++) {
        http2_stream_t *s = stream_manager_create_stream(mgr, next_id);
        if (s == NULL) {
            printf("  Trial %d: Failed to fill stream %u (N=%u)\n",
                   trial, next_id, N);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
        next_id += 2;
    }

    /* Close a random number of streams (at least 1) */
    uint32_t num_to_close = pbt_rand_range(1, N);
    for (uint32_t i = 0; i < num_to_close; i++) {
        /* Close stream at index i by resetting it */
        http2_stream_t *s = mgr->streams[i];
        if (s != NULL && s->state != STREAM_STATE_CLOSED) {
            stream_reset(s);
        }
    }

    size_t active_after_close = stream_manager_active_count(mgr);
    if (active_after_close > N) {
        printf("  Trial %d: active_count %zu > N=%u after closing\n",
               trial, active_after_close, N);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    /* Create new streams up to the number closed */
    uint32_t created = 0;
    for (uint32_t i = 0; i < num_to_close; i++) {
        http2_stream_t *s = stream_manager_create_stream(mgr, next_id);
        if (s == NULL) {
            printf("  Trial %d: Failed to create replacement stream %u "
                   "(closed=%u, created=%u, active=%zu, N=%u)\n",
                   trial, next_id, num_to_close, created,
                   stream_manager_active_count(mgr), N);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
        next_id += 2;
        created++;

        size_t active = stream_manager_active_count(mgr);
        if (active > N) {
            printf("  Trial %d: active_count %zu > N=%u during replacement\n",
                   trial, active, N);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 3. prop_active_count_accuracy:
 *    Create a manager with max_concurrent_streams = 20.
 *    Create a random number of streams (1-15).
 *    Close a random subset of them.
 *    Verify stream_manager_active_count returns the correct count
 *    (total created minus closed).
 */
static pbt_result_t prop_active_count_accuracy(int trial) {
    uint32_t max_conc = 20;
    stream_manager_t *mgr = stream_manager_create(max_conc, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) return PBT_ERROR;

    uint32_t num_streams = pbt_rand_range(1, 15);
    uint32_t next_id = 1;

    /* Create streams */
    for (uint32_t i = 0; i < num_streams; i++) {
        http2_stream_t *s = stream_manager_create_stream(mgr, next_id);
        if (s == NULL) {
            printf("  Trial %d: Failed to create stream %u\n", trial, next_id);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
        next_id += 2;
    }

    /* Close a random subset */
    uint32_t num_closed = 0;
    for (uint32_t i = 0; i < num_streams; i++) {
        if (pbt_rand32() % 2 == 0) {
            http2_stream_t *s = mgr->streams[i];
            if (s != NULL && s->state != STREAM_STATE_CLOSED) {
                stream_reset(s);
                num_closed++;
            }
        }
    }

    uint32_t expected_active = num_streams - num_closed;
    size_t actual_active = stream_manager_active_count(mgr);

    if (actual_active != expected_active) {
        printf("  Trial %d: Expected active=%u (created=%u - closed=%u), got %zu\n",
               trial, expected_active, num_streams, num_closed, actual_active);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 4. prop_max_concurrent_zero_rejects_all:
 *    Create a manager with max_concurrent_streams = 0.
 *    Attempt to create a stream → should fail (return NULL).
 *    active_count should be 0.
 */
static pbt_result_t prop_max_concurrent_zero_rejects_all(int trial) {
    stream_manager_t *mgr = stream_manager_create(0, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) return PBT_ERROR;

    /* Generate a random valid odd stream ID */
    uint32_t stream_id = 1 + 2 * (pbt_rand32() % 100);

    http2_stream_t *s = stream_manager_create_stream(mgr, stream_id);
    if (s != NULL) {
        printf("  Trial %d: Stream creation succeeded with max_concurrent=0 (id=%u)\n",
               trial, stream_id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    size_t active = stream_manager_active_count(mgr);
    if (active != 0) {
        printf("  Trial %d: active_count=%zu with max_concurrent=0\n",
               trial, active);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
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
            case PBT_PASS:
                config->passed++;
                break;
            case PBT_FAIL:
                config->failed++;
                printf("  Stopping after first failure.\n");
                goto done;
            case PBT_SKIP:
                config->skipped++;
                break;
            case PBT_ERROR:
                config->failed++;
                goto done;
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
    printf("HTTP/2 Stream Concurrent Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 6: 并发流数量限制\n");
    printf("\n");
    printf("For any stream manager configured with max_concurrent_streams\n");
    printf("value N, the number of active streams should never exceed N.\n");
    printf("When the active stream count reaches N, new stream creation\n");
    printf("requests should be rejected.\n");
    printf("\n");
    printf("**Validates: Requirements 4.7**\n");

    int total_failures = 0;

    /* Seed the PRNG */
    pbt_seed((uint64_t)time(NULL));

    /* Run property tests */
    pbt_config_t config;

    config.name = "active_count_never_exceeds_max";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_active_count_never_exceeds_max);

    config.name = "closed_streams_free_slots";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_closed_streams_free_slots);

    config.name = "active_count_accuracy";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_active_count_accuracy);

    config.name = "max_concurrent_zero_rejects_all";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_max_concurrent_zero_rejects_all);

    /* Final summary */
    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

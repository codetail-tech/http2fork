/**
 * @file test_http2_stream_id_pbt.c
 * @brief Property-based tests for HTTP/2 stream ID validation
 * 
 * Feature: http2-support
 * Property 4: 流 ID 验证规则
 * 
 * For any client-initiated stream ID, the stream manager should validate
 * that the ID is odd and strictly greater than the previously accepted
 * maximum stream ID. For valid stream IDs, stream creation should succeed;
 * for invalid stream IDs, PROTOCOL_ERROR should be returned.
 * 
 * **Validates: Requirements 4.2**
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

/*============================================================================
 * Property 4: Stream ID Validation Rules
 * 
 * For any client-initiated stream ID, the stream manager should validate
 * that the ID is odd and strictly greater than the previously accepted
 * maximum stream ID. Valid IDs should pass; invalid IDs should be rejected.
 * 
 * **Validates: Requirements 4.2**
 *============================================================================*/

/**
 * Property test: Valid odd, strictly increasing stream IDs pass validation.
 * 
 * Generate a sequence of odd, strictly increasing stream IDs.
 * Each should pass validation.
 */
static pbt_result_t prop_valid_odd_increasing_ids(int trial) {
    stream_manager_t *mgr = stream_manager_create(100, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) {
        return PBT_ERROR;
    }

    /* Generate a random number of IDs to validate (1 to 10) */
    int count = 1 + (int)(pbt_rand32() % 10);
    uint32_t current_id = 0;

    for (int i = 0; i < count; i++) {
        /* Generate a random odd increment (2, 4, 6, ...) to keep IDs odd and increasing */
        uint32_t increment = 2 * (1 + (pbt_rand32() % 50));
        uint32_t next_id = current_id + increment;

        /* Ensure it's odd: if current_id is 0, start at an odd number */
        if ((next_id & 1) == 0) {
            next_id += 1;
        }

        /* Guard against overflow */
        if (next_id <= current_id || next_id <= mgr->max_stream_id) {
            /* Skip this trial if we'd overflow */
            stream_manager_destroy(mgr);
            return PBT_SKIP;
        }

        int result = stream_manager_validate_stream_id(mgr, next_id);
        if (result != 0) {
            printf("  Trial %d: Valid stream ID %u rejected (max_stream_id=%u)\n",
                   trial, next_id, mgr->max_stream_id);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }

        /* Simulate what stream creation would do: update max_stream_id */
        mgr->max_stream_id = next_id;
        current_id = next_id;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * Property test: Even stream IDs (including 0) are always rejected.
 * 
 * Generate random even stream IDs. All should be rejected.
 */
static pbt_result_t prop_even_ids_rejected(int trial) {
    stream_manager_t *mgr = stream_manager_create(100, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) {
        return PBT_ERROR;
    }

    /* Generate a random even stream ID */
    uint32_t even_id = pbt_rand32();
    /* Make it even */
    even_id = even_id & ~((uint32_t)1);

    int result = stream_manager_validate_stream_id(mgr, even_id);
    if (result == 0) {
        printf("  Trial %d: Even stream ID %u was accepted (should be rejected)\n",
               trial, even_id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * Property test: Non-increasing stream IDs are rejected.
 * 
 * After validating a stream ID, try to validate a smaller or equal ID.
 * Should be rejected.
 */
static pbt_result_t prop_non_increasing_ids_rejected(int trial) {
    stream_manager_t *mgr = stream_manager_create(100, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) {
        return PBT_ERROR;
    }

    /* First, establish a valid stream ID */
    uint32_t first_id = 1 + 2 * (pbt_rand32() % 1000);
    /* Ensure it's odd */
    if ((first_id & 1) == 0) {
        first_id += 1;
    }
    /* Ensure it's at least 1 */
    if (first_id == 0) {
        first_id = 1;
    }

    int result = stream_manager_validate_stream_id(mgr, first_id);
    if (result != 0) {
        printf("  Trial %d: Setup failed - valid stream ID %u rejected\n",
               trial, first_id);
        stream_manager_destroy(mgr);
        return PBT_ERROR;
    }

    /* Simulate stream creation: update max_stream_id */
    mgr->max_stream_id = first_id;

    /* Now try a smaller or equal odd ID */
    uint32_t bad_id;
    if (first_id <= 1) {
        bad_id = 1;  /* Equal to first_id */
    } else {
        /* Generate an odd ID that is <= first_id */
        uint32_t offset = pbt_rand32() % ((first_id / 2) + 1);
        bad_id = first_id - 2 * offset;
        /* Ensure it's odd */
        if ((bad_id & 1) == 0) {
            if (bad_id > 0) {
                bad_id -= 1;
            } else {
                bad_id = 1;
            }
        }
        /* Ensure bad_id <= first_id */
        if (bad_id > first_id) {
            bad_id = first_id;
        }
    }

    result = stream_manager_validate_stream_id(mgr, bad_id);
    if (result == 0) {
        printf("  Trial %d: Non-increasing stream ID %u accepted after %u (should be rejected)\n",
               trial, bad_id, first_id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * Property test: Stream ID 0 is always rejected.
 */
static pbt_result_t prop_zero_id_rejected(int trial) {
    stream_manager_t *mgr = stream_manager_create(100, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) {
        return PBT_ERROR;
    }

    /* Optionally set a random max_stream_id to test in various states */
    uint32_t random_max = pbt_rand32() % 1000;
    /* Make it odd or 0 */
    if (random_max > 0 && (random_max & 1) == 0) {
        random_max -= 1;
    }
    mgr->max_stream_id = random_max;

    int result = stream_manager_validate_stream_id(mgr, 0);
    if (result == 0) {
        printf("  Trial %d: Stream ID 0 was accepted (max_stream_id=%u, should be rejected)\n",
               trial, mgr->max_stream_id);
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
                /* Stop on first failure */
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
    printf("HTTP/2 Stream ID Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 4: 流 ID 验证规则\n");
    printf("\n");
    printf("For any client-initiated stream ID, the stream manager should\n");
    printf("validate that the ID is odd and strictly greater than the\n");
    printf("previously accepted maximum stream ID.\n");
    printf("\n");
    printf("**Validates: Requirements 4.2**\n");

    int total_failures = 0;

    /* Seed the PRNG */
    pbt_seed((uint64_t)time(NULL));

    /* Run property tests */
    pbt_config_t config;

    config.name = "valid_odd_increasing_ids";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_valid_odd_increasing_ids);

    config.name = "even_ids_rejected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_even_ids_rejected);

    config.name = "non_increasing_ids_rejected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_non_increasing_ids_rejected);

    config.name = "zero_id_rejected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_zero_id_rejected);

    /* Final summary */
    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

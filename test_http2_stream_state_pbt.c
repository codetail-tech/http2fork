/**
 * @file test_http2_stream_state_pbt.c
 * @brief Property-based tests for HTTP/2 stream state transitions
 * 
 * Feature: http2-support
 * Property 5: 流状态转换正确性
 * 
 * For any stream in the open state, when receiving a frame with the
 * END_STREAM flag, the stream state should transition to half-closed (remote);
 * when receiving a RST_STREAM frame, the stream state should immediately
 * transition to closed.
 * 
 * **Validates: Requirements 4.4, 4.5, 4.6**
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

/* Generate a random odd stream ID >= 1 */
static uint32_t gen_odd_stream_id(void) {
    uint32_t id = 1 + (pbt_rand32() % 0x7FFFFFFE);
    if ((id & 1) == 0) {
        id += 1;
    }
    if (id == 0) {
        id = 1;
    }
    return id;
}

/*============================================================================
 * Helper: Create a stream manager and a stream in OPEN state
 *============================================================================*/

static stream_manager_t *create_mgr_with_open_stream(uint32_t stream_id,
                                                      http2_stream_t **out_stream) {
    stream_manager_t *mgr = stream_manager_create(100, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) {
        return NULL;
    }
    http2_stream_t *stream = stream_manager_create_stream(mgr, stream_id);
    if (stream == NULL) {
        stream_manager_destroy(mgr);
        return NULL;
    }
    *out_stream = stream;
    return mgr;
}

/*============================================================================
 * Property 5: Stream State Transition Correctness
 * 
 * **Validates: Requirements 4.4, 4.5, 4.6**
 *============================================================================*/

/**
 * 1. prop_open_recv_end_stream:
 *    Create a stream (OPEN state), call stream_recv_end_stream
 *    → state should be HALF_CLOSED_REMOTE.
 */
static pbt_result_t prop_open_recv_end_stream(int trial) {
    uint32_t id = gen_odd_stream_id();
    http2_stream_t *stream = NULL;
    stream_manager_t *mgr = create_mgr_with_open_stream(id, &stream);
    if (mgr == NULL) return PBT_ERROR;

    int ret = stream_recv_end_stream(stream);
    if (ret != 0) {
        printf("  Trial %d: stream_recv_end_stream returned %d on OPEN stream (id=%u)\n",
               trial, ret, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }
    if (stream->state != STREAM_STATE_HALF_CLOSED_REMOTE) {
        printf("  Trial %d: Expected HALF_CLOSED_REMOTE, got %d (id=%u)\n",
               trial, stream->state, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 2. prop_open_send_end_stream:
 *    Create a stream (OPEN state), call stream_send_end_stream
 *    → state should be HALF_CLOSED_LOCAL.
 */
static pbt_result_t prop_open_send_end_stream(int trial) {
    uint32_t id = gen_odd_stream_id();
    http2_stream_t *stream = NULL;
    stream_manager_t *mgr = create_mgr_with_open_stream(id, &stream);
    if (mgr == NULL) return PBT_ERROR;

    int ret = stream_send_end_stream(stream);
    if (ret != 0) {
        printf("  Trial %d: stream_send_end_stream returned %d on OPEN stream (id=%u)\n",
               trial, ret, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }
    if (stream->state != STREAM_STATE_HALF_CLOSED_LOCAL) {
        printf("  Trial %d: Expected HALF_CLOSED_LOCAL, got %d (id=%u)\n",
               trial, stream->state, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 3. prop_open_reset_closes:
 *    Create a stream (OPEN state), call stream_reset
 *    → state should be CLOSED.
 */
static pbt_result_t prop_open_reset_closes(int trial) {
    uint32_t id = gen_odd_stream_id();
    http2_stream_t *stream = NULL;
    stream_manager_t *mgr = create_mgr_with_open_stream(id, &stream);
    if (mgr == NULL) return PBT_ERROR;

    int ret = stream_reset(stream);
    if (ret != 0) {
        printf("  Trial %d: stream_reset returned %d on OPEN stream (id=%u)\n",
               trial, ret, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }
    if (stream->state != STREAM_STATE_CLOSED) {
        printf("  Trial %d: Expected CLOSED, got %d (id=%u)\n",
               trial, stream->state, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 4. prop_half_closed_remote_send_closes:
 *    Create stream, recv_end_stream (→ HALF_CLOSED_REMOTE),
 *    then send_end_stream → state should be CLOSED.
 */
static pbt_result_t prop_half_closed_remote_send_closes(int trial) {
    uint32_t id = gen_odd_stream_id();
    http2_stream_t *stream = NULL;
    stream_manager_t *mgr = create_mgr_with_open_stream(id, &stream);
    if (mgr == NULL) return PBT_ERROR;

    /* Transition to HALF_CLOSED_REMOTE */
    int ret = stream_recv_end_stream(stream);
    if (ret != 0 || stream->state != STREAM_STATE_HALF_CLOSED_REMOTE) {
        printf("  Trial %d: Setup failed - could not reach HALF_CLOSED_REMOTE (id=%u)\n",
               trial, id);
        stream_manager_destroy(mgr);
        return PBT_ERROR;
    }

    /* Now send_end_stream should close it */
    ret = stream_send_end_stream(stream);
    if (ret != 0) {
        printf("  Trial %d: stream_send_end_stream returned %d on HALF_CLOSED_REMOTE (id=%u)\n",
               trial, ret, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }
    if (stream->state != STREAM_STATE_CLOSED) {
        printf("  Trial %d: Expected CLOSED, got %d (id=%u)\n",
               trial, stream->state, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 5. prop_half_closed_local_recv_closes:
 *    Create stream, send_end_stream (→ HALF_CLOSED_LOCAL),
 *    then recv_end_stream → state should be CLOSED.
 */
static pbt_result_t prop_half_closed_local_recv_closes(int trial) {
    uint32_t id = gen_odd_stream_id();
    http2_stream_t *stream = NULL;
    stream_manager_t *mgr = create_mgr_with_open_stream(id, &stream);
    if (mgr == NULL) return PBT_ERROR;

    /* Transition to HALF_CLOSED_LOCAL */
    int ret = stream_send_end_stream(stream);
    if (ret != 0 || stream->state != STREAM_STATE_HALF_CLOSED_LOCAL) {
        printf("  Trial %d: Setup failed - could not reach HALF_CLOSED_LOCAL (id=%u)\n",
               trial, id);
        stream_manager_destroy(mgr);
        return PBT_ERROR;
    }

    /* Now recv_end_stream should close it */
    ret = stream_recv_end_stream(stream);
    if (ret != 0) {
        printf("  Trial %d: stream_recv_end_stream returned %d on HALF_CLOSED_LOCAL (id=%u)\n",
               trial, ret, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }
    if (stream->state != STREAM_STATE_CLOSED) {
        printf("  Trial %d: Expected CLOSED, got %d (id=%u)\n",
               trial, stream->state, id);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 6. prop_half_closed_reset_closes:
 *    Create stream, transition to either half-closed state (randomly),
 *    then stream_reset → state should be CLOSED.
 */
static pbt_result_t prop_half_closed_reset_closes(int trial) {
    uint32_t id = gen_odd_stream_id();
    http2_stream_t *stream = NULL;
    stream_manager_t *mgr = create_mgr_with_open_stream(id, &stream);
    if (mgr == NULL) return PBT_ERROR;

    /* Randomly choose which half-closed state */
    int choose_remote = (pbt_rand32() & 1);
    int ret;

    if (choose_remote) {
        ret = stream_recv_end_stream(stream);
        if (ret != 0 || stream->state != STREAM_STATE_HALF_CLOSED_REMOTE) {
            printf("  Trial %d: Setup failed - could not reach HALF_CLOSED_REMOTE (id=%u)\n",
                   trial, id);
            stream_manager_destroy(mgr);
            return PBT_ERROR;
        }
    } else {
        ret = stream_send_end_stream(stream);
        if (ret != 0 || stream->state != STREAM_STATE_HALF_CLOSED_LOCAL) {
            printf("  Trial %d: Setup failed - could not reach HALF_CLOSED_LOCAL (id=%u)\n",
                   trial, id);
            stream_manager_destroy(mgr);
            return PBT_ERROR;
        }
    }

    /* Reset should close from either half-closed state */
    ret = stream_reset(stream);
    if (ret != 0) {
        printf("  Trial %d: stream_reset returned %d on half-closed stream (id=%u, remote=%d)\n",
               trial, ret, id, choose_remote);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }
    if (stream->state != STREAM_STATE_CLOSED) {
        printf("  Trial %d: Expected CLOSED after reset, got %d (id=%u, remote=%d)\n",
               trial, stream->state, id, choose_remote);
        stream_manager_destroy(mgr);
        return PBT_FAIL;
    }

    stream_manager_destroy(mgr);
    return PBT_PASS;
}

/**
 * 7. prop_invalid_transitions_rejected:
 *    Test that invalid transitions return -1:
 *    - recv_end_stream on CLOSED stream
 *    - send_end_stream on CLOSED stream
 *    - stream_reset on CLOSED stream
 *    - recv_end_stream on HALF_CLOSED_REMOTE stream
 *    - send_end_stream on HALF_CLOSED_LOCAL stream
 */
static pbt_result_t prop_invalid_transitions_rejected(int trial) {
    uint32_t base_id = gen_odd_stream_id();
    /* We need multiple streams with different IDs; ensure they're increasing */
    uint32_t ids[5];
    ids[0] = base_id;
    for (int i = 1; i < 5; i++) {
        ids[i] = ids[i - 1] + 2;
        if (ids[i] <= ids[i - 1]) {
            /* Overflow, skip */
            return PBT_SKIP;
        }
    }

    stream_manager_t *mgr = stream_manager_create(100, HTTP2_DEFAULT_WINDOW_SIZE);
    if (mgr == NULL) return PBT_ERROR;

    int ret;

    /* --- Test 1: recv_end_stream on CLOSED stream --- */
    {
        http2_stream_t *s = stream_manager_create_stream(mgr, ids[0]);
        if (s == NULL) { stream_manager_destroy(mgr); return PBT_ERROR; }
        stream_reset(s); /* → CLOSED */
        ret = stream_recv_end_stream(s);
        if (ret != -1) {
            printf("  Trial %d: recv_end_stream on CLOSED returned %d (expected -1, id=%u)\n",
                   trial, ret, ids[0]);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
    }

    /* --- Test 2: send_end_stream on CLOSED stream --- */
    {
        http2_stream_t *s = stream_manager_create_stream(mgr, ids[1]);
        if (s == NULL) { stream_manager_destroy(mgr); return PBT_ERROR; }
        stream_reset(s); /* → CLOSED */
        ret = stream_send_end_stream(s);
        if (ret != -1) {
            printf("  Trial %d: send_end_stream on CLOSED returned %d (expected -1, id=%u)\n",
                   trial, ret, ids[1]);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
    }

    /* --- Test 3: stream_reset on CLOSED stream --- */
    {
        http2_stream_t *s = stream_manager_create_stream(mgr, ids[2]);
        if (s == NULL) { stream_manager_destroy(mgr); return PBT_ERROR; }
        stream_reset(s); /* → CLOSED */
        ret = stream_reset(s);
        if (ret != -1) {
            printf("  Trial %d: stream_reset on CLOSED returned %d (expected -1, id=%u)\n",
                   trial, ret, ids[2]);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
    }

    /* --- Test 4: recv_end_stream on HALF_CLOSED_REMOTE --- */
    {
        http2_stream_t *s = stream_manager_create_stream(mgr, ids[3]);
        if (s == NULL) { stream_manager_destroy(mgr); return PBT_ERROR; }
        stream_recv_end_stream(s); /* OPEN → HALF_CLOSED_REMOTE */
        ret = stream_recv_end_stream(s);
        if (ret != -1) {
            printf("  Trial %d: recv_end_stream on HALF_CLOSED_REMOTE returned %d (expected -1, id=%u)\n",
                   trial, ret, ids[3]);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
    }

    /* --- Test 5: send_end_stream on HALF_CLOSED_LOCAL --- */
    {
        http2_stream_t *s = stream_manager_create_stream(mgr, ids[4]);
        if (s == NULL) { stream_manager_destroy(mgr); return PBT_ERROR; }
        stream_send_end_stream(s); /* OPEN → HALF_CLOSED_LOCAL */
        ret = stream_send_end_stream(s);
        if (ret != -1) {
            printf("  Trial %d: send_end_stream on HALF_CLOSED_LOCAL returned %d (expected -1, id=%u)\n",
                   trial, ret, ids[4]);
            stream_manager_destroy(mgr);
            return PBT_FAIL;
        }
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
    printf("HTTP/2 Stream State Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 5: 流状态转换正确性\n");
    printf("\n");
    printf("For any stream in the open state, when receiving a frame with\n");
    printf("END_STREAM flag, the state should transition to half-closed\n");
    printf("(remote); when receiving RST_STREAM, the state should\n");
    printf("immediately transition to closed.\n");
    printf("\n");
    printf("**Validates: Requirements 4.4, 4.5, 4.6**\n");

    int total_failures = 0;

    /* Seed the PRNG */
    pbt_seed((uint64_t)time(NULL));

    /* Run property tests */
    pbt_config_t config;

    config.name = "open_recv_end_stream -> HALF_CLOSED_REMOTE";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_open_recv_end_stream);

    config.name = "open_send_end_stream -> HALF_CLOSED_LOCAL";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_open_send_end_stream);

    config.name = "open_reset -> CLOSED";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_open_reset_closes);

    config.name = "half_closed_remote + send_end_stream -> CLOSED";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_half_closed_remote_send_closes);

    config.name = "half_closed_local + recv_end_stream -> CLOSED";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_half_closed_local_recv_closes);

    config.name = "half_closed + reset -> CLOSED";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_half_closed_reset_closes);

    config.name = "invalid_transitions_rejected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_invalid_transitions_rejected);

    /* Final summary */
    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

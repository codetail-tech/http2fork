/**
 * @file test_http2_preface_pbt.c
 * @brief Property-based tests for HTTP/2 connection preface validation
 * 
 * Feature: http2-support
 * Property 13: 连接前言验证
 * 
 * For any received connection preface, if the first 24 bytes exactly match
 * the HTTP/2 magic "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", it should be
 * recognized as a valid HTTP/2 connection; otherwise it should be rejected.
 * 
 * **Validates: Requirements 1.1**
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include "http2_connection.h"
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

static uint8_t pbt_rand8(void) {
    return (uint8_t)(pbt_rand64() & 0xFF);
}

static void pbt_rand_bytes(uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        buf[i] = pbt_rand8();
    }
}

/*============================================================================
 * Helper: create a socketpair, write preface data to one end,
 *         then call http2_handle_preface on a connection using the other end.
 *============================================================================*/

static int test_preface_with_data(const uint8_t *data, size_t len) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        return -2; /* socketpair error */
    }
    
    /* Write the preface data to sv[0], connection reads from sv[1] */
    if (len > 0) {
        ssize_t written = write(sv[0], data, len);
        if (written < 0 || (size_t)written != len) {
            close(sv[0]);
            close(sv[1]);
            return -2;
        }
    }
    shutdown(sv[0], SHUT_WR);
    
    /* Create connection on the reading end */
    http2_connection_t *conn = http2_connection_create(sv[1]);
    if (conn == NULL) {
        close(sv[0]);
        close(sv[1]);
        return -2;
    }
    
    int result = http2_handle_preface(conn);
    
    http2_connection_destroy(conn);
    close(sv[0]);
    close(sv[1]);
    
    return result;
}

/*============================================================================
 * Property: Valid preface is always accepted
 *============================================================================*/

static pbt_result_t prop_valid_preface_accepted(int trial) {
    const uint8_t *preface = (const uint8_t *)HTTP2_CONNECTION_PREFACE;
    
    int result = test_preface_with_data(preface, HTTP2_CONNECTION_PREFACE_LEN);
    if (result == -2) {
        printf("  Trial %d: Setup error\n", trial);
        return PBT_ERROR;
    }
    if (result != 0) {
        printf("  Trial %d: Valid preface was rejected (result=%d)\n", trial, result);
        return PBT_FAIL;
    }
    return PBT_PASS;
}

/*============================================================================
 * Property: Random 24 bytes (not matching magic) are rejected
 *============================================================================*/

static pbt_result_t prop_random_bytes_rejected(int trial) {
    uint8_t data[HTTP2_CONNECTION_PREFACE_LEN];
    const uint8_t *valid = (const uint8_t *)HTTP2_CONNECTION_PREFACE;
    
    /* Generate random bytes, ensure they don't accidentally match */
    do {
        pbt_rand_bytes(data, HTTP2_CONNECTION_PREFACE_LEN);
    } while (memcmp(data, valid, HTTP2_CONNECTION_PREFACE_LEN) == 0);
    
    int result = test_preface_with_data(data, HTTP2_CONNECTION_PREFACE_LEN);
    if (result == -2) {
        printf("  Trial %d: Setup error\n", trial);
        return PBT_ERROR;
    }
    if (result == 0) {
        printf("  Trial %d: Random bytes were accepted as valid preface\n", trial);
        printf("  Data: ");
        for (int i = 0; i < HTTP2_CONNECTION_PREFACE_LEN; i++) {
            printf("%02x ", data[i]);
        }
        printf("\n");
        return PBT_FAIL;
    }
    return PBT_PASS;
}

/*============================================================================
 * Property: Single-byte mutation of valid preface is rejected
 *============================================================================*/

static pbt_result_t prop_mutated_preface_rejected(int trial) {
    uint8_t data[HTTP2_CONNECTION_PREFACE_LEN];
    memcpy(data, HTTP2_CONNECTION_PREFACE, HTTP2_CONNECTION_PREFACE_LEN);
    
    /* Pick a random position and flip a random bit */
    int pos = (int)(pbt_rand64() % HTTP2_CONNECTION_PREFACE_LEN);
    uint8_t original = data[pos];
    uint8_t mask = (uint8_t)(1 << (pbt_rand64() % 8));
    data[pos] ^= mask;
    
    /* Ensure we actually changed something */
    if (data[pos] == original) {
        return PBT_SKIP;
    }
    
    int result = test_preface_with_data(data, HTTP2_CONNECTION_PREFACE_LEN);
    if (result == -2) {
        printf("  Trial %d: Setup error\n", trial);
        return PBT_ERROR;
    }
    if (result == 0) {
        printf("  Trial %d: Mutated preface was accepted (pos=%d, 0x%02x->0x%02x)\n",
               trial, pos, original, data[pos]);
        return PBT_FAIL;
    }
    return PBT_PASS;
}

/*============================================================================
 * Property: Truncated preface is rejected
 *============================================================================*/

static pbt_result_t prop_truncated_preface_rejected(int trial) {
    /* Send fewer than 24 bytes (1 to 23) */
    size_t len = 1 + (pbt_rand64() % (HTTP2_CONNECTION_PREFACE_LEN - 1));
    const uint8_t *preface = (const uint8_t *)HTTP2_CONNECTION_PREFACE;
    
    int result = test_preface_with_data(preface, len);
    if (result == -2) {
        printf("  Trial %d: Setup error\n", trial);
        return PBT_ERROR;
    }
    if (result == 0) {
        printf("  Trial %d: Truncated preface (%zu bytes) was accepted\n", trial, len);
        return PBT_FAIL;
    }
    return PBT_PASS;
}

/*============================================================================
 * Property: Empty data is rejected
 *============================================================================*/

static pbt_result_t prop_empty_preface_rejected(int trial) {
    int result = test_preface_with_data(NULL, 0);
    if (result == -2) {
        printf("  Trial %d: Setup error\n", trial);
        return PBT_ERROR;
    }
    if (result == 0) {
        printf("  Trial %d: Empty preface was accepted\n", trial);
        return PBT_FAIL;
    }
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
    printf("HTTP/2 Connection Preface Property Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 13: 连接前言验证\n");
    printf("\n");
    printf("For any received connection preface, if the first 24 bytes\n");
    printf("exactly match the HTTP/2 magic, it should be accepted;\n");
    printf("otherwise it should be rejected.\n");
    printf("\n");
    printf("**Validates: Requirements 1.1**\n");

    int total_failures = 0;

    pbt_seed((uint64_t)time(NULL));

    pbt_config_t config;

    config.name = "valid_preface_accepted";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_valid_preface_accepted);

    config.name = "random_bytes_rejected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_random_bytes_rejected);

    config.name = "mutated_preface_rejected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_mutated_preface_rejected);

    config.name = "truncated_preface_rejected";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_truncated_preface_rejected);

    config.name = "empty_preface_rejected";
    config.trials = 1;
    total_failures += run_property_test(&config, prop_empty_preface_rejected);

    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n",
           total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

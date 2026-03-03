/**
 * @file test_http2_upgrade_pbt.c
 * @brief Property-based tests for HTTP/2 protocol upgrade response format
 * 
 * Feature: http2-support
 * Property 12: 协议升级响应格式
 * 
 * For any successful h2c protocol upgrade, the server's HTTP/1.1 101
 * Switching Protocols response must contain the "Upgrade: h2c" header.
 * 
 * **Validates: Requirements 9.5**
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
    uint64_t seed;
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

/*============================================================================
 * Helper: case-insensitive substring search
 *============================================================================*/

static const char *strcasestr_local(const char *haystack, const char *needle) {
    if (!needle[0]) return haystack;
    size_t nlen = strlen(needle);
    for (; *haystack; haystack++) {
        if (strncasecmp(haystack, needle, nlen) == 0) {
            return haystack;
        }
    }
    return NULL;
}

/*============================================================================
 * Helper: create a socketpair and call http2_send_upgrade_response,
 *         then read the response from the other end.
 *============================================================================*/

static int capture_upgrade_response(char *buf, size_t buf_size, ssize_t *out_len) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        return -1;
    }

    int ret = http2_send_upgrade_response(sv[0]);
    /* Shut down write side so read won't block */
    shutdown(sv[0], SHUT_WR);

    *out_len = read(sv[1], buf, buf_size - 1);
    if (*out_len > 0) {
        buf[*out_len] = '\0';
    }

    close(sv[0]);
    close(sv[1]);
    return ret;
}

/*============================================================================
 * Property 12: 协议升级响应格式
 *
 * For any successful h2c protocol upgrade, the HTTP/1.1 101 Switching
 * Protocols response MUST contain the "Upgrade: h2c" header.
 *
 * **Validates: Requirements 9.5**
 *============================================================================*/

/**
 * Property test: Upgrade response contains "Upgrade: h2c" header
 */
static pbt_result_t prop_upgrade_contains_h2c_header(int trial) {
    char buf[1024];
    ssize_t len = 0;

    int ret = capture_upgrade_response(buf, sizeof(buf), &len);
    if (ret != 0) {
        printf("  Trial %d: http2_send_upgrade_response returned error %d\n",
               trial, ret);
        return PBT_FAIL;
    }
    if (len <= 0) {
        printf("  Trial %d: No data received from upgrade response\n", trial);
        return PBT_FAIL;
    }

    /* Must contain "Upgrade: h2c" (case-insensitive per HTTP spec) */
    if (strcasestr_local(buf, "Upgrade: h2c") == NULL) {
        printf("  Trial %d: Response missing 'Upgrade: h2c' header\n", trial);
        printf("  Response:\n%s\n", buf);
        return PBT_FAIL;
    }

    return PBT_PASS;
}

/**
 * Property test: Upgrade response starts with "HTTP/1.1 101"
 */
static pbt_result_t prop_upgrade_status_101(int trial) {
    char buf[1024];
    ssize_t len = 0;

    int ret = capture_upgrade_response(buf, sizeof(buf), &len);
    if (ret != 0) {
        printf("  Trial %d: http2_send_upgrade_response returned error %d\n",
               trial, ret);
        return PBT_FAIL;
    }
    if (len <= 0) {
        printf("  Trial %d: No data received\n", trial);
        return PBT_FAIL;
    }

    if (strncmp(buf, "HTTP/1.1 101", 12) != 0) {
        printf("  Trial %d: Response does not start with 'HTTP/1.1 101'\n", trial);
        printf("  Response:\n%s\n", buf);
        return PBT_FAIL;
    }

    return PBT_PASS;
}

/**
 * Property test: Upgrade response contains "Connection: Upgrade" header
 */
static pbt_result_t prop_upgrade_contains_connection_header(int trial) {
    char buf[1024];
    ssize_t len = 0;

    int ret = capture_upgrade_response(buf, sizeof(buf), &len);
    if (ret != 0) {
        printf("  Trial %d: http2_send_upgrade_response returned error %d\n",
               trial, ret);
        return PBT_FAIL;
    }
    if (len <= 0) {
        printf("  Trial %d: No data received\n", trial);
        return PBT_FAIL;
    }

    if (strcasestr_local(buf, "Connection: Upgrade") == NULL) {
        printf("  Trial %d: Response missing 'Connection: Upgrade' header\n", trial);
        printf("  Response:\n%s\n", buf);
        return PBT_FAIL;
    }

    return PBT_PASS;
}

/**
 * Property test: Upgrade response ends with double CRLF
 */
static pbt_result_t prop_upgrade_ends_with_crlf(int trial) {
    char buf[1024];
    ssize_t len = 0;

    int ret = capture_upgrade_response(buf, sizeof(buf), &len);
    if (ret != 0) {
        printf("  Trial %d: http2_send_upgrade_response returned error %d\n",
               trial, ret);
        return PBT_FAIL;
    }
    if (len < 4) {
        printf("  Trial %d: Response too short (%zd bytes)\n", trial, len);
        return PBT_FAIL;
    }

    /* HTTP response headers must end with \r\n\r\n */
    if (strstr(buf, "\r\n\r\n") == NULL) {
        printf("  Trial %d: Response does not end with \\r\\n\\r\\n\n", trial);
        printf("  Response:\n%s\n", buf);
        return PBT_FAIL;
    }

    return PBT_PASS;
}

/**
 * Property test: Repeated calls produce identical responses (determinism)
 *
 * For any number of invocations, the upgrade response must be identical,
 * since the response format is fixed by the protocol.
 */
static pbt_result_t prop_upgrade_response_deterministic(int trial) {
    char buf1[1024], buf2[1024];
    ssize_t len1 = 0, len2 = 0;

    int ret1 = capture_upgrade_response(buf1, sizeof(buf1), &len1);
    int ret2 = capture_upgrade_response(buf2, sizeof(buf2), &len2);

    if (ret1 != 0 || ret2 != 0) {
        printf("  Trial %d: One of the calls failed (ret1=%d, ret2=%d)\n",
               trial, ret1, ret2);
        return PBT_FAIL;
    }

    if (len1 != len2 || memcmp(buf1, buf2, (size_t)len1) != 0) {
        printf("  Trial %d: Responses differ between calls\n", trial);
        printf("  Response 1 (%zd bytes):\n%s\n", len1, buf1);
        printf("  Response 2 (%zd bytes):\n%s\n", len2, buf2);
        return PBT_FAIL;
    }

    (void)pbt_rand64(); /* consume PRNG to vary trial state */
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
    printf("HTTP/2 Protocol Upgrade Property Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 12: 协议升级响应格式\n");
    printf("\n");
    printf("For any successful h2c protocol upgrade, the server's\n");
    printf("HTTP/1.1 101 Switching Protocols response must contain\n");
    printf("the 'Upgrade: h2c' header.\n");
    printf("\n");
    printf("**Validates: Requirements 9.5**\n");

    int total_failures = 0;

    pbt_seed((uint64_t)time(NULL));

    pbt_config_t config;

    config.name = "upgrade_response_contains_h2c_header";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_upgrade_contains_h2c_header);

    config.name = "upgrade_response_status_101";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_upgrade_status_101);

    config.name = "upgrade_response_contains_connection_header";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_upgrade_contains_connection_header);

    config.name = "upgrade_response_ends_with_crlf";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_upgrade_ends_with_crlf);

    config.name = "upgrade_response_deterministic";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_upgrade_response_deterministic);

    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n",
           total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

/**
 * @file test_http2_goaway_pbt.c
 * @brief Property-based tests for HTTP/2 GOAWAY frame correctness
 * 
 * Feature: http2-support
 * Property 10: GOAWAY 帧内容正确性
 * 
 * For any sent GOAWAY frame, it should contain the correct last processed
 * stream ID and the appropriate error code.
 * 
 * **Validates: Requirements 8.3**
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include "http2_connection.h"
#include "http2_frame.h"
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

static uint32_t pbt_rand31(void) {
    return (uint32_t)(pbt_rand64() & 0x7FFFFFFF);
}

/*============================================================================
 * Helper: send a GOAWAY via socketpair and capture the raw frame
 *============================================================================*/

static int capture_goaway(uint32_t last_stream_id, uint32_t error_code,
                          uint8_t *out_buf, size_t out_size, ssize_t *out_len) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        return -1;
    }
    
    http2_connection_t *conn = http2_connection_create(sv[0]);
    if (conn == NULL) {
        close(sv[0]);
        close(sv[1]);
        return -1;
    }
    
    int ret = http2_send_goaway(conn, last_stream_id, error_code);
    shutdown(sv[0], SHUT_WR);
    
    *out_len = read(sv[1], out_buf, out_size);
    
    http2_connection_destroy(conn);
    close(sv[0]);
    close(sv[1]);
    
    return ret;
}

/* Extract 32-bit big-endian value from buffer */
static uint32_t read_uint32(const uint8_t *buf) {
    return ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) |
           ((uint32_t)buf[2] << 8) | buf[3];
}

/*============================================================================
 * Property: GOAWAY contains correct last_stream_id
 *============================================================================*/

static pbt_result_t prop_goaway_last_stream_id(int trial) {
    uint32_t last_stream_id = pbt_rand31();
    uint32_t error_code = (uint32_t)(pbt_rand64() % 14); /* valid error codes 0x0-0xd */
    
    uint8_t buf[64];
    ssize_t len = 0;
    
    int ret = capture_goaway(last_stream_id, error_code, buf, sizeof(buf), &len);
    if (ret != HTTP2_SUCCESS) {
        printf("  Trial %d: http2_send_goaway returned error\n", trial);
        return PBT_FAIL;
    }
    
    /* GOAWAY frame: 9-byte header + 8-byte payload (4 last_stream_id + 4 error_code) */
    if (len < HTTP2_FRAME_HEADER_SIZE + 8) {
        printf("  Trial %d: Response too short (%zd bytes)\n", trial, len);
        return PBT_FAIL;
    }
    
    /* Extract last_stream_id from payload (first 4 bytes, 31-bit) */
    const uint8_t *payload = buf + HTTP2_FRAME_HEADER_SIZE;
    uint32_t got_stream_id = read_uint32(payload) & 0x7FFFFFFF;
    
    if (got_stream_id != last_stream_id) {
        printf("  Trial %d: last_stream_id mismatch (expected %u, got %u)\n",
               trial, last_stream_id, got_stream_id);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/*============================================================================
 * Property: GOAWAY contains correct error code
 *============================================================================*/

static pbt_result_t prop_goaway_error_code(int trial) {
    uint32_t last_stream_id = pbt_rand31();
    uint32_t error_code = (uint32_t)(pbt_rand64() % 14);
    
    uint8_t buf[64];
    ssize_t len = 0;
    
    int ret = capture_goaway(last_stream_id, error_code, buf, sizeof(buf), &len);
    if (ret != HTTP2_SUCCESS) {
        printf("  Trial %d: http2_send_goaway returned error\n", trial);
        return PBT_FAIL;
    }
    
    if (len < HTTP2_FRAME_HEADER_SIZE + 8) {
        printf("  Trial %d: Response too short\n", trial);
        return PBT_FAIL;
    }
    
    /* Extract error_code from payload (bytes 4-7) */
    const uint8_t *payload = buf + HTTP2_FRAME_HEADER_SIZE;
    uint32_t got_error_code = read_uint32(payload + 4);
    
    if (got_error_code != error_code) {
        printf("  Trial %d: error_code mismatch (expected 0x%x, got 0x%x)\n",
               trial, error_code, got_error_code);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/*============================================================================
 * Property: GOAWAY frame type and stream_id are correct
 *============================================================================*/

static pbt_result_t prop_goaway_frame_metadata(int trial) {
    uint32_t last_stream_id = pbt_rand31();
    uint32_t error_code = (uint32_t)(pbt_rand64() % 14);
    
    uint8_t buf[64];
    ssize_t len = 0;
    
    int ret = capture_goaway(last_stream_id, error_code, buf, sizeof(buf), &len);
    if (ret != HTTP2_SUCCESS) {
        printf("  Trial %d: http2_send_goaway returned error\n", trial);
        return PBT_FAIL;
    }
    
    http2_frame_t frame;
    if (http2_frame_parse_header(buf, &frame) != HTTP2_SUCCESS) {
        printf("  Trial %d: Failed to parse frame header\n", trial);
        return PBT_FAIL;
    }
    
    if (frame.type != HTTP2_FRAME_GOAWAY) {
        printf("  Trial %d: Wrong frame type (expected 0x%02x, got 0x%02x)\n",
               trial, HTTP2_FRAME_GOAWAY, frame.type);
        return PBT_FAIL;
    }
    
    /* GOAWAY must be on stream 0 */
    if (frame.stream_id != 0) {
        printf("  Trial %d: GOAWAY stream_id should be 0 (got %u)\n",
               trial, frame.stream_id);
        return PBT_FAIL;
    }
    
    /* Payload length must be 8 */
    if (frame.length != 8) {
        printf("  Trial %d: GOAWAY payload should be 8 bytes (got %u)\n",
               trial, frame.length);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/*============================================================================
 * Property: GOAWAY roundtrip - serialize then parse back
 *============================================================================*/

static pbt_result_t prop_goaway_roundtrip(int trial) {
    uint32_t last_stream_id = pbt_rand31();
    uint32_t error_code = (uint32_t)(pbt_rand64() % 14);
    
    uint8_t buf[64];
    ssize_t len = 0;
    
    int ret = capture_goaway(last_stream_id, error_code, buf, sizeof(buf), &len);
    if (ret != HTTP2_SUCCESS) {
        printf("  Trial %d: http2_send_goaway returned error\n", trial);
        return PBT_FAIL;
    }
    
    /* Parse the full frame back */
    http2_frame_t frame;
    int parse_ret = http2_frame_parse(buf, (size_t)len, &frame);
    if (parse_ret != HTTP2_SUCCESS) {
        printf("  Trial %d: Failed to parse GOAWAY frame (ret=%d)\n", trial, parse_ret);
        return PBT_FAIL;
    }
    
    /* Verify payload contents */
    uint32_t got_stream_id = read_uint32(frame.payload) & 0x7FFFFFFF;
    uint32_t got_error_code = read_uint32(frame.payload + 4);
    
    int pass = 1;
    if (got_stream_id != last_stream_id) {
        printf("  Trial %d: last_stream_id roundtrip failed (%u != %u)\n",
               trial, last_stream_id, got_stream_id);
        pass = 0;
    }
    if (got_error_code != error_code) {
        printf("  Trial %d: error_code roundtrip failed (0x%x != 0x%x)\n",
               trial, error_code, got_error_code);
        pass = 0;
    }
    
    http2_frame_free_payload(&frame);
    return pass ? PBT_PASS : PBT_FAIL;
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
    printf("HTTP/2 GOAWAY Frame Property Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 10: GOAWAY 帧内容正确性\n");
    printf("\n");
    printf("For any sent GOAWAY frame, it should contain the correct\n");
    printf("last processed stream ID and appropriate error code.\n");
    printf("\n");
    printf("**Validates: Requirements 8.3**\n");

    int total_failures = 0;

    pbt_seed((uint64_t)time(NULL));

    pbt_config_t config;

    config.name = "goaway_last_stream_id";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_goaway_last_stream_id);

    config.name = "goaway_error_code";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_goaway_error_code);

    config.name = "goaway_frame_metadata";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_goaway_frame_metadata);

    config.name = "goaway_roundtrip";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_goaway_roundtrip);

    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n",
           total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

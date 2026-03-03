/**
 * @file test_http2_ping_pbt.c
 * @brief Property-based tests for HTTP/2 PING response correctness
 * 
 * Feature: http2-support
 * Property 11: PING 响应正确性
 * 
 * For any received PING frame without ACK flag, the server should send
 * a PING response with ACK flag set and the exact same 8-byte payload.
 * 
 * **Validates: Requirements 8.4**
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

static void pbt_rand_bytes(uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        buf[i] = (uint8_t)(pbt_rand64() & 0xFF);
    }
}

/*============================================================================
 * Helper: send a PING ACK via socketpair and capture the raw frame
 *============================================================================*/

static int capture_ping_response(const uint8_t *ping_data, uint8_t *out_buf,
                                 size_t out_size, ssize_t *out_len) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        return -1;
    }
    
    /* Create connection on sv[0] (the writing end for send_ping) */
    http2_connection_t *conn = http2_connection_create(sv[0]);
    if (conn == NULL) {
        close(sv[0]);
        close(sv[1]);
        return -1;
    }
    
    /* Send PING ACK response */
    int ret = http2_send_ping(conn, ping_data, 1);
    
    shutdown(sv[0], SHUT_WR);
    
    /* Read the sent frame from the other end */
    *out_len = read(sv[1], out_buf, out_size);
    
    http2_connection_destroy(conn);
    close(sv[0]);
    close(sv[1]);
    
    return ret;
}

/*============================================================================
 * Property: PING ACK has ACK flag set
 *============================================================================*/

static pbt_result_t prop_ping_ack_has_flag(int trial) {
    uint8_t ping_data[HTTP2_PING_PAYLOAD_SIZE];
    pbt_rand_bytes(ping_data, HTTP2_PING_PAYLOAD_SIZE);
    
    uint8_t buf[64];
    ssize_t len = 0;
    
    int ret = capture_ping_response(ping_data, buf, sizeof(buf), &len);
    if (ret != HTTP2_SUCCESS) {
        printf("  Trial %d: http2_send_ping returned error\n", trial);
        return PBT_FAIL;
    }
    
    if (len < HTTP2_FRAME_HEADER_SIZE + HTTP2_PING_PAYLOAD_SIZE) {
        printf("  Trial %d: Response too short (%zd bytes)\n", trial, len);
        return PBT_FAIL;
    }
    
    /* Parse the frame header */
    http2_frame_t frame;
    if (http2_frame_parse_header(buf, &frame) != HTTP2_SUCCESS) {
        printf("  Trial %d: Failed to parse response frame header\n", trial);
        return PBT_FAIL;
    }
    
    /* Check ACK flag is set */
    if (!(frame.flags & HTTP2_FLAG_ACK)) {
        printf("  Trial %d: PING response missing ACK flag (flags=0x%02x)\n",
               trial, frame.flags);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/*============================================================================
 * Property: PING ACK payload matches original
 *============================================================================*/

static pbt_result_t prop_ping_ack_payload_matches(int trial) {
    uint8_t ping_data[HTTP2_PING_PAYLOAD_SIZE];
    pbt_rand_bytes(ping_data, HTTP2_PING_PAYLOAD_SIZE);
    
    uint8_t buf[64];
    ssize_t len = 0;
    
    int ret = capture_ping_response(ping_data, buf, sizeof(buf), &len);
    if (ret != HTTP2_SUCCESS) {
        printf("  Trial %d: http2_send_ping returned error\n", trial);
        return PBT_FAIL;
    }
    
    if (len < HTTP2_FRAME_HEADER_SIZE + HTTP2_PING_PAYLOAD_SIZE) {
        printf("  Trial %d: Response too short (%zd bytes)\n", trial, len);
        return PBT_FAIL;
    }
    
    /* Compare payload (starts after 9-byte header) */
    const uint8_t *response_payload = buf + HTTP2_FRAME_HEADER_SIZE;
    if (memcmp(response_payload, ping_data, HTTP2_PING_PAYLOAD_SIZE) != 0) {
        printf("  Trial %d: PING response payload doesn't match\n", trial);
        printf("  Expected: ");
        for (int i = 0; i < HTTP2_PING_PAYLOAD_SIZE; i++)
            printf("%02x ", ping_data[i]);
        printf("\n  Got:      ");
        for (int i = 0; i < HTTP2_PING_PAYLOAD_SIZE; i++)
            printf("%02x ", response_payload[i]);
        printf("\n");
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/*============================================================================
 * Property: PING frame type is correct
 *============================================================================*/

static pbt_result_t prop_ping_frame_type(int trial) {
    uint8_t ping_data[HTTP2_PING_PAYLOAD_SIZE];
    pbt_rand_bytes(ping_data, HTTP2_PING_PAYLOAD_SIZE);
    
    uint8_t buf[64];
    ssize_t len = 0;
    
    int ret = capture_ping_response(ping_data, buf, sizeof(buf), &len);
    if (ret != HTTP2_SUCCESS) {
        printf("  Trial %d: http2_send_ping returned error\n", trial);
        return PBT_FAIL;
    }
    
    http2_frame_t frame;
    if (http2_frame_parse_header(buf, &frame) != HTTP2_SUCCESS) {
        printf("  Trial %d: Failed to parse frame header\n", trial);
        return PBT_FAIL;
    }
    
    if (frame.type != HTTP2_FRAME_PING) {
        printf("  Trial %d: Wrong frame type (expected 0x%02x, got 0x%02x)\n",
               trial, HTTP2_FRAME_PING, frame.type);
        return PBT_FAIL;
    }
    
    if (frame.stream_id != 0) {
        printf("  Trial %d: PING stream_id should be 0 (got %u)\n",
               trial, frame.stream_id);
        return PBT_FAIL;
    }
    
    if (frame.length != HTTP2_PING_PAYLOAD_SIZE) {
        printf("  Trial %d: PING payload length should be %d (got %u)\n",
               trial, HTTP2_PING_PAYLOAD_SIZE, frame.length);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/*============================================================================
 * Property: Non-ACK PING has no ACK flag
 *============================================================================*/

static pbt_result_t prop_ping_no_ack_flag(int trial) {
    uint8_t ping_data[HTTP2_PING_PAYLOAD_SIZE];
    pbt_rand_bytes(ping_data, HTTP2_PING_PAYLOAD_SIZE);
    
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        printf("  Trial %d: socketpair failed\n", trial);
        return PBT_ERROR;
    }
    
    http2_connection_t *conn = http2_connection_create(sv[0]);
    if (conn == NULL) {
        close(sv[0]);
        close(sv[1]);
        return PBT_ERROR;
    }
    
    /* Send non-ACK PING */
    int ret = http2_send_ping(conn, ping_data, 0);
    shutdown(sv[0], SHUT_WR);
    
    uint8_t buf[64];
    ssize_t len = read(sv[1], buf, sizeof(buf));
    
    http2_connection_destroy(conn);
    close(sv[0]);
    close(sv[1]);
    
    if (ret != HTTP2_SUCCESS || len < HTTP2_FRAME_HEADER_SIZE) {
        printf("  Trial %d: send failed or response too short\n", trial);
        return PBT_FAIL;
    }
    
    http2_frame_t frame;
    http2_frame_parse_header(buf, &frame);
    
    if (frame.flags & HTTP2_FLAG_ACK) {
        printf("  Trial %d: Non-ACK PING has ACK flag set\n", trial);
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
    printf("HTTP/2 PING Response Property Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 11: PING 响应正确性\n");
    printf("\n");
    printf("For any received PING frame without ACK flag, the server\n");
    printf("should send a PING response with ACK flag and identical\n");
    printf("8-byte payload.\n");
    printf("\n");
    printf("**Validates: Requirements 8.4**\n");

    int total_failures = 0;

    pbt_seed((uint64_t)time(NULL));

    pbt_config_t config;

    config.name = "ping_ack_has_flag";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_ping_ack_has_flag);

    config.name = "ping_ack_payload_matches";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_ping_ack_payload_matches);

    config.name = "ping_frame_type_and_stream_id";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_ping_frame_type);

    config.name = "ping_no_ack_flag_when_not_ack";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_ping_no_ack_flag);

    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n",
           total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");

    return total_failures > 0 ? 1 : 0;
}

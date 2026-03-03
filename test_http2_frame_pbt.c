/**
 * @file test_http2_frame_pbt.c
 * @brief Property-based tests for HTTP/2 frame parsing and serialization
 * 
 * Feature: http2-support
 * Property 1: 帧解析序列化往返一致性
 * 
 * For any valid HTTP/2 frame object, serializing it to binary format and then
 * parsing it should produce an equivalent frame object (length, type, flags,
 * stream ID, and payload are all identical).
 * 
 * **Validates: Requirements 2.1, 2.2, 2.6, 2.7**
 * 
 * This file implements property-based testing using a minimal PBT framework
 * compatible with the theft library interface patterns.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "http2_frame.h"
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

static uint8_t pbt_rand8(void) {
    return (uint8_t)(pbt_rand64() & 0xFF);
}

/* Generate random bytes */
static void pbt_rand_bytes(uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        buf[i] = pbt_rand8();
    }
}

/*============================================================================
 * Frame Generator
 * 
 * Generates random valid HTTP/2 frames for property testing.
 * Constraints:
 * - length: 0 to HTTP2_DEFAULT_MAX_FRAME_SIZE (16384)
 * - type: 0x00 to 0x09 (known types) or random (unknown types)
 * - flags: any 8-bit value
 * - stream_id: 0 to 0x7FFFFFFF (31-bit)
 * - payload: random bytes of specified length
 *============================================================================*/

typedef struct {
    http2_frame_t frame;
    uint8_t *payload_buf;  /* Owned buffer for payload */
} generated_frame_t;

static void free_generated_frame(generated_frame_t *gf) {
    if (gf && gf->payload_buf) {
        free(gf->payload_buf);
        gf->payload_buf = NULL;
        gf->frame.payload = NULL;
    }
}

/**
 * Generate a random valid HTTP/2 frame
 * 
 * Strategy:
 * - 80% chance: small payload (0-100 bytes) for faster testing
 * - 15% chance: medium payload (100-1000 bytes)
 * - 5% chance: large payload (1000-16384 bytes)
 * 
 * - 90% chance: known frame type (0x00-0x09)
 * - 10% chance: unknown frame type (for extensibility testing)
 */
static int generate_random_frame(generated_frame_t *gf) {
    if (!gf) return -1;
    
    memset(gf, 0, sizeof(*gf));
    
    /* Generate payload length with weighted distribution */
    uint32_t len_choice = pbt_rand32() % 100;
    uint32_t max_len;
    
    if (len_choice < 80) {
        max_len = 100;  /* Small payload */
    } else if (len_choice < 95) {
        max_len = 1000;  /* Medium payload */
    } else {
        max_len = HTTP2_DEFAULT_MAX_FRAME_SIZE;  /* Large payload */
    }
    
    gf->frame.length = pbt_rand32() % (max_len + 1);
    
    /* Generate frame type */
    uint32_t type_choice = pbt_rand32() % 100;
    if (type_choice < 90) {
        /* Known frame type */
        gf->frame.type = pbt_rand32() % 10;  /* 0x00 to 0x09 */
    } else {
        /* Unknown frame type (for extensibility) */
        gf->frame.type = 10 + (pbt_rand32() % 246);  /* 0x0A to 0xFF */
    }
    
    /* Generate random flags */
    gf->frame.flags = pbt_rand8();
    
    /* Generate stream ID (31-bit) */
    gf->frame.stream_id = pbt_rand32() & 0x7FFFFFFF;
    
    /* Allocate and fill payload */
    if (gf->frame.length > 0) {
        gf->payload_buf = (uint8_t *)malloc(gf->frame.length);
        if (!gf->payload_buf) {
            return -1;
        }
        pbt_rand_bytes(gf->payload_buf, gf->frame.length);
        gf->frame.payload = gf->payload_buf;
    } else {
        gf->payload_buf = NULL;
        gf->frame.payload = NULL;
    }
    
    return 0;
}

/**
 * Print frame details for debugging failed tests
 */
static void print_frame(const char *label, const http2_frame_t *frame) {
    printf("  %s:\n", label);
    printf("    length: %u\n", frame->length);
    printf("    type: 0x%02X\n", frame->type);
    printf("    flags: 0x%02X\n", frame->flags);
    printf("    stream_id: %u\n", frame->stream_id);
    if (frame->payload && frame->length > 0) {
        printf("    payload (first 16 bytes): ");
        size_t print_len = frame->length < 16 ? frame->length : 16;
        for (size_t i = 0; i < print_len; i++) {
            printf("%02X ", frame->payload[i]);
        }
        if (frame->length > 16) {
            printf("...");
        }
        printf("\n");
    }
}

/*============================================================================
 * Property 1: Frame Roundtrip Consistency
 * 
 * For any valid HTTP/2 frame object, serializing it to binary format and then
 * parsing it should produce an equivalent frame object.
 * 
 * **Validates: Requirements 2.1, 2.2, 2.6, 2.7**
 *============================================================================*/

/**
 * Compare two frames for equality
 * 
 * Returns 0 if equal, non-zero if different
 */
static int frames_equal(const http2_frame_t *a, const http2_frame_t *b) {
    if (a->length != b->length) return 1;
    if (a->type != b->type) return 2;
    if (a->flags != b->flags) return 3;
    if (a->stream_id != b->stream_id) return 4;
    
    /* Compare payloads */
    if (a->length > 0) {
        if (!a->payload || !b->payload) return 5;
        if (memcmp(a->payload, b->payload, a->length) != 0) return 6;
    }
    
    return 0;
}

/**
 * Property test: Frame roundtrip consistency
 * 
 * For any valid HTTP/2 frame:
 * 1. Serialize the frame to binary
 * 2. Parse the binary back to a frame
 * 3. The parsed frame should equal the original
 */
static pbt_result_t prop_frame_roundtrip(generated_frame_t *gf, int trial) {
    http2_frame_t *original = &gf->frame;
    
    /* Calculate buffer size needed */
    size_t buf_size = http2_frame_size(original);
    if (buf_size == 0) {
        printf("  Trial %d: http2_frame_size returned 0\n", trial);
        return PBT_ERROR;
    }
    
    /* Allocate serialization buffer */
    uint8_t *buf = (uint8_t *)malloc(buf_size);
    if (!buf) {
        printf("  Trial %d: Failed to allocate buffer\n", trial);
        return PBT_ERROR;
    }
    
    /* Step 1: Serialize the frame */
    int serialize_result = http2_frame_serialize(original, buf, buf_size);
    if (serialize_result < 0 || (size_t)serialize_result != buf_size) {
        printf("  Trial %d: Serialization failed (result=%d, expected=%zu)\n", 
               trial, serialize_result, buf_size);
        print_frame("Original", original);
        free(buf);
        return PBT_FAIL;
    }
    
    /* Step 2: Parse the serialized data */
    http2_frame_t parsed;
    memset(&parsed, 0, sizeof(parsed));
    
    int parse_result = http2_frame_parse(buf, buf_size, &parsed);
    if (parse_result != HTTP2_SUCCESS) {
        printf("  Trial %d: Parsing failed (result=%d)\n", trial, parse_result);
        print_frame("Original", original);
        free(buf);
        return PBT_FAIL;
    }
    
    /* Step 3: Compare original and parsed frames */
    int cmp_result = frames_equal(original, &parsed);
    if (cmp_result != 0) {
        printf("  Trial %d: Frames not equal (diff code=%d)\n", trial, cmp_result);
        print_frame("Original", original);
        print_frame("Parsed", &parsed);
        http2_frame_free_payload(&parsed);
        free(buf);
        return PBT_FAIL;
    }
    
    /* Cleanup */
    http2_frame_free_payload(&parsed);
    free(buf);
    
    return PBT_PASS;
}

/*============================================================================
 * Test Runner
 *============================================================================*/

/**
 * Run property test with multiple trials
 */
static int run_property_test(pbt_config_t *config) {
    printf("\n=== Property Test: %s ===\n", config->name);
    printf("Trials: %d, Seed: %llu\n\n", config->trials, 
           (unsigned long long)config->seed);
    
    pbt_seed(config->seed);
    
    config->passed = 0;
    config->failed = 0;
    config->skipped = 0;
    
    for (int i = 0; i < config->trials; i++) {
        generated_frame_t gf;
        
        /* Generate random frame */
        if (generate_random_frame(&gf) != 0) {
            printf("  Trial %d: Failed to generate frame\n", i + 1);
            config->failed++;
            continue;
        }
        
        /* Run property test */
        pbt_result_t result = prop_frame_roundtrip(&gf, i + 1);
        
        switch (result) {
            case PBT_PASS:
                config->passed++;
                break;
            case PBT_FAIL:
                config->failed++;
                /* Print failing example */
                printf("\n  FAILING EXAMPLE (Trial %d):\n", i + 1);
                print_frame("Generated Frame", &gf.frame);
                printf("\n");
                break;
            case PBT_SKIP:
                config->skipped++;
                break;
            case PBT_ERROR:
                config->failed++;
                break;
        }
        
        free_generated_frame(&gf);
        
        /* Stop on first failure for easier debugging */
        if (result == PBT_FAIL) {
            printf("  Stopping after first failure.\n");
            break;
        }
    }
    
    /* Print summary */
    printf("\n--- Results ---\n");
    printf("Passed:  %d\n", config->passed);
    printf("Failed:  %d\n", config->failed);
    printf("Skipped: %d\n", config->skipped);
    
    return config->failed > 0 ? 1 : 0;
}

/*============================================================================
 * Additional Property Tests for Edge Cases
 *============================================================================*/

/**
 * Property test: Zero-length frames roundtrip correctly
 */
static int test_zero_length_frames(void) {
    printf("\n=== Edge Case: Zero-Length Frames ===\n");
    
    int failures = 0;
    
    /* Test all known frame types with zero payload */
    for (uint8_t type = 0; type <= 9; type++) {
        http2_frame_t original = {
            .length = 0,
            .type = type,
            .flags = 0,
            .stream_id = (type == HTTP2_FRAME_SETTINGS || 
                         type == HTTP2_FRAME_PING || 
                         type == HTTP2_FRAME_GOAWAY) ? 0 : 1,
            .payload = NULL
        };
        
        uint8_t buf[9];
        int ser_result = http2_frame_serialize(&original, buf, sizeof(buf));
        if (ser_result != 9) {
            printf("  Type 0x%02X: Serialization failed\n", type);
            failures++;
            continue;
        }
        
        http2_frame_t parsed;
        int parse_result = http2_frame_parse(buf, sizeof(buf), &parsed);
        if (parse_result != HTTP2_SUCCESS) {
            printf("  Type 0x%02X: Parsing failed\n", type);
            failures++;
            continue;
        }
        
        if (frames_equal(&original, &parsed) != 0) {
            printf("  Type 0x%02X: Roundtrip mismatch\n", type);
            failures++;
        }
        
        http2_frame_free_payload(&parsed);
    }
    
    printf("Zero-length frame tests: %s\n", failures == 0 ? "PASSED" : "FAILED");
    return failures;
}

/**
 * Property test: Maximum stream ID roundtrips correctly
 */
static int test_max_stream_id(void) {
    printf("\n=== Edge Case: Maximum Stream ID ===\n");
    
    http2_frame_t original = {
        .length = 0,
        .type = HTTP2_FRAME_DATA,
        .flags = 0,
        .stream_id = 0x7FFFFFFF,  /* Max 31-bit value */
        .payload = NULL
    };
    
    uint8_t buf[9];
    int ser_result = http2_frame_serialize(&original, buf, sizeof(buf));
    if (ser_result != 9) {
        printf("  Serialization failed\n");
        return 1;
    }
    
    http2_frame_t parsed;
    int parse_result = http2_frame_parse(buf, sizeof(buf), &parsed);
    if (parse_result != HTTP2_SUCCESS) {
        printf("  Parsing failed\n");
        return 1;
    }
    
    if (parsed.stream_id != 0x7FFFFFFF) {
        printf("  Stream ID mismatch: expected 0x7FFFFFFF, got 0x%08X\n", 
               parsed.stream_id);
        return 1;
    }
    
    printf("Max stream ID test: PASSED\n");
    return 0;
}

/**
 * Property test: All flag combinations roundtrip correctly
 */
static int test_all_flags(void) {
    printf("\n=== Edge Case: All Flag Values ===\n");
    
    int failures = 0;
    
    /* Test a sample of flag values */
    uint8_t test_flags[] = {0x00, 0x01, 0x04, 0x05, 0x08, 0x20, 0x25, 0xFF};
    
    for (size_t i = 0; i < sizeof(test_flags); i++) {
        http2_frame_t original = {
            .length = 0,
            .type = HTTP2_FRAME_HEADERS,
            .flags = test_flags[i],
            .stream_id = 1,
            .payload = NULL
        };
        
        uint8_t buf[9];
        int ser_result = http2_frame_serialize(&original, buf, sizeof(buf));
        if (ser_result != 9) {
            printf("  Flags 0x%02X: Serialization failed\n", test_flags[i]);
            failures++;
            continue;
        }
        
        http2_frame_t parsed;
        int parse_result = http2_frame_parse(buf, sizeof(buf), &parsed);
        if (parse_result != HTTP2_SUCCESS) {
            printf("  Flags 0x%02X: Parsing failed\n", test_flags[i]);
            failures++;
            continue;
        }
        
        if (parsed.flags != test_flags[i]) {
            printf("  Flags 0x%02X: Mismatch (got 0x%02X)\n", 
                   test_flags[i], parsed.flags);
            failures++;
        }
        
        http2_frame_free_payload(&parsed);
    }
    
    printf("All flags test: %s\n", failures == 0 ? "PASSED" : "FAILED");
    return failures;
}

/**
 * Property test: Maximum payload size roundtrips correctly
 */
static int test_max_payload_size(void) {
    printf("\n=== Edge Case: Maximum Payload Size ===\n");
    
    /* Allocate max size payload */
    uint8_t *payload = (uint8_t *)malloc(HTTP2_DEFAULT_MAX_FRAME_SIZE);
    if (!payload) {
        printf("  Failed to allocate payload\n");
        return 1;
    }
    
    /* Fill with pattern */
    for (size_t i = 0; i < HTTP2_DEFAULT_MAX_FRAME_SIZE; i++) {
        payload[i] = (uint8_t)(i & 0xFF);
    }
    
    http2_frame_t original = {
        .length = HTTP2_DEFAULT_MAX_FRAME_SIZE,
        .type = HTTP2_FRAME_DATA,
        .flags = HTTP2_FLAG_END_STREAM,
        .stream_id = 1,
        .payload = payload
    };
    
    size_t buf_size = HTTP2_FRAME_HEADER_SIZE + HTTP2_DEFAULT_MAX_FRAME_SIZE;
    uint8_t *buf = (uint8_t *)malloc(buf_size);
    if (!buf) {
        printf("  Failed to allocate buffer\n");
        free(payload);
        return 1;
    }
    
    int ser_result = http2_frame_serialize(&original, buf, buf_size);
    if (ser_result != (int)buf_size) {
        printf("  Serialization failed (result=%d, expected=%zu)\n", 
               ser_result, buf_size);
        free(payload);
        free(buf);
        return 1;
    }
    
    http2_frame_t parsed;
    int parse_result = http2_frame_parse(buf, buf_size, &parsed);
    if (parse_result != HTTP2_SUCCESS) {
        printf("  Parsing failed\n");
        free(payload);
        free(buf);
        return 1;
    }
    
    int cmp_result = frames_equal(&original, &parsed);
    if (cmp_result != 0) {
        printf("  Roundtrip mismatch (diff code=%d)\n", cmp_result);
        http2_frame_free_payload(&parsed);
        free(payload);
        free(buf);
        return 1;
    }
    
    http2_frame_free_payload(&parsed);
    free(payload);
    free(buf);
    
    printf("Max payload size test: PASSED\n");
    return 0;
}

/*============================================================================
 * Main
 *============================================================================*/

int main(void) {
    printf("========================================\n");
    printf("HTTP/2 Frame Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 1: 帧解析序列化往返一致性\n");
    printf("\n");
    printf("For any valid HTTP/2 frame object, serializing it to binary\n");
    printf("format and then parsing it should produce an equivalent frame\n");
    printf("object (length, type, flags, stream ID, and payload are all\n");
    printf("identical).\n");
    printf("\n");
    printf("**Validates: Requirements 2.1, 2.2, 2.6, 2.7**\n");
    
    int total_failures = 0;
    
    /* Run main property test */
    pbt_config_t config = {
        .name = "frame_roundtrip",
        .trials = PBT_TRIALS,
        .seed = (uint64_t)time(NULL),
        .passed = 0,
        .failed = 0,
        .skipped = 0
    };
    
    total_failures += run_property_test(&config);
    
    /* Run edge case tests */
    total_failures += test_zero_length_frames();
    total_failures += test_max_stream_id();
    total_failures += test_all_flags();
    total_failures += test_max_payload_size();
    
    /* Final summary */
    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");
    
    return total_failures > 0 ? 1 : 0;
}

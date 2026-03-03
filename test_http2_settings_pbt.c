/**
 * @file test_http2_settings_pbt.c
 * @brief Property-based tests for HTTP/2 SETTINGS parameter validation
 * 
 * Feature: http2-support
 * Property 9: SETTINGS 参数验证
 * 
 * For any SETTINGS frame payload, the parsed parameter values should be
 * within the valid ranges defined by RFC 7540:
 * - INITIAL_WINDOW_SIZE <= 2^31-1
 * - MAX_FRAME_SIZE in [16384, 16777215]
 * - ENABLE_PUSH must be 0 or 1
 * 
 * Values outside these ranges should return the appropriate error codes.
 * 
 * **Validates: Requirements 7.2**
 * 
 * This file implements property-based testing using a minimal PBT framework
 * compatible with the theft library interface patterns.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "http2_settings.h"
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
 * Settings Generator
 * 
 * Generates random HTTP/2 SETTINGS values for property testing.
 * Strategy:
 * - Generate both valid and invalid values to test validation
 * - Focus on boundary conditions
 *============================================================================*/

typedef struct {
    http2_settings_t settings;
    int expect_valid;           /* 1 if settings should pass validation */
    int expected_error;         /* Expected error code if invalid */
} generated_settings_t;

/**
 * Generate random valid settings
 */
static void generate_valid_settings(http2_settings_t *settings) {
    /* header_table_size: any uint32_t is valid */
    settings->header_table_size = pbt_rand32();
    
    /* enable_push: must be 0 or 1 */
    settings->enable_push = pbt_rand32() % 2;
    
    /* max_concurrent_streams: any uint32_t is valid */
    settings->max_concurrent_streams = pbt_rand32();
    
    /* initial_window_size: must be <= 2^31-1 */
    settings->initial_window_size = pbt_rand32() & HTTP2_MAX_WINDOW_SIZE;
    
    /* max_frame_size: must be in [16384, 16777215] */
    uint32_t range = HTTP2_MAX_MAX_FRAME_SIZE - HTTP2_MIN_MAX_FRAME_SIZE + 1;
    settings->max_frame_size = HTTP2_MIN_MAX_FRAME_SIZE + (pbt_rand32() % range);
    
    /* max_header_list_size: any uint32_t is valid */
    settings->max_header_list_size = pbt_rand32();
}

/**
 * Generate settings with invalid ENABLE_PUSH
 */
static void generate_invalid_enable_push(http2_settings_t *settings) {
    generate_valid_settings(settings);
    /* ENABLE_PUSH must be 0 or 1, so 2+ is invalid */
    settings->enable_push = 2 + (pbt_rand32() % 254);
}

/**
 * Generate settings with invalid INITIAL_WINDOW_SIZE
 */
static void generate_invalid_window_size(http2_settings_t *settings) {
    generate_valid_settings(settings);
    /* Must be > 2^31-1 to be invalid */
    settings->initial_window_size = 0x80000000 + (pbt_rand32() % 0x80000000);
}

/**
 * Generate settings with MAX_FRAME_SIZE below minimum
 */
static void generate_frame_size_below_min(http2_settings_t *settings) {
    generate_valid_settings(settings);
    /* Must be < 16384 to be invalid */
    settings->max_frame_size = pbt_rand32() % HTTP2_MIN_MAX_FRAME_SIZE;
}

/**
 * Generate settings with MAX_FRAME_SIZE above maximum
 */
static void generate_frame_size_above_max(http2_settings_t *settings) {
    generate_valid_settings(settings);
    /* Must be > 16777215 to be invalid */
    settings->max_frame_size = HTTP2_MAX_MAX_FRAME_SIZE + 1 + (pbt_rand32() % 1000);
}

/**
 * Print settings for debugging
 */
static void print_settings(const char *label, const http2_settings_t *settings) {
    printf("  %s:\n", label);
    printf("    header_table_size: %u\n", settings->header_table_size);
    printf("    enable_push: %u\n", settings->enable_push);
    printf("    max_concurrent_streams: %u\n", settings->max_concurrent_streams);
    printf("    initial_window_size: %u (0x%08X)\n", 
           settings->initial_window_size, settings->initial_window_size);
    printf("    max_frame_size: %u\n", settings->max_frame_size);
    printf("    max_header_list_size: %u\n", settings->max_header_list_size);
}

/*============================================================================
 * Property 9: SETTINGS Parameter Validation
 * 
 * For any SETTINGS parameters:
 * - Valid parameters should pass validation (return 0)
 * - Invalid ENABLE_PUSH (>1) should return PROTOCOL_ERROR
 * - Invalid INITIAL_WINDOW_SIZE (>2^31-1) should return FLOW_CONTROL_ERROR
 * - Invalid MAX_FRAME_SIZE should return PROTOCOL_ERROR
 * 
 * **Validates: Requirements 7.2**
 *============================================================================*/

/**
 * Property test: Valid settings pass validation
 */
static pbt_result_t prop_valid_settings_pass(int trial) {
    http2_settings_t settings;
    generate_valid_settings(&settings);
    
    int result = http2_settings_validate(&settings);
    
    if (result != 0) {
        printf("  Trial %d: Valid settings failed validation (error=%d)\n", 
               trial, result);
        print_settings("Settings", &settings);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/**
 * Property test: Invalid ENABLE_PUSH returns PROTOCOL_ERROR
 */
static pbt_result_t prop_invalid_enable_push(int trial) {
    http2_settings_t settings;
    generate_invalid_enable_push(&settings);
    
    int result = http2_settings_validate(&settings);
    
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("  Trial %d: Invalid ENABLE_PUSH=%u should return PROTOCOL_ERROR (%d), got %d\n",
               trial, settings.enable_push, HTTP2_PROTOCOL_ERROR, result);
        print_settings("Settings", &settings);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/**
 * Property test: Invalid INITIAL_WINDOW_SIZE returns FLOW_CONTROL_ERROR
 */
static pbt_result_t prop_invalid_window_size(int trial) {
    http2_settings_t settings;
    generate_invalid_window_size(&settings);
    
    int result = http2_settings_validate(&settings);
    
    if (result != HTTP2_FLOW_CONTROL_ERROR) {
        printf("  Trial %d: Invalid INITIAL_WINDOW_SIZE=0x%08X should return FLOW_CONTROL_ERROR (%d), got %d\n",
               trial, settings.initial_window_size, HTTP2_FLOW_CONTROL_ERROR, result);
        print_settings("Settings", &settings);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/**
 * Property test: MAX_FRAME_SIZE below minimum returns PROTOCOL_ERROR
 */
static pbt_result_t prop_frame_size_below_min(int trial) {
    http2_settings_t settings;
    generate_frame_size_below_min(&settings);
    
    int result = http2_settings_validate(&settings);
    
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("  Trial %d: MAX_FRAME_SIZE=%u (below min) should return PROTOCOL_ERROR (%d), got %d\n",
               trial, settings.max_frame_size, HTTP2_PROTOCOL_ERROR, result);
        print_settings("Settings", &settings);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/**
 * Property test: MAX_FRAME_SIZE above maximum returns PROTOCOL_ERROR
 */
static pbt_result_t prop_frame_size_above_max(int trial) {
    http2_settings_t settings;
    generate_frame_size_above_max(&settings);
    
    int result = http2_settings_validate(&settings);
    
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("  Trial %d: MAX_FRAME_SIZE=%u (above max) should return PROTOCOL_ERROR (%d), got %d\n",
               trial, settings.max_frame_size, HTTP2_PROTOCOL_ERROR, result);
        print_settings("Settings", &settings);
        return PBT_FAIL;
    }
    
    return PBT_PASS;
}

/*============================================================================
 * Property: Serialize-Parse Roundtrip Preserves Values
 * 
 * For any valid settings, serializing and then parsing should produce
 * identical settings values.
 *============================================================================*/

static pbt_result_t prop_serialize_parse_roundtrip(int trial) {
    http2_settings_t original;
    generate_valid_settings(&original);
    
    /* Serialize */
    uint8_t buf[64];
    size_t out_len = 0;
    
    int ser_result = http2_settings_serialize(&original, buf, sizeof(buf), &out_len);
    if (ser_result != 0) {
        printf("  Trial %d: Serialization failed\n", trial);
        print_settings("Original", &original);
        return PBT_FAIL;
    }
    
    /* Parse */
    http2_settings_t parsed;
    http2_settings_init_defaults(&parsed);
    
    int parse_result = http2_settings_parse(buf, out_len, &parsed);
    if (parse_result != 0) {
        printf("  Trial %d: Parsing failed\n", trial);
        print_settings("Original", &original);
        return PBT_FAIL;
    }
    
    /* Compare */
    if (parsed.header_table_size != original.header_table_size ||
        parsed.enable_push != original.enable_push ||
        parsed.max_concurrent_streams != original.max_concurrent_streams ||
        parsed.initial_window_size != original.initial_window_size ||
        parsed.max_frame_size != original.max_frame_size ||
        parsed.max_header_list_size != original.max_header_list_size) {
        printf("  Trial %d: Roundtrip mismatch\n", trial);
        print_settings("Original", &original);
        print_settings("Parsed", &parsed);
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
 * Boundary Tests
 *============================================================================*/

static int test_boundary_values(void) {
    printf("\n=== Boundary Value Tests ===\n");
    
    int failures = 0;
    http2_settings_t settings;
    int result;
    
    /* Test INITIAL_WINDOW_SIZE at exactly 2^31-1 (valid) */
    http2_settings_init_defaults(&settings);
    settings.initial_window_size = HTTP2_MAX_WINDOW_SIZE;
    result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("  INITIAL_WINDOW_SIZE=2^31-1 should be valid, got error %d\n", result);
        failures++;
    } else {
        printf("  INITIAL_WINDOW_SIZE=2^31-1: PASSED\n");
    }
    
    /* Test INITIAL_WINDOW_SIZE at exactly 2^31 (invalid) */
    http2_settings_init_defaults(&settings);
    settings.initial_window_size = 0x80000000;
    result = http2_settings_validate(&settings);
    if (result != HTTP2_FLOW_CONTROL_ERROR) {
        printf("  INITIAL_WINDOW_SIZE=2^31 should return FLOW_CONTROL_ERROR, got %d\n", result);
        failures++;
    } else {
        printf("  INITIAL_WINDOW_SIZE=2^31: PASSED\n");
    }
    
    /* Test MAX_FRAME_SIZE at exactly 16384 (valid) */
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = HTTP2_MIN_MAX_FRAME_SIZE;
    result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("  MAX_FRAME_SIZE=16384 should be valid, got error %d\n", result);
        failures++;
    } else {
        printf("  MAX_FRAME_SIZE=16384: PASSED\n");
    }
    
    /* Test MAX_FRAME_SIZE at exactly 16383 (invalid) */
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = HTTP2_MIN_MAX_FRAME_SIZE - 1;
    result = http2_settings_validate(&settings);
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("  MAX_FRAME_SIZE=16383 should return PROTOCOL_ERROR, got %d\n", result);
        failures++;
    } else {
        printf("  MAX_FRAME_SIZE=16383: PASSED\n");
    }
    
    /* Test MAX_FRAME_SIZE at exactly 16777215 (valid) */
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = HTTP2_MAX_MAX_FRAME_SIZE;
    result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("  MAX_FRAME_SIZE=16777215 should be valid, got error %d\n", result);
        failures++;
    } else {
        printf("  MAX_FRAME_SIZE=16777215: PASSED\n");
    }
    
    /* Test MAX_FRAME_SIZE at exactly 16777216 (invalid) */
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = HTTP2_MAX_MAX_FRAME_SIZE + 1;
    result = http2_settings_validate(&settings);
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("  MAX_FRAME_SIZE=16777216 should return PROTOCOL_ERROR, got %d\n", result);
        failures++;
    } else {
        printf("  MAX_FRAME_SIZE=16777216: PASSED\n");
    }
    
    /* Test ENABLE_PUSH=0 (valid) */
    http2_settings_init_defaults(&settings);
    settings.enable_push = 0;
    result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("  ENABLE_PUSH=0 should be valid, got error %d\n", result);
        failures++;
    } else {
        printf("  ENABLE_PUSH=0: PASSED\n");
    }
    
    /* Test ENABLE_PUSH=1 (valid) */
    http2_settings_init_defaults(&settings);
    settings.enable_push = 1;
    result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("  ENABLE_PUSH=1 should be valid, got error %d\n", result);
        failures++;
    } else {
        printf("  ENABLE_PUSH=1: PASSED\n");
    }
    
    /* Test ENABLE_PUSH=2 (invalid) */
    http2_settings_init_defaults(&settings);
    settings.enable_push = 2;
    result = http2_settings_validate(&settings);
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("  ENABLE_PUSH=2 should return PROTOCOL_ERROR, got %d\n", result);
        failures++;
    } else {
        printf("  ENABLE_PUSH=2: PASSED\n");
    }
    
    printf("\nBoundary tests: %s\n", failures == 0 ? "ALL PASSED" : "SOME FAILED");
    return failures;
}

/*============================================================================
 * Main
 *============================================================================*/

int main(void) {
    printf("========================================\n");
    printf("HTTP/2 SETTINGS Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 9: SETTINGS 参数验证\n");
    printf("\n");
    printf("For any SETTINGS frame payload, the parsed parameter values\n");
    printf("should be within the valid ranges defined by RFC 7540:\n");
    printf("- INITIAL_WINDOW_SIZE <= 2^31-1\n");
    printf("- MAX_FRAME_SIZE in [16384, 16777215]\n");
    printf("- ENABLE_PUSH must be 0 or 1\n");
    printf("\n");
    printf("**Validates: Requirements 7.2**\n");
    
    int total_failures = 0;
    
    /* Seed the PRNG */
    pbt_seed((uint64_t)time(NULL));
    
    /* Run property tests */
    pbt_config_t config;
    
    config.name = "valid_settings_pass";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_valid_settings_pass);
    
    config.name = "invalid_enable_push_returns_protocol_error";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_invalid_enable_push);
    
    config.name = "invalid_window_size_returns_flow_control_error";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_invalid_window_size);
    
    config.name = "frame_size_below_min_returns_protocol_error";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_frame_size_below_min);
    
    config.name = "frame_size_above_max_returns_protocol_error";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_frame_size_above_max);
    
    config.name = "serialize_parse_roundtrip";
    config.trials = PBT_TRIALS;
    total_failures += run_property_test(&config, prop_serialize_parse_roundtrip);
    
    /* Run boundary tests */
    total_failures += test_boundary_values();
    
    /* Final summary */
    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");
    
    return total_failures > 0 ? 1 : 0;
}

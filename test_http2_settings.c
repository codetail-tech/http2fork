/**
 * @file test_http2_settings.c
 * @brief Unit tests for HTTP/2 SETTINGS module
 * 
 * Tests for http2_settings_init_defaults and related functions.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "http2_settings.h"

/*============================================================================
 * Test Utilities
 *============================================================================*/

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) do { \
    printf("  Testing %s... ", #name); \
    if (test_##name()) { \
        printf("PASSED\n"); \
        tests_passed++; \
    } else { \
        printf("FAILED\n"); \
    } \
    tests_run++; \
} while(0)

/*============================================================================
 * Test Cases for http2_settings_init_defaults
 *============================================================================*/

/**
 * Test: Default values are correctly initialized
 * Validates: Requirements 7.1
 */
static int test_init_defaults_values(void) {
    http2_settings_t settings;
    
    /* Initialize with garbage to ensure function sets all fields */
    memset(&settings, 0xFF, sizeof(settings));
    
    http2_settings_init_defaults(&settings);
    
    /* Verify RFC 7540 default values */
    if (settings.header_table_size != 4096) {
        printf("\n    Expected header_table_size=4096, got %u", settings.header_table_size);
        return 0;
    }
    
    if (settings.enable_push != 0) {
        printf("\n    Expected enable_push=0, got %u", settings.enable_push);
        return 0;
    }
    
    if (settings.max_concurrent_streams != 100) {
        printf("\n    Expected max_concurrent_streams=100, got %u", settings.max_concurrent_streams);
        return 0;
    }
    
    if (settings.initial_window_size != 65535) {
        printf("\n    Expected initial_window_size=65535, got %u", settings.initial_window_size);
        return 0;
    }
    
    if (settings.max_frame_size != 16384) {
        printf("\n    Expected max_frame_size=16384, got %u", settings.max_frame_size);
        return 0;
    }
    
    if (settings.max_header_list_size != 0xFFFFFFFF) {
        printf("\n    Expected max_header_list_size=0xFFFFFFFF, got %u", settings.max_header_list_size);
        return 0;
    }
    
    return 1;
}

/**
 * Test: NULL pointer handling
 */
static int test_init_defaults_null(void) {
    /* Should not crash with NULL pointer */
    http2_settings_init_defaults(NULL);
    return 1;
}

/**
 * Test: Default values match defined constants
 */
static int test_init_defaults_constants(void) {
    http2_settings_t settings;
    
    http2_settings_init_defaults(&settings);
    
    /* Verify values match the defined constants */
    if (settings.header_table_size != HTTP2_DEFAULT_HEADER_TABLE_SIZE) {
        printf("\n    header_table_size doesn't match HTTP2_DEFAULT_HEADER_TABLE_SIZE");
        return 0;
    }
    
    if (settings.enable_push != HTTP2_DEFAULT_ENABLE_PUSH) {
        printf("\n    enable_push doesn't match HTTP2_DEFAULT_ENABLE_PUSH");
        return 0;
    }
    
    if (settings.max_concurrent_streams != HTTP2_DEFAULT_MAX_CONCURRENT_STREAMS) {
        printf("\n    max_concurrent_streams doesn't match HTTP2_DEFAULT_MAX_CONCURRENT_STREAMS");
        return 0;
    }
    
    if (settings.initial_window_size != HTTP2_DEFAULT_INITIAL_WINDOW_SIZE) {
        printf("\n    initial_window_size doesn't match HTTP2_DEFAULT_INITIAL_WINDOW_SIZE");
        return 0;
    }
    
    if (settings.max_frame_size != HTTP2_DEFAULT_MAX_FRAME_SIZE) {
        printf("\n    max_frame_size doesn't match HTTP2_DEFAULT_MAX_FRAME_SIZE");
        return 0;
    }
    
    if (settings.max_header_list_size != HTTP2_DEFAULT_MAX_HEADER_LIST_SIZE) {
        printf("\n    max_header_list_size doesn't match HTTP2_DEFAULT_MAX_HEADER_LIST_SIZE");
        return 0;
    }
    
    return 1;
}

/**
 * Test: Multiple initializations work correctly
 */
static int test_init_defaults_multiple(void) {
    http2_settings_t settings1, settings2;
    
    http2_settings_init_defaults(&settings1);
    http2_settings_init_defaults(&settings2);
    
    /* Both should have identical values */
    if (memcmp(&settings1, &settings2, sizeof(http2_settings_t)) != 0) {
        printf("\n    Multiple initializations produced different results");
        return 0;
    }
    
    return 1;
}

/*============================================================================
 * Test Cases for http2_settings_parse
 *============================================================================*/

/**
 * Test: Parse empty payload
 * Validates: Requirements 7.2
 */
static int test_parse_empty_payload(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    /* Empty payload should succeed and not change settings */
    int result = http2_settings_parse(NULL, 0, &settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    /* Settings should remain at defaults */
    if (settings.header_table_size != HTTP2_DEFAULT_HEADER_TABLE_SIZE) {
        printf("\n    Settings changed unexpectedly");
        return 0;
    }
    
    return 1;
}

/**
 * Test: Parse single setting
 * Validates: Requirements 7.2
 */
static int test_parse_single_setting(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    /* SETTINGS_HEADER_TABLE_SIZE (0x01) = 8192 */
    uint8_t payload[] = {0x00, 0x01, 0x00, 0x00, 0x20, 0x00};
    
    int result = http2_settings_parse(payload, sizeof(payload), &settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    if (settings.header_table_size != 8192) {
        printf("\n    Expected header_table_size=8192, got %u", settings.header_table_size);
        return 0;
    }
    
    return 1;
}

/**
 * Test: Parse multiple settings
 * Validates: Requirements 7.2
 */
static int test_parse_multiple_settings(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    /* Multiple settings:
     * SETTINGS_HEADER_TABLE_SIZE (0x01) = 8192
     * SETTINGS_MAX_CONCURRENT_STREAMS (0x03) = 200
     * SETTINGS_INITIAL_WINDOW_SIZE (0x04) = 131072
     */
    uint8_t payload[] = {
        0x00, 0x01, 0x00, 0x00, 0x20, 0x00,  /* HEADER_TABLE_SIZE = 8192 */
        0x00, 0x03, 0x00, 0x00, 0x00, 0xC8,  /* MAX_CONCURRENT_STREAMS = 200 */
        0x00, 0x04, 0x00, 0x02, 0x00, 0x00   /* INITIAL_WINDOW_SIZE = 131072 */
    };
    
    int result = http2_settings_parse(payload, sizeof(payload), &settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    if (settings.header_table_size != 8192) {
        printf("\n    Expected header_table_size=8192, got %u", settings.header_table_size);
        return 0;
    }
    
    if (settings.max_concurrent_streams != 200) {
        printf("\n    Expected max_concurrent_streams=200, got %u", settings.max_concurrent_streams);
        return 0;
    }
    
    if (settings.initial_window_size != 131072) {
        printf("\n    Expected initial_window_size=131072, got %u", settings.initial_window_size);
        return 0;
    }
    
    return 1;
}

/**
 * Test: Parse all known settings
 * Validates: Requirements 7.2
 */
static int test_parse_all_settings(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    /* All 6 settings */
    uint8_t payload[] = {
        0x00, 0x01, 0x00, 0x00, 0x10, 0x00,  /* HEADER_TABLE_SIZE = 4096 */
        0x00, 0x02, 0x00, 0x00, 0x00, 0x01,  /* ENABLE_PUSH = 1 */
        0x00, 0x03, 0x00, 0x00, 0x00, 0x64,  /* MAX_CONCURRENT_STREAMS = 100 */
        0x00, 0x04, 0x00, 0x01, 0x00, 0x00,  /* INITIAL_WINDOW_SIZE = 65536 */
        0x00, 0x05, 0x00, 0x00, 0x40, 0x00,  /* MAX_FRAME_SIZE = 16384 */
        0x00, 0x06, 0x00, 0x00, 0x80, 0x00   /* MAX_HEADER_LIST_SIZE = 32768 */
    };
    
    int result = http2_settings_parse(payload, sizeof(payload), &settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    if (settings.header_table_size != 4096) return 0;
    if (settings.enable_push != 1) return 0;
    if (settings.max_concurrent_streams != 100) return 0;
    if (settings.initial_window_size != 65536) return 0;
    if (settings.max_frame_size != 16384) return 0;
    if (settings.max_header_list_size != 32768) return 0;
    
    return 1;
}

/**
 * Test: Unknown settings are ignored
 * Validates: RFC 7540 Section 6.5.2
 */
static int test_parse_unknown_settings(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    /* Unknown setting ID 0x07 with value 12345 */
    uint8_t payload[] = {0x00, 0x07, 0x00, 0x00, 0x30, 0x39};
    
    int result = http2_settings_parse(payload, sizeof(payload), &settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    /* Settings should remain at defaults */
    if (settings.header_table_size != HTTP2_DEFAULT_HEADER_TABLE_SIZE) {
        printf("\n    Settings changed unexpectedly");
        return 0;
    }
    
    return 1;
}

/**
 * Test: Invalid payload length (not multiple of 6)
 * Validates: Requirements 7.2
 */
static int test_parse_invalid_length(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    /* 5 bytes - not a multiple of 6 */
    uint8_t payload[] = {0x00, 0x01, 0x00, 0x00, 0x20};
    
    int result = http2_settings_parse(payload, sizeof(payload), &settings);
    if (result != -1) {
        printf("\n    Expected failure (-1), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: NULL settings pointer
 */
static int test_parse_null_settings(void) {
    uint8_t payload[] = {0x00, 0x01, 0x00, 0x00, 0x20, 0x00};
    
    int result = http2_settings_parse(payload, sizeof(payload), NULL);
    if (result != -1) {
        printf("\n    Expected failure (-1), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: NULL payload with non-zero length
 */
static int test_parse_null_payload_nonzero_len(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    int result = http2_settings_parse(NULL, 6, &settings);
    if (result != -1) {
        printf("\n    Expected failure (-1), got %d", result);
        return 0;
    }
    
    return 1;
}

/*============================================================================
 * Test Cases for http2_settings_validate
 *============================================================================*/

/**
 * Test: Valid default settings
 * Validates: Requirements 7.2, 7.3, 7.4
 */
static int test_validate_defaults(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    int result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: ENABLE_PUSH = 0 is valid
 * Validates: Requirements 7.2
 */
static int test_validate_enable_push_zero(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.enable_push = 0;
    
    int result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: ENABLE_PUSH = 1 is valid
 * Validates: Requirements 7.2
 */
static int test_validate_enable_push_one(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.enable_push = 1;
    
    int result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: ENABLE_PUSH > 1 is invalid (PROTOCOL_ERROR)
 * Validates: Requirements 7.2
 */
static int test_validate_enable_push_invalid(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.enable_push = 2;
    
    int result = http2_settings_validate(&settings);
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("\n    Expected PROTOCOL_ERROR (%d), got %d", HTTP2_PROTOCOL_ERROR, result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: INITIAL_WINDOW_SIZE at max value (2^31-1) is valid
 * Validates: Requirements 7.3
 */
static int test_validate_window_size_max(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.initial_window_size = HTTP2_MAX_WINDOW_SIZE;  /* 2^31-1 */
    
    int result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: INITIAL_WINDOW_SIZE > 2^31-1 is invalid (FLOW_CONTROL_ERROR)
 * Validates: Requirements 7.3
 */
static int test_validate_window_size_overflow(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.initial_window_size = 0x80000000;  /* 2^31, exceeds max */
    
    int result = http2_settings_validate(&settings);
    if (result != HTTP2_FLOW_CONTROL_ERROR) {
        printf("\n    Expected FLOW_CONTROL_ERROR (%d), got %d", HTTP2_FLOW_CONTROL_ERROR, result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: MAX_FRAME_SIZE at minimum (16384) is valid
 * Validates: Requirements 7.4
 */
static int test_validate_frame_size_min(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = HTTP2_MIN_MAX_FRAME_SIZE;  /* 16384 */
    
    int result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: MAX_FRAME_SIZE at maximum (16777215) is valid
 * Validates: Requirements 7.4
 */
static int test_validate_frame_size_max(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = HTTP2_MAX_MAX_FRAME_SIZE;  /* 16777215 */
    
    int result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: MAX_FRAME_SIZE below minimum is invalid (PROTOCOL_ERROR)
 * Validates: Requirements 7.4
 */
static int test_validate_frame_size_below_min(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = 16383;  /* Below minimum */
    
    int result = http2_settings_validate(&settings);
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("\n    Expected PROTOCOL_ERROR (%d), got %d", HTTP2_PROTOCOL_ERROR, result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: MAX_FRAME_SIZE above maximum is invalid (PROTOCOL_ERROR)
 * Validates: Requirements 7.4
 */
static int test_validate_frame_size_above_max(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.max_frame_size = 16777216;  /* Above maximum */
    
    int result = http2_settings_validate(&settings);
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("\n    Expected PROTOCOL_ERROR (%d), got %d", HTTP2_PROTOCOL_ERROR, result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: NULL settings pointer
 */
static int test_validate_null(void) {
    int result = http2_settings_validate(NULL);
    if (result != HTTP2_PROTOCOL_ERROR) {
        printf("\n    Expected PROTOCOL_ERROR (%d), got %d", HTTP2_PROTOCOL_ERROR, result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: Valid settings in middle of range
 * Validates: Requirements 7.2, 7.3, 7.4
 */
static int test_validate_mid_range(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.initial_window_size = 1000000;  /* Valid: < 2^31-1 */
    settings.max_frame_size = 32768;         /* Valid: in [16384, 16777215] */
    settings.enable_push = 1;                /* Valid: 0 or 1 */
    
    int result = http2_settings_validate(&settings);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    return 1;
}

/*============================================================================
 * Test Cases for http2_settings_serialize
 *============================================================================*/

/**
 * Test: Serialize default settings
 * Validates: Requirements 7.5
 */
static int test_serialize_defaults(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    uint8_t buf[64];
    size_t out_len = 0;
    
    int result = http2_settings_serialize(&settings, buf, sizeof(buf), &out_len);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    /* 6 settings * 6 bytes each = 36 bytes */
    if (out_len != 36) {
        printf("\n    Expected out_len=36, got %zu", out_len);
        return 0;
    }
    
    return 1;
}

/**
 * Test: Serialize and parse roundtrip
 * Validates: Requirements 7.5
 */
static int test_serialize_roundtrip(void) {
    http2_settings_t original;
    http2_settings_init_defaults(&original);
    original.header_table_size = 8192;
    original.enable_push = 1;
    original.max_concurrent_streams = 200;
    original.initial_window_size = 131072;
    original.max_frame_size = 32768;
    original.max_header_list_size = 65536;
    
    uint8_t buf[64];
    size_t out_len = 0;
    
    int result = http2_settings_serialize(&original, buf, sizeof(buf), &out_len);
    if (result != 0) {
        printf("\n    Serialize failed with %d", result);
        return 0;
    }
    
    /* Parse the serialized data */
    http2_settings_t parsed;
    http2_settings_init_defaults(&parsed);
    
    result = http2_settings_parse(buf, out_len, &parsed);
    if (result != 0) {
        printf("\n    Parse failed with %d", result);
        return 0;
    }
    
    /* Verify all fields match */
    if (parsed.header_table_size != original.header_table_size) {
        printf("\n    header_table_size mismatch: %u vs %u", 
               parsed.header_table_size, original.header_table_size);
        return 0;
    }
    if (parsed.enable_push != original.enable_push) {
        printf("\n    enable_push mismatch: %u vs %u", 
               parsed.enable_push, original.enable_push);
        return 0;
    }
    if (parsed.max_concurrent_streams != original.max_concurrent_streams) {
        printf("\n    max_concurrent_streams mismatch: %u vs %u", 
               parsed.max_concurrent_streams, original.max_concurrent_streams);
        return 0;
    }
    if (parsed.initial_window_size != original.initial_window_size) {
        printf("\n    initial_window_size mismatch: %u vs %u", 
               parsed.initial_window_size, original.initial_window_size);
        return 0;
    }
    if (parsed.max_frame_size != original.max_frame_size) {
        printf("\n    max_frame_size mismatch: %u vs %u", 
               parsed.max_frame_size, original.max_frame_size);
        return 0;
    }
    if (parsed.max_header_list_size != original.max_header_list_size) {
        printf("\n    max_header_list_size mismatch: %u vs %u", 
               parsed.max_header_list_size, original.max_header_list_size);
        return 0;
    }
    
    return 1;
}

/**
 * Test: Buffer too small
 */
static int test_serialize_buffer_too_small(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    uint8_t buf[10];  /* Too small for 36 bytes */
    size_t out_len = 0;
    
    int result = http2_settings_serialize(&settings, buf, sizeof(buf), &out_len);
    if (result != -1) {
        printf("\n    Expected failure (-1), got %d", result);
        return 0;
    }
    
    return 1;
}

/**
 * Test: NULL parameters
 */
static int test_serialize_null_params(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    uint8_t buf[64];
    size_t out_len = 0;
    
    /* NULL settings */
    if (http2_settings_serialize(NULL, buf, sizeof(buf), &out_len) != -1) {
        printf("\n    Expected failure for NULL settings");
        return 0;
    }
    
    /* NULL buffer */
    if (http2_settings_serialize(&settings, NULL, sizeof(buf), &out_len) != -1) {
        printf("\n    Expected failure for NULL buffer");
        return 0;
    }
    
    /* NULL out_len */
    if (http2_settings_serialize(&settings, buf, sizeof(buf), NULL) != -1) {
        printf("\n    Expected failure for NULL out_len");
        return 0;
    }
    
    return 1;
}

/**
 * Test: Verify serialized byte order (big-endian)
 */
static int test_serialize_byte_order(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    settings.header_table_size = 0x12345678;
    
    uint8_t buf[64];
    size_t out_len = 0;
    
    int result = http2_settings_serialize(&settings, buf, sizeof(buf), &out_len);
    if (result != 0) {
        printf("\n    Serialize failed with %d", result);
        return 0;
    }
    
    /* First setting should be HEADER_TABLE_SIZE (0x0001) with value 0x12345678 */
    /* Identifier: big-endian 0x0001 */
    if (buf[0] != 0x00 || buf[1] != 0x01) {
        printf("\n    Identifier bytes incorrect: %02x %02x", buf[0], buf[1]);
        return 0;
    }
    
    /* Value: big-endian 0x12345678 */
    if (buf[2] != 0x12 || buf[3] != 0x34 || buf[4] != 0x56 || buf[5] != 0x78) {
        printf("\n    Value bytes incorrect: %02x %02x %02x %02x", 
               buf[2], buf[3], buf[4], buf[5]);
        return 0;
    }
    
    return 1;
}

/**
 * Test: Exact buffer size works
 */
static int test_serialize_exact_buffer(void) {
    http2_settings_t settings;
    http2_settings_init_defaults(&settings);
    
    uint8_t buf[36];  /* Exactly 36 bytes needed */
    size_t out_len = 0;
    
    int result = http2_settings_serialize(&settings, buf, sizeof(buf), &out_len);
    if (result != 0) {
        printf("\n    Expected success (0), got %d", result);
        return 0;
    }
    
    if (out_len != 36) {
        printf("\n    Expected out_len=36, got %zu", out_len);
        return 0;
    }
    
    return 1;
}

/*============================================================================
 * Main Test Runner
 *============================================================================*/

int main(void) {
    printf("=== HTTP/2 SETTINGS Unit Tests ===\n\n");
    
    printf("Testing http2_settings_init_defaults:\n");
    TEST(init_defaults_values);
    TEST(init_defaults_null);
    TEST(init_defaults_constants);
    TEST(init_defaults_multiple);
    
    printf("\nTesting http2_settings_parse:\n");
    TEST(parse_empty_payload);
    TEST(parse_single_setting);
    TEST(parse_multiple_settings);
    TEST(parse_all_settings);
    TEST(parse_unknown_settings);
    TEST(parse_invalid_length);
    TEST(parse_null_settings);
    TEST(parse_null_payload_nonzero_len);
    
    printf("\nTesting http2_settings_validate:\n");
    TEST(validate_defaults);
    TEST(validate_enable_push_zero);
    TEST(validate_enable_push_one);
    TEST(validate_enable_push_invalid);
    TEST(validate_window_size_max);
    TEST(validate_window_size_overflow);
    TEST(validate_frame_size_min);
    TEST(validate_frame_size_max);
    TEST(validate_frame_size_below_min);
    TEST(validate_frame_size_above_max);
    TEST(validate_null);
    TEST(validate_mid_range);
    
    printf("\nTesting http2_settings_serialize:\n");
    TEST(serialize_defaults);
    TEST(serialize_roundtrip);
    TEST(serialize_buffer_too_small);
    TEST(serialize_null_params);
    TEST(serialize_byte_order);
    TEST(serialize_exact_buffer);
    
    printf("\n=== Results: %d/%d tests passed ===\n", tests_passed, tests_run);
    
    return (tests_passed == tests_run) ? 0 : 1;
}

/**
 * @file test_hpack_pbt.c
 * @brief Property-based tests for HPACK header compression encode/decode
 * 
 * Feature: http2-support
 * Property 2: HPACK 编解码往返一致性
 * 
 * For any valid header field list, encoding it with HPACK and then decoding
 * should produce an equivalent header field list (all header names and values
 * are identical, order is preserved).
 * 
 * **Validates: Requirements 3.1, 3.3, 3.4, 3.7, 3.9**
 * 
 * This file implements property-based testing using a minimal PBT framework
 * compatible with the theft library interface patterns.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <ctype.h>
#include "hpack.h"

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


/*============================================================================
 * Header Name/Value Generators
 * 
 * Header name constraints (RFC 7230, RFC 7540):
 * - Lowercase ASCII letters, digits, and hyphens
 * - Must start with a letter or colon (for pseudo-headers)
 * - Common pseudo-headers: :method, :path, :scheme, :authority, :status
 * 
 * Header value constraints:
 * - Printable ASCII characters (0x20-0x7E)
 * - No leading/trailing whitespace
 *============================================================================*/

/* Valid characters for header names (lowercase letters, digits, hyphens) */
static const char header_name_chars[] = "abcdefghijklmnopqrstuvwxyz0123456789-";
#define HEADER_NAME_CHARS_LEN (sizeof(header_name_chars) - 1)

/* Valid starting characters for header names (letters only) */
static const char header_name_start_chars[] = "abcdefghijklmnopqrstuvwxyz";
#define HEADER_NAME_START_CHARS_LEN (sizeof(header_name_start_chars) - 1)

/* Common pseudo-headers for HTTP/2 */
static const char *pseudo_headers[] = {
    ":method",
    ":path",
    ":scheme",
    ":authority",
    ":status"
};
#define PSEUDO_HEADERS_COUNT (sizeof(pseudo_headers) / sizeof(pseudo_headers[0]))

/* Common pseudo-header values */
static const char *method_values[] = {"GET", "POST", "PUT", "DELETE", "HEAD", "OPTIONS"};
#define METHOD_VALUES_COUNT (sizeof(method_values) / sizeof(method_values[0]))

static const char *scheme_values[] = {"http", "https"};
#define SCHEME_VALUES_COUNT (sizeof(scheme_values) / sizeof(scheme_values[0]))

static const char *status_values[] = {"200", "204", "206", "304", "400", "404", "500"};
#define STATUS_VALUES_COUNT (sizeof(status_values) / sizeof(status_values[0]))

/**
 * Generate a random valid header name
 * 
 * @param buf Output buffer
 * @param max_len Maximum length (including null terminator)
 * @return Actual length (excluding null terminator)
 */
static size_t generate_header_name(char *buf, size_t max_len) {
    if (buf == NULL || max_len < 2) {
        return 0;
    }
    
    /* Generate length: 1-20 characters */
    size_t len = 1 + (pbt_rand32() % 20);
    if (len >= max_len) {
        len = max_len - 1;
    }
    
    /* First character must be a letter */
    buf[0] = header_name_start_chars[pbt_rand32() % HEADER_NAME_START_CHARS_LEN];
    
    /* Remaining characters can be letters, digits, or hyphens */
    for (size_t i = 1; i < len; i++) {
        buf[i] = header_name_chars[pbt_rand32() % HEADER_NAME_CHARS_LEN];
    }
    
    buf[len] = '\0';
    return len;
}

/**
 * Generate a random valid header value
 * 
 * @param buf Output buffer
 * @param max_len Maximum length (including null terminator)
 * @return Actual length (excluding null terminator)
 */
static size_t generate_header_value(char *buf, size_t max_len) {
    if (buf == NULL || max_len < 1) {
        return 0;
    }
    
    /* Generate length: 0-50 characters (empty values are valid) */
    size_t len = pbt_rand32() % 51;
    if (len >= max_len) {
        len = max_len - 1;
    }
    
    /* Generate printable ASCII characters (0x20-0x7E), avoiding leading/trailing spaces */
    for (size_t i = 0; i < len; i++) {
        /* Printable ASCII range: 0x20 (space) to 0x7E (~) */
        uint8_t c = 0x20 + (pbt_rand8() % (0x7E - 0x20 + 1));
        
        /* Avoid leading/trailing whitespace */
        if ((i == 0 || i == len - 1) && c == 0x20) {
            c = 'x';  /* Replace with a non-space character */
        }
        
        buf[i] = (char)c;
    }
    
    buf[len] = '\0';
    return len;
}

/**
 * Generate a pseudo-header with appropriate value
 * 
 * @param name Output name buffer
 * @param name_size Name buffer size
 * @param value Output value buffer
 * @param value_size Value buffer size
 */
static void generate_pseudo_header(char *name, size_t name_size,
                                   char *value, size_t value_size) {
    /* Select a random pseudo-header */
    size_t idx = pbt_rand32() % PSEUDO_HEADERS_COUNT;
    const char *pseudo = pseudo_headers[idx];
    
    strncpy(name, pseudo, name_size - 1);
    name[name_size - 1] = '\0';
    
    /* Generate appropriate value based on pseudo-header type */
    if (strcmp(pseudo, ":method") == 0) {
        const char *method = method_values[pbt_rand32() % METHOD_VALUES_COUNT];
        strncpy(value, method, value_size - 1);
        value[value_size - 1] = '\0';
    } else if (strcmp(pseudo, ":scheme") == 0) {
        const char *scheme = scheme_values[pbt_rand32() % SCHEME_VALUES_COUNT];
        strncpy(value, scheme, value_size - 1);
        value[value_size - 1] = '\0';
    } else if (strcmp(pseudo, ":status") == 0) {
        const char *status = status_values[pbt_rand32() % STATUS_VALUES_COUNT];
        strncpy(value, status, value_size - 1);
        value[value_size - 1] = '\0';
    } else if (strcmp(pseudo, ":path") == 0) {
        /* Generate a simple path */
        snprintf(value, value_size, "/%s", "index.html");
    } else if (strcmp(pseudo, ":authority") == 0) {
        /* Generate a simple authority */
        snprintf(value, value_size, "localhost:%d", 8080 + (pbt_rand32() % 1000));
    }
}


/*============================================================================
 * Header List Generator
 *============================================================================*/

typedef struct {
    hpack_header_list_t *headers;
} generated_headers_t;

static void free_generated_headers(generated_headers_t *gh) {
    if (gh && gh->headers) {
        hpack_header_list_destroy(gh->headers);
        gh->headers = NULL;
    }
}

/**
 * Generate a random valid header list
 * 
 * Strategy:
 * - 30% chance: include 1-2 pseudo-headers at the beginning
 * - Generate 1-10 regular headers
 * - Mix of short and long names/values
 */
static int generate_random_headers(generated_headers_t *gh) {
    if (gh == NULL) {
        return -1;
    }
    
    gh->headers = hpack_header_list_create();
    if (gh->headers == NULL) {
        return -1;
    }
    
    char name[64];
    char value[128];
    
    /* 30% chance to include pseudo-headers */
    if (pbt_rand32() % 100 < 30) {
        int pseudo_count = 1 + (pbt_rand32() % 2);  /* 1-2 pseudo-headers */
        for (int i = 0; i < pseudo_count; i++) {
            generate_pseudo_header(name, sizeof(name), value, sizeof(value));
            if (hpack_header_list_add(gh->headers, name, value) < 0) {
                free_generated_headers(gh);
                return -1;
            }
        }
    }
    
    /* Generate 1-10 regular headers */
    int header_count = 1 + (pbt_rand32() % 10);
    for (int i = 0; i < header_count; i++) {
        generate_header_name(name, sizeof(name));
        generate_header_value(value, sizeof(value));
        
        if (hpack_header_list_add(gh->headers, name, value) < 0) {
            free_generated_headers(gh);
            return -1;
        }
    }
    
    return 0;
}

/**
 * Print header list for debugging
 */
static void print_header_list(const char *label, const hpack_header_list_t *headers) {
    printf("  %s (%zu headers):\n", label, headers->count);
    for (size_t i = 0; i < headers->count && i < 10; i++) {
        printf("    [%zu] %s: %s\n", i, 
               headers->headers[i].name, 
               headers->headers[i].value);
    }
    if (headers->count > 10) {
        printf("    ... (%zu more headers)\n", headers->count - 10);
    }
}

/*============================================================================
 * Property 2: HPACK Encode/Decode Roundtrip Consistency
 * 
 * For any valid header field list, encoding it with HPACK and then decoding
 * should produce an equivalent header field list.
 * 
 * **Validates: Requirements 3.1, 3.3, 3.4, 3.7, 3.9**
 *============================================================================*/

/**
 * Compare two header lists for equality
 * 
 * Returns 0 if equal, non-zero if different
 */
static int headers_equal(const hpack_header_list_t *a, const hpack_header_list_t *b) {
    if (a->count != b->count) {
        return 1;  /* Different count */
    }
    
    for (size_t i = 0; i < a->count; i++) {
        if (strcmp(a->headers[i].name, b->headers[i].name) != 0) {
            return 2;  /* Name mismatch at index i */
        }
        if (strcmp(a->headers[i].value, b->headers[i].value) != 0) {
            return 3;  /* Value mismatch at index i */
        }
    }
    
    return 0;
}

/**
 * Property test: HPACK encode/decode roundtrip consistency
 * 
 * For any valid header list:
 * 1. Create fresh HPACK encoder and decoder contexts
 * 2. Encode the header list using hpack_encode
 * 3. Decode the encoded data using hpack_decode
 * 4. Verify the decoded header list equals the original
 */
static pbt_result_t prop_hpack_roundtrip(generated_headers_t *gh, int trial) {
    hpack_header_list_t *original = gh->headers;
    
    /* Create fresh encoder and decoder contexts */
    hpack_context_t *encoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *decoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    
    if (encoder == NULL || decoder == NULL) {
        printf("  Trial %d: Failed to create HPACK contexts\n", trial);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return PBT_ERROR;
    }
    
    /* Allocate encode buffer (generous size) */
    size_t buf_size = 8192;
    uint8_t *buf = (uint8_t *)malloc(buf_size);
    if (buf == NULL) {
        printf("  Trial %d: Failed to allocate buffer\n", trial);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return PBT_ERROR;
    }
    
    /* Step 1: Encode the header list */
    size_t encoded_len = 0;
    int encode_result = hpack_encode(encoder, original, buf, buf_size, &encoded_len);
    if (encode_result < 0) {
        printf("  Trial %d: Encoding failed\n", trial);
        print_header_list("Original", original);
        free(buf);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return PBT_FAIL;
    }
    
    /* Step 2: Decode the encoded data */
    hpack_header_list_t *decoded = hpack_header_list_create();
    if (decoded == NULL) {
        printf("  Trial %d: Failed to create decoded header list\n", trial);
        free(buf);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return PBT_ERROR;
    }
    
    int decode_result = hpack_decode(decoder, buf, encoded_len, decoded);
    if (decode_result < 0) {
        printf("  Trial %d: Decoding failed\n", trial);
        print_header_list("Original", original);
        printf("  Encoded length: %zu bytes\n", encoded_len);
        hpack_header_list_destroy(decoded);
        free(buf);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return PBT_FAIL;
    }
    
    /* Step 3: Compare original and decoded header lists */
    int cmp_result = headers_equal(original, decoded);
    if (cmp_result != 0) {
        printf("  Trial %d: Headers not equal (diff code=%d)\n", trial, cmp_result);
        print_header_list("Original", original);
        print_header_list("Decoded", decoded);
        hpack_header_list_destroy(decoded);
        free(buf);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return PBT_FAIL;
    }
    
    /* Cleanup */
    hpack_header_list_destroy(decoded);
    free(buf);
    hpack_context_destroy(encoder);
    hpack_context_destroy(decoder);
    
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
        generated_headers_t gh;
        
        /* Generate random header list */
        if (generate_random_headers(&gh) != 0) {
            printf("  Trial %d: Failed to generate headers\n", i + 1);
            config->failed++;
            continue;
        }
        
        /* Run property test */
        pbt_result_t result = prop_hpack_roundtrip(&gh, i + 1);
        
        switch (result) {
            case PBT_PASS:
                config->passed++;
                break;
            case PBT_FAIL:
                config->failed++;
                /* Print failing example */
                printf("\n  FAILING EXAMPLE (Trial %d):\n", i + 1);
                print_header_list("Generated Headers", gh.headers);
                printf("\n");
                break;
            case PBT_SKIP:
                config->skipped++;
                break;
            case PBT_ERROR:
                config->failed++;
                break;
        }
        
        free_generated_headers(&gh);
        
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
 * Additional Edge Case Tests
 *============================================================================*/

/**
 * Test: Empty header list roundtrips correctly
 */
static int test_empty_headers(void) {
    printf("\n=== Edge Case: Empty Header List ===\n");
    
    hpack_context_t *encoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *decoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    
    if (encoder == NULL || decoder == NULL) {
        printf("  Failed to create contexts\n");
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_t *original = hpack_header_list_create();
    if (original == NULL) {
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    /* Encode empty list */
    uint8_t buf[256];
    size_t encoded_len = 0;
    int result = hpack_encode(encoder, original, buf, sizeof(buf), &encoded_len);
    
    if (result < 0) {
        printf("  Encoding failed\n");
        hpack_header_list_destroy(original);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    /* Decode */
    hpack_header_list_t *decoded = hpack_header_list_create();
    result = hpack_decode(decoder, buf, encoded_len, decoded);
    
    if (result < 0 || decoded->count != 0) {
        printf("  Decoding failed or count mismatch\n");
        hpack_header_list_destroy(original);
        hpack_header_list_destroy(decoded);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_destroy(original);
    hpack_header_list_destroy(decoded);
    hpack_context_destroy(encoder);
    hpack_context_destroy(decoder);
    
    printf("Empty header list test: PASSED\n");
    return 0;
}

/**
 * Test: Single header roundtrips correctly
 */
static int test_single_header(void) {
    printf("\n=== Edge Case: Single Header ===\n");
    
    hpack_context_t *encoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *decoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    
    if (encoder == NULL || decoder == NULL) {
        printf("  Failed to create contexts\n");
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_t *original = hpack_header_list_create();
    hpack_header_list_add(original, "content-type", "text/html");
    
    uint8_t buf[256];
    size_t encoded_len = 0;
    int result = hpack_encode(encoder, original, buf, sizeof(buf), &encoded_len);
    
    if (result < 0) {
        printf("  Encoding failed\n");
        hpack_header_list_destroy(original);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_t *decoded = hpack_header_list_create();
    result = hpack_decode(decoder, buf, encoded_len, decoded);
    
    if (result < 0 || headers_equal(original, decoded) != 0) {
        printf("  Decoding failed or mismatch\n");
        print_header_list("Original", original);
        print_header_list("Decoded", decoded);
        hpack_header_list_destroy(original);
        hpack_header_list_destroy(decoded);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_destroy(original);
    hpack_header_list_destroy(decoded);
    hpack_context_destroy(encoder);
    hpack_context_destroy(decoder);
    
    printf("Single header test: PASSED\n");
    return 0;
}

/**
 * Test: Static table entries roundtrip correctly
 */
static int test_static_table_headers(void) {
    printf("\n=== Edge Case: Static Table Headers ===\n");
    
    hpack_context_t *encoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *decoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    
    if (encoder == NULL || decoder == NULL) {
        printf("  Failed to create contexts\n");
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    /* Use headers that exist in the static table */
    hpack_header_list_t *original = hpack_header_list_create();
    hpack_header_list_add(original, ":method", "GET");
    hpack_header_list_add(original, ":path", "/");
    hpack_header_list_add(original, ":scheme", "https");
    hpack_header_list_add(original, ":status", "200");
    
    uint8_t buf[256];
    size_t encoded_len = 0;
    int result = hpack_encode(encoder, original, buf, sizeof(buf), &encoded_len);
    
    if (result < 0) {
        printf("  Encoding failed\n");
        hpack_header_list_destroy(original);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_t *decoded = hpack_header_list_create();
    result = hpack_decode(decoder, buf, encoded_len, decoded);
    
    if (result < 0 || headers_equal(original, decoded) != 0) {
        printf("  Decoding failed or mismatch\n");
        print_header_list("Original", original);
        print_header_list("Decoded", decoded);
        hpack_header_list_destroy(original);
        hpack_header_list_destroy(decoded);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_destroy(original);
    hpack_header_list_destroy(decoded);
    hpack_context_destroy(encoder);
    hpack_context_destroy(decoder);
    
    printf("Static table headers test: PASSED\n");
    return 0;
}

/**
 * Test: Headers with empty values roundtrip correctly
 */
static int test_empty_values(void) {
    printf("\n=== Edge Case: Empty Header Values ===\n");
    
    hpack_context_t *encoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *decoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    
    if (encoder == NULL || decoder == NULL) {
        printf("  Failed to create contexts\n");
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_t *original = hpack_header_list_create();
    hpack_header_list_add(original, "x-empty", "");
    hpack_header_list_add(original, "x-nonempty", "value");
    hpack_header_list_add(original, "x-another-empty", "");
    
    uint8_t buf[256];
    size_t encoded_len = 0;
    int result = hpack_encode(encoder, original, buf, sizeof(buf), &encoded_len);
    
    if (result < 0) {
        printf("  Encoding failed\n");
        hpack_header_list_destroy(original);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_t *decoded = hpack_header_list_create();
    result = hpack_decode(decoder, buf, encoded_len, decoded);
    
    if (result < 0 || headers_equal(original, decoded) != 0) {
        printf("  Decoding failed or mismatch\n");
        print_header_list("Original", original);
        print_header_list("Decoded", decoded);
        hpack_header_list_destroy(original);
        hpack_header_list_destroy(decoded);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_destroy(original);
    hpack_header_list_destroy(decoded);
    hpack_context_destroy(encoder);
    hpack_context_destroy(decoder);
    
    printf("Empty values test: PASSED\n");
    return 0;
}

/**
 * Test: Multiple encode/decode cycles with same context (dynamic table usage)
 */
static int test_dynamic_table_reuse(void) {
    printf("\n=== Edge Case: Dynamic Table Reuse ===\n");
    
    hpack_context_t *encoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *decoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    
    if (encoder == NULL || decoder == NULL) {
        printf("  Failed to create contexts\n");
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    int failures = 0;
    
    /* Encode/decode multiple header lists with the same context */
    for (int cycle = 0; cycle < 5; cycle++) {
        hpack_header_list_t *original = hpack_header_list_create();
        
        /* Add some headers that will be reused across cycles */
        hpack_header_list_add(original, "content-type", "application/json");
        hpack_header_list_add(original, "x-request-id", "12345");
        
        /* Add a unique header for this cycle */
        char unique_name[32];
        char unique_value[32];
        snprintf(unique_name, sizeof(unique_name), "x-cycle-%d", cycle);
        snprintf(unique_value, sizeof(unique_value), "value-%d", cycle);
        hpack_header_list_add(original, unique_name, unique_value);
        
        uint8_t buf[512];
        size_t encoded_len = 0;
        int result = hpack_encode(encoder, original, buf, sizeof(buf), &encoded_len);
        
        if (result < 0) {
            printf("  Cycle %d: Encoding failed\n", cycle);
            hpack_header_list_destroy(original);
            failures++;
            continue;
        }
        
        hpack_header_list_t *decoded = hpack_header_list_create();
        result = hpack_decode(decoder, buf, encoded_len, decoded);
        
        if (result < 0 || headers_equal(original, decoded) != 0) {
            printf("  Cycle %d: Decoding failed or mismatch\n", cycle);
            print_header_list("Original", original);
            print_header_list("Decoded", decoded);
            failures++;
        }
        
        hpack_header_list_destroy(original);
        hpack_header_list_destroy(decoded);
    }
    
    hpack_context_destroy(encoder);
    hpack_context_destroy(decoder);
    
    printf("Dynamic table reuse test: %s\n", failures == 0 ? "PASSED" : "FAILED");
    return failures;
}

/**
 * Test: Long header values roundtrip correctly
 */
static int test_long_values(void) {
    printf("\n=== Edge Case: Long Header Values ===\n");
    
    hpack_context_t *encoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *decoder = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    
    if (encoder == NULL || decoder == NULL) {
        printf("  Failed to create contexts\n");
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    /* Create a long value (200 characters) */
    char long_value[201];
    for (int i = 0; i < 200; i++) {
        long_value[i] = 'a' + (i % 26);
    }
    long_value[200] = '\0';
    
    hpack_header_list_t *original = hpack_header_list_create();
    hpack_header_list_add(original, "x-long-header", long_value);
    
    uint8_t buf[1024];
    size_t encoded_len = 0;
    int result = hpack_encode(encoder, original, buf, sizeof(buf), &encoded_len);
    
    if (result < 0) {
        printf("  Encoding failed\n");
        hpack_header_list_destroy(original);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_t *decoded = hpack_header_list_create();
    result = hpack_decode(decoder, buf, encoded_len, decoded);
    
    if (result < 0 || headers_equal(original, decoded) != 0) {
        printf("  Decoding failed or mismatch\n");
        hpack_header_list_destroy(original);
        hpack_header_list_destroy(decoded);
        hpack_context_destroy(encoder);
        hpack_context_destroy(decoder);
        return 1;
    }
    
    hpack_header_list_destroy(original);
    hpack_header_list_destroy(decoded);
    hpack_context_destroy(encoder);
    hpack_context_destroy(decoder);
    
    printf("Long values test: PASSED\n");
    return 0;
}


/*============================================================================
 * Main
 *============================================================================*/

int main(void) {
    printf("========================================\n");
    printf("HPACK Encode/Decode Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 2: HPACK 编解码往返一致性\n");
    printf("\n");
    printf("For any valid header field list, encoding it with HPACK and then\n");
    printf("decoding should produce an equivalent header field list (all header\n");
    printf("names and values are identical, order is preserved).\n");
    printf("\n");
    printf("**Validates: Requirements 3.1, 3.3, 3.4, 3.7, 3.9**\n");
    
    int total_failures = 0;
    
    /* Run main property test */
    pbt_config_t config = {
        .name = "hpack_roundtrip",
        .trials = PBT_TRIALS,
        .seed = (uint64_t)time(NULL),
        .passed = 0,
        .failed = 0,
        .skipped = 0
    };
    
    total_failures += run_property_test(&config);
    
    /* Run edge case tests */
    total_failures += test_empty_headers();
    total_failures += test_single_header();
    total_failures += test_static_table_headers();
    total_failures += test_empty_values();
    total_failures += test_dynamic_table_reuse();
    total_failures += test_long_values();
    
    /* Final summary */
    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");
    
    return total_failures > 0 ? 1 : 0;
}

/**
 * @file test_hpack_huffman_pbt.c
 * @brief Property-based tests for HPACK Huffman encoding and decoding
 * 
 * Feature: http2-support
 * Property 3: Huffman 编解码往返一致性
 * 
 * For any valid ASCII string, encoding it with Huffman and then decoding
 * should produce the exact same string.
 * 
 * **Validates: Requirements 3.5, 3.8**
 * 
 * This file implements property-based testing using a minimal PBT framework
 * compatible with the theft library interface patterns.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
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
 * String Generator
 * 
 * Generates random ASCII strings for property testing.
 * Constraints:
 * - Printable ASCII characters (0x20-0x7E)
 * - Some control characters (tab 0x09, newline 0x0A, carriage return 0x0D)
 * - Variable length (0 to max_len)
 *============================================================================*/

typedef struct {
    char *str;      /* Generated string (null-terminated) */
    size_t len;     /* String length (excluding null terminator) */
} generated_string_t;

static void free_generated_string(generated_string_t *gs) {
    if (gs && gs->str) {
        free(gs->str);
        gs->str = NULL;
        gs->len = 0;
    }
}

/**
 * Generate a random printable ASCII character
 * 
 * Distribution:
 * - 90% printable ASCII (0x20-0x7E)
 * - 10% common control characters (tab, newline, CR)
 */
static char generate_ascii_char(void) {
    uint32_t choice = pbt_rand32() % 100;
    
    if (choice < 90) {
        /* Printable ASCII: 0x20 (space) to 0x7E (~) */
        return (char)(0x20 + (pbt_rand8() % 95));
    } else {
        /* Control characters */
        uint32_t ctrl_choice = pbt_rand32() % 3;
        switch (ctrl_choice) {
            case 0: return '\t';  /* Tab (0x09) */
            case 1: return '\n';  /* Newline (0x0A) */
            case 2: return '\r';  /* Carriage return (0x0D) */
            default: return ' ';
        }
    }
}

/**
 * Generate a random ASCII string
 * 
 * Strategy:
 * - 20% chance: empty string (length 0)
 * - 50% chance: short string (1-20 characters)
 * - 25% chance: medium string (21-100 characters)
 * - 5% chance: long string (101-500 characters)
 */
static int generate_random_string(generated_string_t *gs, size_t max_len) {
    if (!gs) return -1;
    
    memset(gs, 0, sizeof(*gs));
    
    /* Determine string length with weighted distribution */
    uint32_t len_choice = pbt_rand32() % 100;
    size_t target_len;
    
    if (len_choice < 20) {
        target_len = 0;  /* Empty string */
    } else if (len_choice < 70) {
        target_len = 1 + (pbt_rand32() % 20);  /* Short: 1-20 */
    } else if (len_choice < 95) {
        target_len = 21 + (pbt_rand32() % 80);  /* Medium: 21-100 */
    } else {
        target_len = 101 + (pbt_rand32() % 400);  /* Long: 101-500 */
    }
    
    /* Cap at max_len */
    if (target_len > max_len) {
        target_len = max_len;
    }
    
    gs->len = target_len;
    
    /* Allocate string buffer (including null terminator) */
    gs->str = (char *)malloc(target_len + 1);
    if (!gs->str) {
        return -1;
    }
    
    /* Fill with random ASCII characters */
    for (size_t i = 0; i < target_len; i++) {
        gs->str[i] = generate_ascii_char();
    }
    gs->str[target_len] = '\0';
    
    return 0;
}

/**
 * Print string details for debugging failed tests
 */
static void print_string(const char *label, const char *str, size_t len) {
    printf("  %s (len=%zu):\n", label, len);
    if (len == 0) {
        printf("    (empty string)\n");
        return;
    }
    
    printf("    \"");
    size_t print_len = len < 50 ? len : 50;
    for (size_t i = 0; i < print_len; i++) {
        unsigned char c = (unsigned char)str[i];
        if (c >= 0x20 && c <= 0x7E) {
            printf("%c", c);
        } else {
            printf("\\x%02X", c);
        }
    }
    if (len > 50) {
        printf("...");
    }
    printf("\"\n");
    
    /* Print hex dump of first 32 bytes */
    printf("    Hex: ");
    size_t hex_len = len < 32 ? len : 32;
    for (size_t i = 0; i < hex_len; i++) {
        printf("%02X ", (unsigned char)str[i]);
    }
    if (len > 32) {
        printf("...");
    }
    printf("\n");
}

/*============================================================================
 * Property 3: Huffman Roundtrip Consistency
 * 
 * For any valid ASCII string, encoding it with Huffman and then decoding
 * should produce the exact same string.
 * 
 * **Validates: Requirements 3.5, 3.8**
 *============================================================================*/

/**
 * Property test: Huffman roundtrip consistency
 * 
 * For any valid ASCII string:
 * 1. Encode the string using hpack_huffman_encode
 * 2. Decode the encoded data using hpack_huffman_decode
 * 3. The decoded string should equal the original
 */
static pbt_result_t prop_huffman_roundtrip(generated_string_t *gs, int trial) {
    const char *original = gs->str;
    size_t original_len = gs->len;
    
    /* Allocate encode buffer (worst case: each byte becomes 4 bytes) */
    size_t encode_buf_size = (original_len * 4) + 16;
    uint8_t *encoded = (uint8_t *)malloc(encode_buf_size);
    if (!encoded) {
        printf("  Trial %d: Failed to allocate encode buffer\n", trial);
        return PBT_ERROR;
    }
    
    /* Step 1: Encode the string */
    size_t encoded_len = 0;
    int encode_result = hpack_huffman_encode(original, original_len, 
                                              encoded, encode_buf_size, 
                                              &encoded_len);
    if (encode_result != 0) {
        printf("  Trial %d: Encoding failed (result=%d)\n", trial, encode_result);
        print_string("Original", original, original_len);
        free(encoded);
        return PBT_FAIL;
    }
    
    /* Allocate decode buffer (decoded should be same or smaller than original) */
    size_t decode_buf_size = original_len + 16;
    if (decode_buf_size < 16) decode_buf_size = 16;
    char *decoded = (char *)malloc(decode_buf_size);
    if (!decoded) {
        printf("  Trial %d: Failed to allocate decode buffer\n", trial);
        free(encoded);
        return PBT_ERROR;
    }
    
    /* Step 2: Decode the encoded data */
    int decode_result = hpack_huffman_decode(encoded, encoded_len, 
                                              decoded, decode_buf_size);
    if (decode_result < 0) {
        printf("  Trial %d: Decoding failed (result=%d)\n", trial, decode_result);
        print_string("Original", original, original_len);
        printf("  Encoded length: %zu bytes\n", encoded_len);
        printf("  Encoded hex: ");
        size_t hex_len = encoded_len < 32 ? encoded_len : 32;
        for (size_t i = 0; i < hex_len; i++) {
            printf("%02X ", encoded[i]);
        }
        if (encoded_len > 32) printf("...");
        printf("\n");
        free(encoded);
        free(decoded);
        return PBT_FAIL;
    }
    
    size_t decoded_len = (size_t)decode_result;
    
    /* Step 3: Compare original and decoded strings */
    if (decoded_len != original_len) {
        printf("  Trial %d: Length mismatch (original=%zu, decoded=%zu)\n", 
               trial, original_len, decoded_len);
        print_string("Original", original, original_len);
        print_string("Decoded", decoded, decoded_len);
        free(encoded);
        free(decoded);
        return PBT_FAIL;
    }
    
    if (original_len > 0 && memcmp(original, decoded, original_len) != 0) {
        printf("  Trial %d: Content mismatch\n", trial);
        print_string("Original", original, original_len);
        print_string("Decoded", decoded, decoded_len);
        
        /* Find first difference */
        for (size_t i = 0; i < original_len; i++) {
            if (original[i] != decoded[i]) {
                printf("  First difference at position %zu: ", i);
                printf("original=0x%02X, decoded=0x%02X\n", 
                       (unsigned char)original[i], (unsigned char)decoded[i]);
                break;
            }
        }
        
        free(encoded);
        free(decoded);
        return PBT_FAIL;
    }
    
    /* Cleanup */
    free(encoded);
    free(decoded);
    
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
        generated_string_t gs;
        
        /* Generate random string (max 500 characters) */
        if (generate_random_string(&gs, 500) != 0) {
            printf("  Trial %d: Failed to generate string\n", i + 1);
            config->failed++;
            continue;
        }
        
        /* Run property test */
        pbt_result_t result = prop_huffman_roundtrip(&gs, i + 1);
        
        switch (result) {
            case PBT_PASS:
                config->passed++;
                break;
            case PBT_FAIL:
                config->failed++;
                /* Print failing example */
                printf("\n  FAILING EXAMPLE (Trial %d):\n", i + 1);
                print_string("Generated String", gs.str, gs.len);
                printf("\n");
                break;
            case PBT_SKIP:
                config->skipped++;
                break;
            case PBT_ERROR:
                config->failed++;
                break;
        }
        
        free_generated_string(&gs);
        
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
 * Test: Empty string roundtrip
 */
static int test_empty_string(void) {
    printf("\n=== Edge Case: Empty String ===\n");
    
    const char *original = "";
    uint8_t encoded[16];
    size_t encoded_len = 0;
    char decoded[16];
    
    int encode_result = hpack_huffman_encode(original, 0, encoded, 
                                              sizeof(encoded), &encoded_len);
    if (encode_result != 0) {
        printf("  Encoding failed\n");
        return 1;
    }
    
    if (encoded_len != 0) {
        printf("  Expected encoded_len=0, got %zu\n", encoded_len);
        return 1;
    }
    
    int decode_result = hpack_huffman_decode(encoded, encoded_len, 
                                              decoded, sizeof(decoded));
    if (decode_result != 0) {
        printf("  Decoding failed (expected 0, got %d)\n", decode_result);
        return 1;
    }
    
    printf("Empty string test: PASSED\n");
    return 0;
}

/**
 * Test: Single character roundtrip for all printable ASCII
 */
static int test_single_chars(void) {
    printf("\n=== Edge Case: Single Characters (0x20-0x7E) ===\n");
    
    int failures = 0;
    
    for (int c = 0x20; c <= 0x7E; c++) {
        char original[2] = { (char)c, '\0' };
        uint8_t encoded[16];
        size_t encoded_len = 0;
        char decoded[16];
        
        int encode_result = hpack_huffman_encode(original, 1, encoded, 
                                                  sizeof(encoded), &encoded_len);
        if (encode_result != 0) {
            printf("  Char 0x%02X: Encoding failed\n", c);
            failures++;
            continue;
        }
        
        int decode_result = hpack_huffman_decode(encoded, encoded_len, 
                                                  decoded, sizeof(decoded));
        if (decode_result != 1) {
            printf("  Char 0x%02X: Decoding failed (result=%d)\n", c, decode_result);
            failures++;
            continue;
        }
        
        if (decoded[0] != original[0]) {
            printf("  Char 0x%02X: Mismatch (got 0x%02X)\n", c, 
                   (unsigned char)decoded[0]);
            failures++;
        }
    }
    
    printf("Single character tests: %s (%d failures)\n", 
           failures == 0 ? "PASSED" : "FAILED", failures);
    return failures;
}

/**
 * Test: Common HTTP header values
 */
static int test_common_headers(void) {
    printf("\n=== Edge Case: Common HTTP Header Values ===\n");
    
    const char *test_strings[] = {
        "GET",
        "POST",
        "/",
        "/index.html",
        "http",
        "https",
        "200",
        "404",
        "500",
        "gzip, deflate",
        "text/html",
        "application/json",
        "Mozilla/5.0",
        "localhost:8080",
        "www.example.com",
        "Content-Type",
        "Accept-Encoding",
        NULL
    };
    
    int failures = 0;
    
    for (int i = 0; test_strings[i] != NULL; i++) {
        const char *original = test_strings[i];
        size_t original_len = strlen(original);
        
        uint8_t encoded[256];
        size_t encoded_len = 0;
        char decoded[256];
        
        int encode_result = hpack_huffman_encode(original, original_len, 
                                                  encoded, sizeof(encoded), 
                                                  &encoded_len);
        if (encode_result != 0) {
            printf("  \"%s\": Encoding failed\n", original);
            failures++;
            continue;
        }
        
        int decode_result = hpack_huffman_decode(encoded, encoded_len, 
                                                  decoded, sizeof(decoded));
        if (decode_result < 0 || (size_t)decode_result != original_len) {
            printf("  \"%s\": Decoding failed (result=%d, expected=%zu)\n", 
                   original, decode_result, original_len);
            failures++;
            continue;
        }
        
        if (memcmp(original, decoded, original_len) != 0) {
            printf("  \"%s\": Content mismatch\n", original);
            failures++;
        }
    }
    
    printf("Common header tests: %s (%d failures)\n", 
           failures == 0 ? "PASSED" : "FAILED", failures);
    return failures;
}

/**
 * Test: Strings with repeated characters
 */
static int test_repeated_chars(void) {
    printf("\n=== Edge Case: Repeated Characters ===\n");
    
    int failures = 0;
    
    /* Test repeated 'a' (common, short encoding) */
    char repeated_a[101];
    memset(repeated_a, 'a', 100);
    repeated_a[100] = '\0';
    
    uint8_t encoded[256];
    size_t encoded_len = 0;
    char decoded[256];
    
    int encode_result = hpack_huffman_encode(repeated_a, 100, encoded, 
                                              sizeof(encoded), &encoded_len);
    if (encode_result != 0) {
        printf("  Repeated 'a': Encoding failed\n");
        failures++;
    } else {
        int decode_result = hpack_huffman_decode(encoded, encoded_len, 
                                                  decoded, sizeof(decoded));
        if (decode_result != 100 || memcmp(repeated_a, decoded, 100) != 0) {
            printf("  Repeated 'a': Roundtrip failed\n");
            failures++;
        }
    }
    
    /* Test repeated space (common, short encoding) */
    char repeated_space[51];
    memset(repeated_space, ' ', 50);
    repeated_space[50] = '\0';
    
    encode_result = hpack_huffman_encode(repeated_space, 50, encoded, 
                                          sizeof(encoded), &encoded_len);
    if (encode_result != 0) {
        printf("  Repeated space: Encoding failed\n");
        failures++;
    } else {
        int decode_result = hpack_huffman_decode(encoded, encoded_len, 
                                                  decoded, sizeof(decoded));
        if (decode_result != 50 || memcmp(repeated_space, decoded, 50) != 0) {
            printf("  Repeated space: Roundtrip failed\n");
            failures++;
        }
    }
    
    printf("Repeated character tests: %s (%d failures)\n", 
           failures == 0 ? "PASSED" : "FAILED", failures);
    return failures;
}

/**
 * Test: Control characters
 */
static int test_control_chars(void) {
    printf("\n=== Edge Case: Control Characters ===\n");
    
    int failures = 0;
    
    /* Test tab, newline, carriage return */
    const char *test_strings[] = {
        "\t",
        "\n",
        "\r",
        "\t\t\t",
        "\r\n",
        "hello\tworld",
        "line1\nline2",
        "text\r\nmore",
        NULL
    };
    
    for (int i = 0; test_strings[i] != NULL; i++) {
        const char *original = test_strings[i];
        size_t original_len = strlen(original);
        
        uint8_t encoded[256];
        size_t encoded_len = 0;
        char decoded[256];
        
        int encode_result = hpack_huffman_encode(original, original_len, 
                                                  encoded, sizeof(encoded), 
                                                  &encoded_len);
        if (encode_result != 0) {
            printf("  Control string %d: Encoding failed\n", i);
            failures++;
            continue;
        }
        
        int decode_result = hpack_huffman_decode(encoded, encoded_len, 
                                                  decoded, sizeof(decoded));
        if (decode_result < 0 || (size_t)decode_result != original_len) {
            printf("  Control string %d: Decoding failed\n", i);
            failures++;
            continue;
        }
        
        if (memcmp(original, decoded, original_len) != 0) {
            printf("  Control string %d: Content mismatch\n", i);
            failures++;
        }
    }
    
    printf("Control character tests: %s (%d failures)\n", 
           failures == 0 ? "PASSED" : "FAILED", failures);
    return failures;
}

/*============================================================================
 * Main
 *============================================================================*/

int main(void) {
    printf("========================================\n");
    printf("HPACK Huffman Property-Based Tests\n");
    printf("========================================\n");
    printf("\n");
    printf("Feature: http2-support\n");
    printf("Property 3: Huffman 编解码往返一致性\n");
    printf("\n");
    printf("For any valid ASCII string, encoding it with Huffman and then\n");
    printf("decoding should produce the exact same string.\n");
    printf("\n");
    printf("**Validates: Requirements 3.5, 3.8**\n");
    
    int total_failures = 0;
    
    /* Run main property test */
    pbt_config_t config = {
        .name = "huffman_roundtrip",
        .trials = PBT_TRIALS,
        .seed = (uint64_t)time(NULL),
        .passed = 0,
        .failed = 0,
        .skipped = 0
    };
    
    total_failures += run_property_test(&config);
    
    /* Run edge case tests */
    total_failures += test_empty_string();
    total_failures += test_single_chars();
    total_failures += test_common_headers();
    total_failures += test_repeated_chars();
    total_failures += test_control_chars();
    
    /* Final summary */
    printf("\n========================================\n");
    printf("FINAL RESULT: %s\n", total_failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    printf("========================================\n");
    
    return total_failures > 0 ? 1 : 0;
}

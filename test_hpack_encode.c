/**
 * @file test_hpack_encode.c
 * @brief HPACK 编码器单元测试
 * 
 * 测试 HPACK 编码器的各种场景：
 * - 空头部列表编码
 * - 静态表完全匹配（索引头部字段）
 * - 静态表名称匹配（字面头部字段）
 * - 动态表引用
 * - 新名称编码
 * - 编码解码往返一致性
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "hpack.h"

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) do { \
    printf("Testing: %s... ", #name); \
    tests_run++; \
    if (test_##name()) { \
        printf("PASSED\n"); \
        tests_passed++; \
    } else { \
        printf("FAILED\n"); \
    } \
} while(0)

/*============================================================================
 * 测试用例
 *============================================================================*/

/**
 * 测试空头部列表编码
 */
static int test_encode_empty(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    uint8_t buf[256];
    size_t out_len;
    
    int result = hpack_encode(ctx, NULL, buf, sizeof(buf), &out_len);
    
    int success = (result == 0 && out_len == 0);
    
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试空头部列表（非 NULL）编码
 */
static int test_encode_empty_list(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    int success = (result == 0 && out_len == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试静态表完全匹配编码
 * :method: GET 应该编码为索引 2 (0x82)
 */
static int test_encode_static_exact_match(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    hpack_header_list_add(headers, ":method", "GET");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* 应该编码为单字节 0x82 (索引 2) */
    int success = (result == 0 && out_len == 1 && buf[0] == 0x82);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试多个静态表完全匹配编码
 * :method: GET, :path: /, :scheme: http
 */
static int test_encode_multiple_static_exact(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    hpack_header_list_add(headers, ":method", "GET");
    hpack_header_list_add(headers, ":path", "/");
    hpack_header_list_add(headers, ":scheme", "http");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* 应该编码为 0x82, 0x84, 0x86 */
    int success = (result == 0 && out_len == 3 &&
                   buf[0] == 0x82 && buf[1] == 0x84 && buf[2] == 0x86);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试静态表名称匹配编码
 * :authority: www.example.com 应该使用索引名称 + 字面值
 */
static int test_encode_static_name_match(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    hpack_header_list_add(headers, ":authority", "www.example.com");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* 应该编码为:
     * 0x41 = 带增量索引，名称索引 1
     * 0x0f = 字符串长度 15
     * "www.example.com" = 15 字节
     * 总共 17 字节
     */
    int success = (result == 0 && out_len == 17 &&
                   buf[0] == 0x41 && buf[1] == 0x0f &&
                   memcmp(buf + 2, "www.example.com", 15) == 0);
    
    /* 验证条目已添加到动态表 */
    if (success) {
        const hpack_entry_t *entry = hpack_dynamic_table_get(ctx, 1);
        success = (entry != NULL &&
                   strcmp(entry->name, ":authority") == 0 &&
                   strcmp(entry->value, "www.example.com") == 0);
    }
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试新名称编码
 * custom-key: custom-value 应该使用字面名称 + 字面值
 */
static int test_encode_new_name(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    hpack_header_list_add(headers, "custom-key", "custom-value");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* 应该编码为:
     * 0x40 = 带增量索引，新名称
     * 0x0a = 名称长度 10
     * "custom-key" = 10 字节
     * 0x0c = 值长度 12
     * "custom-value" = 12 字节
     * 总共 25 字节
     */
    int success = (result == 0 && out_len == 25 &&
                   buf[0] == 0x40 && buf[1] == 0x0a &&
                   memcmp(buf + 2, "custom-key", 10) == 0 &&
                   buf[12] == 0x0c &&
                   memcmp(buf + 13, "custom-value", 12) == 0);
    
    /* 验证条目已添加到动态表 */
    if (success) {
        const hpack_entry_t *entry = hpack_dynamic_table_get(ctx, 1);
        success = (entry != NULL &&
                   strcmp(entry->name, "custom-key") == 0 &&
                   strcmp(entry->value, "custom-value") == 0);
    }
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试动态表引用
 * 编码相同的头部两次，第二次应该使用动态表索引
 */
static int test_encode_dynamic_reference(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers1 = hpack_header_list_create();
    hpack_header_list_t *headers2 = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    /* 第一次编码 */
    hpack_header_list_add(headers1, "custom-key", "custom-value");
    int result = hpack_encode(ctx, headers1, buf, sizeof(buf), &out_len);
    if (result != 0) {
        hpack_header_list_destroy(headers1);
        hpack_header_list_destroy(headers2);
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 第二次编码相同的头部 */
    hpack_header_list_add(headers2, "custom-key", "custom-value");
    result = hpack_encode(ctx, headers2, buf, sizeof(buf), &out_len);
    
    /* 应该编码为单字节索引 62 (0xbe) */
    int success = (result == 0 && out_len == 1 && buf[0] == 0xbe);
    
    hpack_header_list_destroy(headers1);
    hpack_header_list_destroy(headers2);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试编码解码往返一致性
 */
static int test_encode_decode_roundtrip(void) {
    hpack_context_t *enc_ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *dec_ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    hpack_header_list_t *decoded = hpack_header_list_create();
    uint8_t buf[1024];
    size_t out_len;
    
    /* 添加各种头部 */
    hpack_header_list_add(headers, ":method", "GET");
    hpack_header_list_add(headers, ":path", "/index.html");
    hpack_header_list_add(headers, ":scheme", "https");
    hpack_header_list_add(headers, ":authority", "www.example.com");
    hpack_header_list_add(headers, "custom-header", "custom-value");
    
    /* 编码 */
    int result = hpack_encode(enc_ctx, headers, buf, sizeof(buf), &out_len);
    if (result != 0) {
        hpack_header_list_destroy(headers);
        hpack_header_list_destroy(decoded);
        hpack_context_destroy(enc_ctx);
        hpack_context_destroy(dec_ctx);
        return 0;
    }
    
    /* 解码 */
    result = hpack_decode(dec_ctx, buf, out_len, decoded);
    if (result != 0) {
        hpack_header_list_destroy(headers);
        hpack_header_list_destroy(decoded);
        hpack_context_destroy(enc_ctx);
        hpack_context_destroy(dec_ctx);
        return 0;
    }
    
    /* 验证头部数量相同 */
    int success = (headers->count == decoded->count);
    
    /* 验证每个头部相同 */
    if (success) {
        for (size_t i = 0; i < headers->count; i++) {
            if (strcmp(headers->headers[i].name, decoded->headers[i].name) != 0 ||
                strcmp(headers->headers[i].value, decoded->headers[i].value) != 0) {
                success = 0;
                break;
            }
        }
    }
    
    hpack_header_list_destroy(headers);
    hpack_header_list_destroy(decoded);
    hpack_context_destroy(enc_ctx);
    hpack_context_destroy(dec_ctx);
    return success;
}

/**
 * 测试多次编码解码往返一致性（测试动态表同步）
 */
static int test_encode_decode_multiple_roundtrips(void) {
    hpack_context_t *enc_ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_context_t *dec_ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    uint8_t buf[1024];
    size_t out_len;
    int success = 1;
    
    /* 第一次请求 */
    {
        hpack_header_list_t *headers = hpack_header_list_create();
        hpack_header_list_t *decoded = hpack_header_list_create();
        
        hpack_header_list_add(headers, ":method", "GET");
        hpack_header_list_add(headers, ":path", "/");
        hpack_header_list_add(headers, ":authority", "www.example.com");
        
        if (hpack_encode(enc_ctx, headers, buf, sizeof(buf), &out_len) != 0 ||
            hpack_decode(dec_ctx, buf, out_len, decoded) != 0 ||
            headers->count != decoded->count) {
            success = 0;
        }
        
        hpack_header_list_destroy(headers);
        hpack_header_list_destroy(decoded);
    }
    
    /* 第二次请求（应该复用动态表） */
    if (success) {
        hpack_header_list_t *headers = hpack_header_list_create();
        hpack_header_list_t *decoded = hpack_header_list_create();
        
        hpack_header_list_add(headers, ":method", "GET");
        hpack_header_list_add(headers, ":path", "/style.css");
        hpack_header_list_add(headers, ":authority", "www.example.com");
        
        if (hpack_encode(enc_ctx, headers, buf, sizeof(buf), &out_len) != 0 ||
            hpack_decode(dec_ctx, buf, out_len, decoded) != 0 ||
            headers->count != decoded->count) {
            success = 0;
        }
        
        /* 验证头部内容 */
        if (success) {
            for (size_t i = 0; i < headers->count; i++) {
                if (strcmp(headers->headers[i].name, decoded->headers[i].name) != 0 ||
                    strcmp(headers->headers[i].value, decoded->headers[i].value) != 0) {
                    success = 0;
                    break;
                }
            }
        }
        
        hpack_header_list_destroy(headers);
        hpack_header_list_destroy(decoded);
    }
    
    hpack_context_destroy(enc_ctx);
    hpack_context_destroy(dec_ctx);
    return success;
}

/**
 * 测试缓冲区不足
 */
static int test_encode_buffer_too_small(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[5];  /* 太小的缓冲区 */
    size_t out_len;
    
    hpack_header_list_add(headers, "custom-key", "custom-value");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* 应该失败 */
    int success = (result == -1);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试 :status: 200 编码（静态表索引 8）
 */
static int test_encode_status_200(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    hpack_header_list_add(headers, ":status", "200");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* 应该编码为单字节 0x88 (索引 8) */
    int success = (result == 0 && out_len == 1 && buf[0] == 0x88);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试 :status: 404 编码（静态表索引 13）
 */
static int test_encode_status_404(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    hpack_header_list_add(headers, ":status", "404");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* 应该编码为单字节 0x8d (索引 13) */
    int success = (result == 0 && out_len == 1 && buf[0] == 0x8d);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试 :status: 302 编码（静态表名称匹配，字面值）
 */
static int test_encode_status_302(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    uint8_t buf[256];
    size_t out_len;
    
    hpack_header_list_add(headers, ":status", "302");
    
    int result = hpack_encode(ctx, headers, buf, sizeof(buf), &out_len);
    
    /* :status 在静态表索引 8-14，但 302 不在其中
     * 应该使用索引名称 + 字面值
     * 0x48 = 带增量索引，名称索引 8 (:status)
     * 0x03 = 字符串长度 3
     * "302" = 3 字节
     */
    int success = (result == 0 && out_len == 5 &&
                   buf[0] == 0x48 && buf[1] == 0x03 &&
                   memcmp(buf + 2, "302", 3) == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/*============================================================================
 * 主函数
 *============================================================================*/

int main(void) {
    printf("=== HPACK Encoder Unit Tests ===\n\n");
    
    TEST(encode_empty);
    TEST(encode_empty_list);
    TEST(encode_static_exact_match);
    TEST(encode_multiple_static_exact);
    TEST(encode_static_name_match);
    TEST(encode_new_name);
    TEST(encode_dynamic_reference);
    TEST(encode_decode_roundtrip);
    TEST(encode_decode_multiple_roundtrips);
    TEST(encode_buffer_too_small);
    TEST(encode_status_200);
    TEST(encode_status_404);
    TEST(encode_status_302);
    
    printf("\n=== Results: %d/%d tests passed ===\n", tests_passed, tests_run);
    
    return (tests_passed == tests_run) ? 0 : 1;
}

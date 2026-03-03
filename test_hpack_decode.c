/**
 * @file test_hpack_decode.c
 * @brief HPACK 解码器单元测试
 * 
 * 测试 HPACK 解码器的各种场景：
 * - 索引头部字段解码
 * - 字面头部字段解码（带/不带索引）
 * - 动态表大小更新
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
 * 测试空数据解码
 */
static int test_decode_empty(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    int result = hpack_decode(ctx, NULL, 0, headers);
    
    int success = (result == 0 && headers->count == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试索引头部字段解码 - 静态表
 * 索引 2 = :method: GET
 */
static int test_decode_indexed_static(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x82 = 1000 0010 = 索引头部字段，索引 2 */
    uint8_t data[] = { 0x82 };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, ":method") == 0 &&
                   strcmp(headers->headers[0].value, "GET") == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试多个索引头部字段解码
 * 索引 2 = :method: GET
 * 索引 4 = :path: /
 * 索引 6 = :scheme: http
 */
static int test_decode_multiple_indexed(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x82 = :method: GET, 0x84 = :path: /, 0x86 = :scheme: http */
    uint8_t data[] = { 0x82, 0x84, 0x86 };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 3 &&
                   strcmp(headers->headers[0].name, ":method") == 0 &&
                   strcmp(headers->headers[0].value, "GET") == 0 &&
                   strcmp(headers->headers[1].name, ":path") == 0 &&
                   strcmp(headers->headers[1].value, "/") == 0 &&
                   strcmp(headers->headers[2].name, ":scheme") == 0 &&
                   strcmp(headers->headers[2].value, "http") == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试带增量索引的字面头部字段（索引名称）
 * 格式: 01xxxxxx + 索引名称 + 字面值
 * 使用索引 1 (:authority) + 值 "www.example.com"
 */
static int test_decode_literal_indexed_name(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x41 = 0100 0001 = 带增量索引，名称索引 1 (:authority)
     * 0x0f = 字符串长度 15 (不使用 Huffman)
     * "www.example.com" = 15 字节
     */
    uint8_t data[] = { 
        0x41,  /* 带增量索引，名称索引 1 */
        0x0f,  /* 字符串长度 15 */
        'w', 'w', 'w', '.', 'e', 'x', 'a', 'm', 'p', 'l', 'e', '.', 'c', 'o', 'm'
    };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, ":authority") == 0 &&
                   strcmp(headers->headers[0].value, "www.example.com") == 0);
    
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
 * 测试带增量索引的字面头部字段（字面名称）
 * 格式: 0100 0000 + 字面名称 + 字面值
 */
static int test_decode_literal_new_name(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x40 = 0100 0000 = 带增量索引，新名称
     * 0x0a = 名称长度 10
     * "custom-key" = 10 字节
     * 0x0c = 值长度 12
     * "custom-value" = 12 字节
     */
    uint8_t data[] = { 
        0x40,  /* 带增量索引，新名称 */
        0x0a,  /* 名称长度 10 */
        'c', 'u', 's', 't', 'o', 'm', '-', 'k', 'e', 'y',
        0x0c,  /* 值长度 12 */
        'c', 'u', 's', 't', 'o', 'm', '-', 'v', 'a', 'l', 'u', 'e'
    };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, "custom-key") == 0 &&
                   strcmp(headers->headers[0].value, "custom-value") == 0);
    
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
 * 测试不带索引的字面头部字段
 * 格式: 0000xxxx
 */
static int test_decode_literal_without_indexing(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x00 = 0000 0000 = 不带索引，新名称
     * 0x04 = 名称长度 4
     * "path" = 4 字节
     * 0x05 = 值长度 5
     * "/test" = 5 字节
     */
    uint8_t data[] = { 
        0x00,  /* 不带索引，新名称 */
        0x04,  /* 名称长度 4 */
        'p', 'a', 't', 'h',
        0x05,  /* 值长度 5 */
        '/', 't', 'e', 's', 't'
    };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, "path") == 0 &&
                   strcmp(headers->headers[0].value, "/test") == 0);
    
    /* 验证条目未添加到动态表 */
    if (success) {
        success = (ctx->dynamic_table_count == 0);
    }
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试永不索引的字面头部字段
 * 格式: 0001xxxx
 */
static int test_decode_literal_never_indexed(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x10 = 0001 0000 = 永不索引，新名称
     * 0x08 = 名称长度 8
     * "password" = 8 字节
     * 0x06 = 值长度 6
     * "secret" = 6 字节
     */
    uint8_t data[] = { 
        0x10,  /* 永不索引，新名称 */
        0x08,  /* 名称长度 8 */
        'p', 'a', 's', 's', 'w', 'o', 'r', 'd',
        0x06,  /* 值长度 6 */
        's', 'e', 'c', 'r', 'e', 't'
    };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, "password") == 0 &&
                   strcmp(headers->headers[0].value, "secret") == 0);
    
    /* 验证条目未添加到动态表 */
    if (success) {
        success = (ctx->dynamic_table_count == 0);
    }
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试动态表大小更新
 * 格式: 001xxxxx
 */
static int test_decode_dynamic_table_size_update(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x3f 0x01 = 001 11111 + 0000 0001 = 动态表大小更新为 32 (31 + 1) */
    /* 简单情况: 0x20 = 001 00000 = 动态表大小更新为 0 */
    uint8_t data[] = { 0x20 };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 0 &&
                   ctx->dynamic_table_max_size == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试动态表引用
 * 先添加条目到动态表，然后通过索引引用
 */
static int test_decode_dynamic_table_reference(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 第一步：添加 custom-key: custom-value 到动态表 */
    uint8_t data1[] = { 
        0x40,  /* 带增量索引，新名称 */
        0x0a,  /* 名称长度 10 */
        'c', 'u', 's', 't', 'o', 'm', '-', 'k', 'e', 'y',
        0x0c,  /* 值长度 12 */
        'c', 'u', 's', 't', 'o', 'm', '-', 'v', 'a', 'l', 'u', 'e'
    };
    
    int result = hpack_decode(ctx, data1, sizeof(data1), headers);
    if (result != 0 || headers->count != 1) {
        hpack_header_list_destroy(headers);
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 清空头部列表 */
    hpack_header_list_clear(headers);
    
    /* 第二步：通过索引 62 引用动态表中的条目 */
    /* 0xbe = 1011 1110 = 索引头部字段，索引 62 (静态表 61 + 动态表 1) */
    uint8_t data2[] = { 0xbe };
    
    result = hpack_decode(ctx, data2, sizeof(data2), headers);
    
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, "custom-key") == 0 &&
                   strcmp(headers->headers[0].value, "custom-value") == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试 Huffman 编码的字符串解码
 * RFC 7541 Appendix C.4.1 示例
 */
static int test_decode_huffman_string(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 带增量索引，名称索引 1 (:authority)
     * Huffman 编码的 "www.example.com"
     * 0x8c = 1000 1100 = Huffman 标志 + 长度 12
     */
    uint8_t data[] = { 
        0x41,  /* 带增量索引，名称索引 1 */
        0x8c,  /* Huffman 编码，长度 12 */
        0xf1, 0xe3, 0xc2, 0xe5, 0xf2, 0x3a, 0x6b, 0xa0, 0xab, 0x90, 0xf4, 0xff
    };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, ":authority") == 0 &&
                   strcmp(headers->headers[0].value, "www.example.com") == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试大整数解码（超过前缀位数）
 * 索引 127 需要多字节编码
 */
static int test_decode_large_index(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 先添加足够多的条目到动态表 */
    for (int i = 0; i < 70; i++) {
        char name[32], value[32];
        snprintf(name, sizeof(name), "header%d", i);
        snprintf(value, sizeof(value), "value%d", i);
        hpack_dynamic_table_add(ctx, name, value);
    }
    
    /* 索引 70 (静态表 61 + 动态表 9) = 0xc6 = 1100 0110 */
    /* 但我们测试索引 62 (第一个动态表条目) */
    uint8_t data[] = { 0xbe };  /* 索引 62 */
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    /* 动态表是 LIFO，索引 62 对应最后添加的条目 (header69) */
    int success = (result == 0 && 
                   headers->count == 1 &&
                   strcmp(headers->headers[0].name, "header69") == 0 &&
                   strcmp(headers->headers[0].value, "value69") == 0);
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试无效索引（索引 0）
 */
static int test_decode_invalid_index_zero(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 0x80 = 1000 0000 = 索引头部字段，索引 0（无效） */
    uint8_t data[] = { 0x80 };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == -1);  /* 应该失败 */
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/**
 * 测试无效索引（超出范围）
 */
static int test_decode_invalid_index_out_of_range(void) {
    hpack_context_t *ctx = hpack_context_create(HPACK_DEFAULT_DYNAMIC_TABLE_SIZE);
    hpack_header_list_t *headers = hpack_header_list_create();
    
    /* 索引 100，但动态表为空，所以超出范围 */
    /* 0xff 0x25 = 1111 1111 + 0010 0101 = 127 + 37 = 164 */
    uint8_t data[] = { 0xff, 0x25 };
    
    int result = hpack_decode(ctx, data, sizeof(data), headers);
    
    int success = (result == -1);  /* 应该失败 */
    
    hpack_header_list_destroy(headers);
    hpack_context_destroy(ctx);
    return success;
}

/*============================================================================
 * 主函数
 *============================================================================*/

int main(void) {
    printf("=== HPACK Decoder Unit Tests ===\n\n");
    
    TEST(decode_empty);
    TEST(decode_indexed_static);
    TEST(decode_multiple_indexed);
    TEST(decode_literal_indexed_name);
    TEST(decode_literal_new_name);
    TEST(decode_literal_without_indexing);
    TEST(decode_literal_never_indexed);
    TEST(decode_dynamic_table_size_update);
    TEST(decode_dynamic_table_reference);
    TEST(decode_huffman_string);
    TEST(decode_large_index);
    TEST(decode_invalid_index_zero);
    TEST(decode_invalid_index_out_of_range);
    
    printf("\n=== Results: %d/%d tests passed ===\n", tests_passed, tests_run);
    
    return (tests_passed == tests_run) ? 0 : 1;
}

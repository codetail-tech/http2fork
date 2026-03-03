/**
 * @file test_hpack_dynamic.c
 * @brief HPACK 动态表单元测试
 * 
 * 测试 HPACK 动态表的创建、添加、驱逐和调整大小功能。
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "hpack.h"

/* 测试计数器 */
static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) do { \
    printf("  Testing %s... ", #name); \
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

/* 测试上下文创建和销毁 */
static int test_context_create_destroy(void) {
    hpack_context_t *ctx = hpack_context_create(4096);
    if (ctx == NULL) return 0;
    
    if (ctx->dynamic_table_max_size != 4096) return 0;
    if (ctx->dynamic_table_size != 0) return 0;
    if (ctx->dynamic_table_count != 0) return 0;
    
    hpack_context_destroy(ctx);
    return 1;
}

/* 测试条目大小计算 */
static int test_entry_size(void) {
    /* RFC 7541: size = name_len + value_len + 32 */
    size_t size = hpack_entry_size("content-type", "text/html");
    /* "content-type" = 12, "text/html" = 9, overhead = 32 */
    if (size != 12 + 9 + 32) return 0;
    
    size = hpack_entry_size(":method", "GET");
    /* ":method" = 7, "GET" = 3, overhead = 32 */
    if (size != 7 + 3 + 32) return 0;
    
    return 1;
}

/* 测试添加单个条目 */
static int test_add_single_entry(void) {
    hpack_context_t *ctx = hpack_context_create(4096);
    if (ctx == NULL) return 0;
    
    int result = hpack_dynamic_table_add(ctx, "custom-header", "custom-value");
    if (result != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    if (ctx->dynamic_table_count != 1) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 验证条目大小 */
    size_t expected_size = hpack_entry_size("custom-header", "custom-value");
    if (ctx->dynamic_table_size != expected_size) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    hpack_context_destroy(ctx);
    return 1;
}

/* 测试获取条目 */
static int test_get_entry(void) {
    hpack_context_t *ctx = hpack_context_create(4096);
    if (ctx == NULL) return 0;
    
    hpack_dynamic_table_add(ctx, "header1", "value1");
    hpack_dynamic_table_add(ctx, "header2", "value2");
    hpack_dynamic_table_add(ctx, "header3", "value3");
    
    /* 索引 1 应该是最新添加的 (header3) */
    const hpack_entry_t *entry = hpack_dynamic_table_get(ctx, 1);
    if (entry == NULL || strcmp(entry->name, "header3") != 0 || 
        strcmp(entry->value, "value3") != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 索引 2 应该是 header2 */
    entry = hpack_dynamic_table_get(ctx, 2);
    if (entry == NULL || strcmp(entry->name, "header2") != 0 ||
        strcmp(entry->value, "value2") != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 索引 3 应该是最旧的 (header1) */
    entry = hpack_dynamic_table_get(ctx, 3);
    if (entry == NULL || strcmp(entry->name, "header1") != 0 ||
        strcmp(entry->value, "value1") != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 无效索引应返回 NULL */
    if (hpack_dynamic_table_get(ctx, 0) != NULL) {
        hpack_context_destroy(ctx);
        return 0;
    }
    if (hpack_dynamic_table_get(ctx, 4) != NULL) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    hpack_context_destroy(ctx);
    return 1;
}

/* 测试条目驱逐 */
static int test_eviction(void) {
    /* 创建一个小的动态表 */
    /* 每个条目大小约为 name_len + value_len + 32 */
    /* "test" + "val" + 32 = 4 + 3 + 32 = 39 字节 */
    size_t entry_size = hpack_entry_size("test", "val");
    
    /* 设置最大大小为 2 个条目 */
    hpack_context_t *ctx = hpack_context_create(entry_size * 2);
    if (ctx == NULL) return 0;
    
    /* 添加第一个条目 */
    hpack_dynamic_table_add(ctx, "test", "val");
    if (ctx->dynamic_table_count != 1) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 添加第二个条目 */
    hpack_dynamic_table_add(ctx, "test", "val");
    if (ctx->dynamic_table_count != 2) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 添加第三个条目，应该驱逐最旧的 */
    hpack_dynamic_table_add(ctx, "test", "val");
    if (ctx->dynamic_table_count != 2) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    hpack_context_destroy(ctx);
    return 1;
}

/* 测试大条目（超过最大表大小） */
static int test_oversized_entry(void) {
    /* 创建一个非常小的动态表 */
    hpack_context_t *ctx = hpack_context_create(50);
    if (ctx == NULL) return 0;
    
    /* 先添加一个小条目 */
    hpack_dynamic_table_add(ctx, "a", "b");
    if (ctx->dynamic_table_count != 1) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 尝试添加一个超大条目 */
    /* "very-long-header-name" + "very-long-header-value" + 32 > 50 */
    int result = hpack_dynamic_table_add(ctx, "very-long-header-name", "very-long-header-value");
    
    /* 应该成功但清空表 */
    if (result != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 表应该被清空 */
    if (ctx->dynamic_table_count != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    hpack_context_destroy(ctx);
    return 1;
}

/* 测试调整大小 */
static int test_resize(void) {
    hpack_context_t *ctx = hpack_context_create(4096);
    if (ctx == NULL) return 0;
    
    /* 添加一些条目 */
    hpack_dynamic_table_add(ctx, "header1", "value1");
    hpack_dynamic_table_add(ctx, "header2", "value2");
    hpack_dynamic_table_add(ctx, "header3", "value3");
    
    size_t original_count = ctx->dynamic_table_count;
    size_t original_size = ctx->dynamic_table_size;
    
    /* 调整为更大的大小，不应影响现有条目 */
    int result = hpack_context_resize(ctx, 8192);
    if (result != 0 || ctx->dynamic_table_count != original_count ||
        ctx->dynamic_table_size != original_size) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 调整为 0，应该清空表 */
    result = hpack_context_resize(ctx, 0);
    if (result != 0 || ctx->dynamic_table_count != 0 ||
        ctx->dynamic_table_size != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    hpack_context_destroy(ctx);
    return 1;
}

/* 测试调整大小导致部分驱逐 */
static int test_resize_partial_eviction(void) {
    hpack_context_t *ctx = hpack_context_create(4096);
    if (ctx == NULL) return 0;
    
    /* 添加 3 个条目 */
    hpack_dynamic_table_add(ctx, "header1", "value1");
    hpack_dynamic_table_add(ctx, "header2", "value2");
    hpack_dynamic_table_add(ctx, "header3", "value3");
    
    /* 计算单个条目大小 */
    size_t single_entry_size = hpack_entry_size("header1", "value1");
    
    /* 调整大小为只能容纳 2 个条目 */
    int result = hpack_context_resize(ctx, single_entry_size * 2);
    if (result != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 应该只剩 2 个条目 */
    if (ctx->dynamic_table_count != 2) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* 最新的条目应该保留 (header3, header2) */
    const hpack_entry_t *entry = hpack_dynamic_table_get(ctx, 1);
    if (entry == NULL || strcmp(entry->name, "header3") != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    entry = hpack_dynamic_table_get(ctx, 2);
    if (entry == NULL || strcmp(entry->name, "header2") != 0) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    hpack_context_destroy(ctx);
    return 1;
}

/* 测试 NULL 参数处理 */
static int test_null_params(void) {
    /* hpack_context_destroy 应该安全处理 NULL */
    hpack_context_destroy(NULL);
    
    /* hpack_context_resize 应该返回错误 */
    if (hpack_context_resize(NULL, 100) != -1) return 0;
    
    /* hpack_dynamic_table_add 应该返回错误 */
    hpack_context_t *ctx = hpack_context_create(4096);
    if (ctx == NULL) return 0;
    
    if (hpack_dynamic_table_add(NULL, "name", "value") != -1) {
        hpack_context_destroy(ctx);
        return 0;
    }
    if (hpack_dynamic_table_add(ctx, NULL, "value") != -1) {
        hpack_context_destroy(ctx);
        return 0;
    }
    if (hpack_dynamic_table_add(ctx, "name", NULL) != -1) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    /* hpack_dynamic_table_get 应该返回 NULL */
    if (hpack_dynamic_table_get(NULL, 1) != NULL) {
        hpack_context_destroy(ctx);
        return 0;
    }
    
    hpack_context_destroy(ctx);
    return 1;
}

/*============================================================================
 * 主函数
 *============================================================================*/

int main(void) {
    printf("=== HPACK Dynamic Table Unit Tests ===\n\n");
    
    TEST(context_create_destroy);
    TEST(entry_size);
    TEST(add_single_entry);
    TEST(get_entry);
    TEST(eviction);
    TEST(oversized_entry);
    TEST(resize);
    TEST(resize_partial_eviction);
    TEST(null_params);
    
    printf("\n=== Results: %d/%d tests passed ===\n", tests_passed, tests_run);
    
    return (tests_passed == tests_run) ? 0 : 1;
}

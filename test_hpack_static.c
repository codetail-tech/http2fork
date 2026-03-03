/**
 * @file test_hpack_static.c
 * @brief HPACK 静态表单元测试
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "hpack.h"

/* 测试计数器 */
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) printf("Testing: %s... ", name)
#define PASS() do { printf("PASSED\n"); tests_passed++; } while(0)
#define FAIL(msg) do { printf("FAILED: %s\n", msg); tests_failed++; } while(0)

/**
 * 测试静态表索引获取 - 有效索引
 */
void test_static_table_get_valid_indices(void) {
    TEST("hpack_static_table_get - valid indices");
    
    /* 测试索引 1: :authority */
    const hpack_static_entry_t *entry = hpack_static_table_get(1);
    if (entry == NULL || strcmp(entry->name, ":authority") != 0 || strcmp(entry->value, "") != 0) {
        FAIL("Index 1 should be :authority with empty value");
        return;
    }
    
    /* 测试索引 2: :method GET */
    entry = hpack_static_table_get(2);
    if (entry == NULL || strcmp(entry->name, ":method") != 0 || strcmp(entry->value, "GET") != 0) {
        FAIL("Index 2 should be :method GET");
        return;
    }
    
    /* 测试索引 3: :method POST */
    entry = hpack_static_table_get(3);
    if (entry == NULL || strcmp(entry->name, ":method") != 0 || strcmp(entry->value, "POST") != 0) {
        FAIL("Index 3 should be :method POST");
        return;
    }
    
    /* 测试索引 4: :path / */
    entry = hpack_static_table_get(4);
    if (entry == NULL || strcmp(entry->name, ":path") != 0 || strcmp(entry->value, "/") != 0) {
        FAIL("Index 4 should be :path /");
        return;
    }
    
    /* 测试索引 8: :status 200 */
    entry = hpack_static_table_get(8);
    if (entry == NULL || strcmp(entry->name, ":status") != 0 || strcmp(entry->value, "200") != 0) {
        FAIL("Index 8 should be :status 200");
        return;
    }
    
    /* 测试索引 16: accept-encoding gzip, deflate */
    entry = hpack_static_table_get(16);
    if (entry == NULL || strcmp(entry->name, "accept-encoding") != 0 || 
        strcmp(entry->value, "gzip, deflate") != 0) {
        FAIL("Index 16 should be accept-encoding gzip, deflate");
        return;
    }
    
    /* 测试索引 61: www-authenticate */
    entry = hpack_static_table_get(61);
    if (entry == NULL || strcmp(entry->name, "www-authenticate") != 0 || strcmp(entry->value, "") != 0) {
        FAIL("Index 61 should be www-authenticate with empty value");
        return;
    }
    
    PASS();
}

/**
 * 测试静态表索引获取 - 无效索引
 */
void test_static_table_get_invalid_indices(void) {
    TEST("hpack_static_table_get - invalid indices");
    
    /* 索引 0 无效 */
    if (hpack_static_table_get(0) != NULL) {
        FAIL("Index 0 should return NULL");
        return;
    }
    
    /* 索引 62 无效 */
    if (hpack_static_table_get(62) != NULL) {
        FAIL("Index 62 should return NULL");
        return;
    }
    
    /* 大索引无效 */
    if (hpack_static_table_get(1000) != NULL) {
        FAIL("Index 1000 should return NULL");
        return;
    }
    
    PASS();
}

/**
 * 测试静态表查找 - 完全匹配（名称+值）
 */
void test_static_table_find_exact_match(void) {
    TEST("hpack_static_table_find - exact match");
    
    /* :method GET 应该返回索引 2 */
    size_t idx = hpack_static_table_find(":method", "GET");
    if (idx != 2) {
        FAIL(":method GET should return index 2");
        return;
    }
    
    /* :method POST 应该返回索引 3 */
    idx = hpack_static_table_find(":method", "POST");
    if (idx != 3) {
        FAIL(":method POST should return index 3");
        return;
    }
    
    /* :path / 应该返回索引 4 */
    idx = hpack_static_table_find(":path", "/");
    if (idx != 4) {
        FAIL(":path / should return index 4");
        return;
    }
    
    /* :path /index.html 应该返回索引 5 */
    idx = hpack_static_table_find(":path", "/index.html");
    if (idx != 5) {
        FAIL(":path /index.html should return index 5");
        return;
    }
    
    /* :status 200 应该返回索引 8 */
    idx = hpack_static_table_find(":status", "200");
    if (idx != 8) {
        FAIL(":status 200 should return index 8");
        return;
    }
    
    /* :status 404 应该返回索引 13 */
    idx = hpack_static_table_find(":status", "404");
    if (idx != 13) {
        FAIL(":status 404 should return index 13");
        return;
    }
    
    /* accept-encoding gzip, deflate 应该返回索引 16 */
    idx = hpack_static_table_find("accept-encoding", "gzip, deflate");
    if (idx != 16) {
        FAIL("accept-encoding gzip, deflate should return index 16");
        return;
    }
    
    PASS();
}

/**
 * 测试静态表查找 - 仅名称匹配
 */
void test_static_table_find_name_only(void) {
    TEST("hpack_static_table_find - name only match");
    
    /* :authority 只有名称匹配，应该返回索引 1 */
    size_t idx = hpack_static_table_find(":authority", NULL);
    if (idx != 1) {
        FAIL(":authority should return index 1");
        return;
    }
    
    /* :method 应该返回第一个匹配（索引 2） */
    idx = hpack_static_table_find(":method", NULL);
    if (idx != 2) {
        FAIL(":method should return index 2 (first match)");
        return;
    }
    
    /* content-type 应该返回索引 31 */
    idx = hpack_static_table_find("content-type", NULL);
    if (idx != 31) {
        FAIL("content-type should return index 31");
        return;
    }
    
    PASS();
}

/**
 * 测试静态表查找 - 名称匹配但值不匹配
 */
void test_static_table_find_name_match_value_mismatch(void) {
    TEST("hpack_static_table_find - name match, value mismatch");
    
    /* :method 存在但值 "PUT" 不在静态表中，应该返回名称匹配的索引 */
    size_t idx = hpack_static_table_find(":method", "PUT");
    if (idx != 2) {
        FAIL(":method PUT should return index 2 (name match)");
        return;
    }
    
    /* :status 存在但值 "201" 不在静态表中 */
    idx = hpack_static_table_find(":status", "201");
    if (idx != 8) {
        FAIL(":status 201 should return index 8 (first name match)");
        return;
    }
    
    /* content-type 存在但值 "text/html" 不在静态表中 */
    idx = hpack_static_table_find("content-type", "text/html");
    if (idx != 31) {
        FAIL("content-type text/html should return index 31 (name match)");
        return;
    }
    
    PASS();
}

/**
 * 测试静态表查找 - 不存在的头部
 */
void test_static_table_find_not_found(void) {
    TEST("hpack_static_table_find - not found");
    
    /* 不存在的头部名称 */
    size_t idx = hpack_static_table_find("x-custom-header", NULL);
    if (idx != 0) {
        FAIL("x-custom-header should return 0");
        return;
    }
    
    idx = hpack_static_table_find("x-custom-header", "value");
    if (idx != 0) {
        FAIL("x-custom-header with value should return 0");
        return;
    }
    
    /* NULL 名称 */
    idx = hpack_static_table_find(NULL, NULL);
    if (idx != 0) {
        FAIL("NULL name should return 0");
        return;
    }
    
    PASS();
}

/**
 * 测试静态表完整性 - 验证所有 61 个条目
 */
void test_static_table_completeness(void) {
    TEST("static table completeness - all 61 entries");
    
    /* 验证所有 61 个条目都可以访问 */
    for (size_t i = 1; i <= HPACK_STATIC_TABLE_SIZE; i++) {
        const hpack_static_entry_t *entry = hpack_static_table_get(i);
        if (entry == NULL) {
            printf("FAILED: Index %zu returned NULL\n", i);
            tests_failed++;
            return;
        }
        if (entry->name == NULL) {
            printf("FAILED: Index %zu has NULL name\n", i);
            tests_failed++;
            return;
        }
        if (entry->value == NULL) {
            printf("FAILED: Index %zu has NULL value\n", i);
            tests_failed++;
            return;
        }
    }
    
    PASS();
}

/**
 * 测试静态表特定条目 - 验证 RFC 7541 Appendix A 中的关键条目
 */
void test_static_table_rfc_entries(void) {
    TEST("static table RFC 7541 entries");
    
    /* 验证一些关键的 RFC 定义条目 */
    struct {
        size_t index;
        const char *name;
        const char *value;
    } rfc_entries[] = {
        { 1, ":authority", "" },
        { 2, ":method", "GET" },
        { 3, ":method", "POST" },
        { 4, ":path", "/" },
        { 5, ":path", "/index.html" },
        { 6, ":scheme", "http" },
        { 7, ":scheme", "https" },
        { 8, ":status", "200" },
        { 9, ":status", "204" },
        { 10, ":status", "206" },
        { 11, ":status", "304" },
        { 12, ":status", "400" },
        { 13, ":status", "404" },
        { 14, ":status", "500" },
        { 15, "accept-charset", "" },
        { 16, "accept-encoding", "gzip, deflate" },
        { 32, "cookie", "" },
        { 38, "host", "" },
        { 61, "www-authenticate", "" },
        { 0, NULL, NULL }  /* 终止标记 */
    };
    
    for (int i = 0; rfc_entries[i].name != NULL; i++) {
        const hpack_static_entry_t *entry = hpack_static_table_get(rfc_entries[i].index);
        if (entry == NULL) {
            printf("FAILED: Index %zu returned NULL\n", rfc_entries[i].index);
            tests_failed++;
            return;
        }
        if (strcmp(entry->name, rfc_entries[i].name) != 0) {
            printf("FAILED: Index %zu name mismatch: expected '%s', got '%s'\n",
                   rfc_entries[i].index, rfc_entries[i].name, entry->name);
            tests_failed++;
            return;
        }
        if (strcmp(entry->value, rfc_entries[i].value) != 0) {
            printf("FAILED: Index %zu value mismatch: expected '%s', got '%s'\n",
                   rfc_entries[i].index, rfc_entries[i].value, entry->value);
            tests_failed++;
            return;
        }
    }
    
    PASS();
}

int main(void) {
    printf("=== HPACK Static Table Unit Tests ===\n\n");
    
    test_static_table_get_valid_indices();
    test_static_table_get_invalid_indices();
    test_static_table_find_exact_match();
    test_static_table_find_name_only();
    test_static_table_find_name_match_value_mismatch();
    test_static_table_find_not_found();
    test_static_table_completeness();
    test_static_table_rfc_entries();
    
    printf("\n=== Test Summary ===\n");
    printf("Passed: %d\n", tests_passed);
    printf("Failed: %d\n", tests_failed);
    
    return tests_failed > 0 ? 1 : 0;
}

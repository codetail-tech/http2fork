/**
 * @file hpack.c
 * @brief HPACK 头部压缩编解码实现
 * 
 * 本文件实现 HPACK (HTTP/2 头部压缩) 功能。
 * 符合 RFC 7541 规范。
 */

#include <stdlib.h>
#include <string.h>
#include "hpack.h"

/* 
 * 实现将在后续任务中完成:
 * - Task 3.2: Huffman 编解码
 * - Task 3.4: 动态表
 * - Task 3.5: HPACK 解码器
 * - Task 3.6: HPACK 编码器
 */

/*============================================================================
 * HPACK 静态表 (RFC 7541 Appendix A)
 *============================================================================*/

/**
 * HPACK 静态表 - 61 个预定义的头部字段条目
 * 索引从 1 开始（数组索引 0 对应静态表索引 1）
 */
static const hpack_static_entry_t hpack_static_table[HPACK_STATIC_TABLE_SIZE] = {
    /* Index 1 */  { ":authority", "" },
    /* Index 2 */  { ":method", "GET" },
    /* Index 3 */  { ":method", "POST" },
    /* Index 4 */  { ":path", "/" },
    /* Index 5 */  { ":path", "/index.html" },
    /* Index 6 */  { ":scheme", "http" },
    /* Index 7 */  { ":scheme", "https" },
    /* Index 8 */  { ":status", "200" },
    /* Index 9 */  { ":status", "204" },
    /* Index 10 */ { ":status", "206" },
    /* Index 11 */ { ":status", "304" },
    /* Index 12 */ { ":status", "400" },
    /* Index 13 */ { ":status", "404" },
    /* Index 14 */ { ":status", "500" },
    /* Index 15 */ { "accept-charset", "" },
    /* Index 16 */ { "accept-encoding", "gzip, deflate" },
    /* Index 17 */ { "accept-language", "" },
    /* Index 18 */ { "accept-ranges", "" },
    /* Index 19 */ { "accept", "" },
    /* Index 20 */ { "access-control-allow-origin", "" },
    /* Index 21 */ { "age", "" },
    /* Index 22 */ { "allow", "" },
    /* Index 23 */ { "authorization", "" },
    /* Index 24 */ { "cache-control", "" },
    /* Index 25 */ { "content-disposition", "" },
    /* Index 26 */ { "content-encoding", "" },
    /* Index 27 */ { "content-language", "" },
    /* Index 28 */ { "content-length", "" },
    /* Index 29 */ { "content-location", "" },
    /* Index 30 */ { "content-range", "" },
    /* Index 31 */ { "content-type", "" },
    /* Index 32 */ { "cookie", "" },
    /* Index 33 */ { "date", "" },
    /* Index 34 */ { "etag", "" },
    /* Index 35 */ { "expect", "" },
    /* Index 36 */ { "expires", "" },
    /* Index 37 */ { "from", "" },
    /* Index 38 */ { "host", "" },
    /* Index 39 */ { "if-match", "" },
    /* Index 40 */ { "if-modified-since", "" },
    /* Index 41 */ { "if-none-match", "" },
    /* Index 42 */ { "if-range", "" },
    /* Index 43 */ { "if-unmodified-since", "" },
    /* Index 44 */ { "last-modified", "" },
    /* Index 45 */ { "link", "" },
    /* Index 46 */ { "location", "" },
    /* Index 47 */ { "max-forwards", "" },
    /* Index 48 */ { "proxy-authenticate", "" },
    /* Index 49 */ { "proxy-authorization", "" },
    /* Index 50 */ { "range", "" },
    /* Index 51 */ { "referer", "" },
    /* Index 52 */ { "refresh", "" },
    /* Index 53 */ { "retry-after", "" },
    /* Index 54 */ { "server", "" },
    /* Index 55 */ { "set-cookie", "" },
    /* Index 56 */ { "strict-transport-security", "" },
    /* Index 57 */ { "transfer-encoding", "" },
    /* Index 58 */ { "user-agent", "" },
    /* Index 59 */ { "vary", "" },
    /* Index 60 */ { "via", "" },
    /* Index 61 */ { "www-authenticate", "" }
};

const hpack_static_entry_t *hpack_static_table_get(size_t index) {
    /* 静态表索引是 1-based，范围 1-61 */
    if (index < 1 || index > HPACK_STATIC_TABLE_SIZE) {
        return NULL;
    }
    return &hpack_static_table[index - 1];
}

size_t hpack_static_table_find(const char *name, const char *value) {
    if (name == NULL) {
        return 0;
    }
    
    size_t name_match = 0;  /* 记录第一个名称匹配的索引 */
    
    for (size_t i = 0; i < HPACK_STATIC_TABLE_SIZE; i++) {
        if (strcmp(hpack_static_table[i].name, name) == 0) {
            /* 名称匹配 */
            if (name_match == 0) {
                name_match = i + 1;  /* 记录第一个名称匹配（1-based） */
            }
            
            /* 如果提供了 value，检查完全匹配 */
            if (value != NULL && strcmp(hpack_static_table[i].value, value) == 0) {
                return i + 1;  /* 返回完全匹配的索引（1-based） */
            }
            
            /* 如果没有提供 value，返回第一个名称匹配 */
            if (value == NULL) {
                return i + 1;
            }
        }
    }
    
    /* 如果只找到名称匹配但没有完全匹配，返回名称匹配的索引 */
    return name_match;
}

/*============================================================================
 * 动态表辅助函数
 *============================================================================*/

/**
 * 计算条目大小
 * 按照 RFC 7541 Section 4.1：size = name_len + value_len + 32
 */
size_t hpack_entry_size(const char *name, const char *value) {
    size_t name_len = name ? strlen(name) : 0;
    size_t value_len = value ? strlen(value) : 0;
    return name_len + value_len + HPACK_ENTRY_OVERHEAD;
}

/**
 * 从动态表末尾驱逐条目，直到表大小不超过目标大小
 */
static void hpack_dynamic_table_evict(hpack_context_t *ctx, size_t target_size) {
    if (ctx == NULL) {
        return;
    }
    
    /* 从末尾驱逐条目，直到表大小 <= 目标大小 */
    while (ctx->dynamic_table_count > 0 && ctx->dynamic_table_size > target_size) {
        /* 获取最后一个条目（最旧的） */
        size_t last_idx = ctx->dynamic_table_count - 1;
        hpack_entry_t *entry = &ctx->dynamic_table[last_idx];
        
        /* 减少表大小 */
        ctx->dynamic_table_size -= entry->size;
        
        /* 释放条目内存 */
        free(entry->name);
        free(entry->value);
        entry->name = NULL;
        entry->value = NULL;
        entry->size = 0;
        
        /* 减少条目计数 */
        ctx->dynamic_table_count--;
    }
}

/*============================================================================
 * HPACK 上下文管理
 *============================================================================*/

hpack_context_t *hpack_context_create(size_t max_size) {
    hpack_context_t *ctx = calloc(1, sizeof(hpack_context_t));
    if (ctx == NULL) {
        return NULL;
    }
    
    ctx->dynamic_table_max_size = max_size;
    ctx->dynamic_table_size = 0;
    ctx->dynamic_table_count = 0;
    ctx->dynamic_table_capacity = 0;
    ctx->dynamic_table = NULL;
    
    return ctx;
}

void hpack_context_destroy(hpack_context_t *ctx) {
    if (ctx == NULL) {
        return;
    }
    /* TODO: Task 3.4 - 释放动态表条目 */
    if (ctx->dynamic_table != NULL) {
        for (size_t i = 0; i < ctx->dynamic_table_count; i++) {
            free(ctx->dynamic_table[i].name);
            free(ctx->dynamic_table[i].value);
        }
        free(ctx->dynamic_table);
    }
    free(ctx);
}

int hpack_context_resize(hpack_context_t *ctx, size_t new_max_size) {
    if (ctx == NULL) {
        return -1;
    }
    
    /* 如果新大小小于当前大小，需要驱逐条目 */
    if (new_max_size < ctx->dynamic_table_size) {
        hpack_dynamic_table_evict(ctx, new_max_size);
    }
    
    /* 更新最大大小 */
    ctx->dynamic_table_max_size = new_max_size;
    
    return 0;
}

/**
 * 向动态表添加条目
 * 
 * 按照 RFC 7541 Section 4.4:
 * - 新条目添加到表的开头
 * - 如果条目大小超过最大表大小，清空表并不添加
 * - 如果添加后表大小超过最大值，从末尾驱逐旧条目
 */
int hpack_dynamic_table_add(hpack_context_t *ctx, const char *name, const char *value) {
    if (ctx == NULL || name == NULL || value == NULL) {
        return -1;
    }
    
    /* 计算新条目大小 */
    size_t entry_size = hpack_entry_size(name, value);
    
    /* RFC 7541 Section 4.4: 如果条目大小超过最大表大小，清空表 */
    if (entry_size > ctx->dynamic_table_max_size) {
        /* 清空整个动态表 */
        hpack_dynamic_table_evict(ctx, 0);
        return 0;  /* 成功但不添加条目 */
    }
    
    /* 驱逐条目直到有足够空间 */
    while (ctx->dynamic_table_size + entry_size > ctx->dynamic_table_max_size) {
        if (ctx->dynamic_table_count == 0) {
            break;  /* 表已空 */
        }
        hpack_dynamic_table_evict(ctx, ctx->dynamic_table_max_size - entry_size);
    }
    
    /* 确保有足够的数组容量 */
    if (ctx->dynamic_table_count >= ctx->dynamic_table_capacity) {
        size_t new_capacity = ctx->dynamic_table_capacity == 0 ? 16 : ctx->dynamic_table_capacity * 2;
        hpack_entry_t *new_table = realloc(ctx->dynamic_table, 
                                           new_capacity * sizeof(hpack_entry_t));
        if (new_table == NULL) {
            return -1;
        }
        ctx->dynamic_table = new_table;
        ctx->dynamic_table_capacity = new_capacity;
    }
    
    /* 将现有条目向后移动一位，为新条目腾出位置 */
    if (ctx->dynamic_table_count > 0) {
        memmove(&ctx->dynamic_table[1], &ctx->dynamic_table[0],
                ctx->dynamic_table_count * sizeof(hpack_entry_t));
    }
    
    /* 在开头添加新条目 */
    ctx->dynamic_table[0].name = strdup(name);
    ctx->dynamic_table[0].value = strdup(value);
    ctx->dynamic_table[0].size = entry_size;
    
    if (ctx->dynamic_table[0].name == NULL || ctx->dynamic_table[0].value == NULL) {
        free(ctx->dynamic_table[0].name);
        free(ctx->dynamic_table[0].value);
        /* 将条目移回原位 */
        if (ctx->dynamic_table_count > 0) {
            memmove(&ctx->dynamic_table[0], &ctx->dynamic_table[1],
                    ctx->dynamic_table_count * sizeof(hpack_entry_t));
        }
        return -1;
    }
    
    ctx->dynamic_table_count++;
    ctx->dynamic_table_size += entry_size;
    
    return 0;
}

/**
 * 从动态表获取条目
 * 
 * 索引是相对于动态表的（从 1 开始）。
 * 索引 1 对应最新添加的条目（数组索引 0）。
 */
const hpack_entry_t *hpack_dynamic_table_get(hpack_context_t *ctx, size_t index) {
    if (ctx == NULL || index < 1 || index > ctx->dynamic_table_count) {
        return NULL;
    }
    
    /* 索引是 1-based，转换为 0-based 数组索引 */
    return &ctx->dynamic_table[index - 1];
}

/*============================================================================
 * HPACK 整数解码 (RFC 7541 Section 5.1)
 *============================================================================*/

/**
 * 解码 HPACK 整数
 * 
 * @param data 输入数据
 * @param len 数据长度
 * @param prefix_bits 前缀位数 (1-8)
 * @param value 输出解码的整数值
 * @return 消耗的字节数，失败返回 -1
 */
static int hpack_decode_integer(const uint8_t *data, size_t len, int prefix_bits, 
                                uint64_t *value) {
    if (data == NULL || len == 0 || value == NULL || prefix_bits < 1 || prefix_bits > 8) {
        return -1;
    }
    
    /* 计算前缀掩码 */
    uint8_t prefix_mask = (1 << prefix_bits) - 1;
    *value = data[0] & prefix_mask;
    
    /* 如果值小于 2^N - 1，直接返回 */
    if (*value < prefix_mask) {
        return 1;
    }
    
    /* 否则需要读取后续字节 */
    size_t pos = 1;
    uint64_t m = 0;
    
    while (pos < len) {
        uint8_t b = data[pos];
        
        /* 检查溢出 */
        if (m >= 56) {  /* 防止 64 位溢出 */
            return -1;
        }
        
        *value += ((uint64_t)(b & 0x7F)) << m;
        m += 7;
        pos++;
        
        /* 如果最高位为 0，解码完成 */
        if ((b & 0x80) == 0) {
            return (int)pos;
        }
    }
    
    /* 数据不完整 */
    return -1;
}

/*============================================================================
 * HPACK 字符串解码 (RFC 7541 Section 5.2)
 *============================================================================*/

/**
 * 解码 HPACK 字符串
 * 
 * @param data 输入数据
 * @param len 数据长度
 * @param out 输出字符串（需要调用者释放）
 * @return 消耗的字节数，失败返回 -1
 */
static int hpack_decode_string(const uint8_t *data, size_t len, char **out) {
    if (data == NULL || len == 0 || out == NULL) {
        return -1;
    }
    
    /* 第一个字节的最高位表示是否使用 Huffman 编码 */
    int huffman = (data[0] & 0x80) != 0;
    
    /* 解码字符串长度（7 位前缀） */
    uint64_t str_len;
    int consumed = hpack_decode_integer(data, len, 7, &str_len);
    if (consumed < 0) {
        return -1;
    }
    
    /* 检查数据是否足够 */
    if ((size_t)consumed + str_len > len) {
        return -1;
    }
    
    const uint8_t *str_data = data + consumed;
    
    if (huffman) {
        /* Huffman 解码 */
        /* 分配足够大的缓冲区（Huffman 解码后最多扩展到原始大小的约 2 倍） */
        size_t out_size = str_len * 2 + 1;
        if (out_size < 256) {
            out_size = 256;
        }
        *out = malloc(out_size);
        if (*out == NULL) {
            return -1;
        }
        
        int decoded_len = hpack_huffman_decode(str_data, (size_t)str_len, *out, out_size);
        if (decoded_len < 0) {
            free(*out);
            *out = NULL;
            return -1;
        }
    } else {
        /* 原始字符串 */
        *out = malloc((size_t)str_len + 1);
        if (*out == NULL) {
            return -1;
        }
        memcpy(*out, str_data, (size_t)str_len);
        (*out)[str_len] = '\0';
    }
    
    return consumed + (int)str_len;
}

/*============================================================================
 * HPACK 头部字段解码
 *============================================================================*/

/**
 * 从索引获取头部字段（静态表或动态表）
 * 
 * @param ctx HPACK 上下文
 * @param index 索引（1-based）
 * @param name 输出名称（需要调用者释放）
 * @param value 输出值（需要调用者释放）
 * @return 0 成功，-1 失败
 */
static int hpack_get_indexed_header(hpack_context_t *ctx, size_t index, 
                                    char **name, char **value) {
    if (index == 0) {
        return -1;  /* 索引 0 无效 */
    }
    
    if (index <= HPACK_STATIC_TABLE_SIZE) {
        /* 静态表 */
        const hpack_static_entry_t *entry = hpack_static_table_get(index);
        if (entry == NULL) {
            return -1;
        }
        *name = strdup(entry->name);
        *value = strdup(entry->value);
    } else {
        /* 动态表：索引从 62 开始映射到动态表索引 1 */
        size_t dyn_index = index - HPACK_STATIC_TABLE_SIZE;
        const hpack_entry_t *entry = hpack_dynamic_table_get(ctx, dyn_index);
        if (entry == NULL) {
            return -1;
        }
        *name = strdup(entry->name);
        *value = strdup(entry->value);
    }
    
    if (*name == NULL || *value == NULL) {
        free(*name);
        free(*value);
        *name = NULL;
        *value = NULL;
        return -1;
    }
    
    return 0;
}

/**
 * 从索引获取头部名称（仅名称）
 * 
 * @param ctx HPACK 上下文
 * @param index 索引（1-based）
 * @param name 输出名称（需要调用者释放）
 * @return 0 成功，-1 失败
 */
static int hpack_get_indexed_name(hpack_context_t *ctx, size_t index, char **name) {
    if (index == 0) {
        return -1;
    }
    
    if (index <= HPACK_STATIC_TABLE_SIZE) {
        const hpack_static_entry_t *entry = hpack_static_table_get(index);
        if (entry == NULL) {
            return -1;
        }
        *name = strdup(entry->name);
    } else {
        size_t dyn_index = index - HPACK_STATIC_TABLE_SIZE;
        const hpack_entry_t *entry = hpack_dynamic_table_get(ctx, dyn_index);
        if (entry == NULL) {
            return -1;
        }
        *name = strdup(entry->name);
    }
    
    if (*name == NULL) {
        return -1;
    }
    
    return 0;
}

int hpack_decode(hpack_context_t *ctx, const uint8_t *data, size_t len, 
                 hpack_header_list_t *headers) {
    if (ctx == NULL || headers == NULL) {
        return -1;
    }
    
    /* 空数据是有效的（空头部块） */
    if (data == NULL || len == 0) {
        return 0;
    }
    
    size_t pos = 0;
    
    while (pos < len) {
        uint8_t byte = data[pos];
        char *name = NULL;
        char *value = NULL;
        int consumed;
        
        if (byte & 0x80) {
            /*
             * 索引头部字段表示 (RFC 7541 Section 6.1)
             * 格式: 1xxxxxxx
             * 从静态表或动态表中获取完整的头部字段
             */
            uint64_t index;
            consumed = hpack_decode_integer(data + pos, len - pos, 7, &index);
            if (consumed < 0) {
                return -1;
            }
            pos += consumed;
            
            if (index == 0) {
                return -1;  /* 索引 0 无效 */
            }
            
            if (hpack_get_indexed_header(ctx, (size_t)index, &name, &value) < 0) {
                return -1;
            }
            
        } else if ((byte & 0xC0) == 0x40) {
            /*
             * 带增量索引的字面头部字段 (RFC 7541 Section 6.2.1)
             * 格式: 01xxxxxx
             * 解码后添加到动态表
             */
            uint64_t index;
            consumed = hpack_decode_integer(data + pos, len - pos, 6, &index);
            if (consumed < 0) {
                return -1;
            }
            pos += consumed;
            
            if (index > 0) {
                /* 索引名称 */
                if (hpack_get_indexed_name(ctx, (size_t)index, &name) < 0) {
                    return -1;
                }
            } else {
                /* 字面名称 */
                consumed = hpack_decode_string(data + pos, len - pos, &name);
                if (consumed < 0) {
                    return -1;
                }
                pos += consumed;
            }
            
            /* 解码值 */
            consumed = hpack_decode_string(data + pos, len - pos, &value);
            if (consumed < 0) {
                free(name);
                return -1;
            }
            pos += consumed;
            
            /* 添加到动态表 */
            if (hpack_dynamic_table_add(ctx, name, value) < 0) {
                free(name);
                free(value);
                return -1;
            }
            
        } else if ((byte & 0xF0) == 0x00) {
            /*
             * 不带索引的字面头部字段 (RFC 7541 Section 6.2.2)
             * 格式: 0000xxxx
             * 不添加到动态表
             */
            uint64_t index;
            consumed = hpack_decode_integer(data + pos, len - pos, 4, &index);
            if (consumed < 0) {
                return -1;
            }
            pos += consumed;
            
            if (index > 0) {
                /* 索引名称 */
                if (hpack_get_indexed_name(ctx, (size_t)index, &name) < 0) {
                    return -1;
                }
            } else {
                /* 字面名称 */
                consumed = hpack_decode_string(data + pos, len - pos, &name);
                if (consumed < 0) {
                    return -1;
                }
                pos += consumed;
            }
            
            /* 解码值 */
            consumed = hpack_decode_string(data + pos, len - pos, &value);
            if (consumed < 0) {
                free(name);
                return -1;
            }
            pos += consumed;
            
            /* 不添加到动态表 */
            
        } else if ((byte & 0xF0) == 0x10) {
            /*
             * 永不索引的字面头部字段 (RFC 7541 Section 6.2.3)
             * 格式: 0001xxxx
             * 不添加到动态表，且标记为敏感数据
             */
            uint64_t index;
            consumed = hpack_decode_integer(data + pos, len - pos, 4, &index);
            if (consumed < 0) {
                return -1;
            }
            pos += consumed;
            
            if (index > 0) {
                /* 索引名称 */
                if (hpack_get_indexed_name(ctx, (size_t)index, &name) < 0) {
                    return -1;
                }
            } else {
                /* 字面名称 */
                consumed = hpack_decode_string(data + pos, len - pos, &name);
                if (consumed < 0) {
                    return -1;
                }
                pos += consumed;
            }
            
            /* 解码值 */
            consumed = hpack_decode_string(data + pos, len - pos, &value);
            if (consumed < 0) {
                free(name);
                return -1;
            }
            pos += consumed;
            
            /* 不添加到动态表 */
            
        } else if ((byte & 0xE0) == 0x20) {
            /*
             * 动态表大小更新 (RFC 7541 Section 6.3)
             * 格式: 001xxxxx
             */
            uint64_t new_size;
            consumed = hpack_decode_integer(data + pos, len - pos, 5, &new_size);
            if (consumed < 0) {
                return -1;
            }
            pos += consumed;
            
            /* 更新动态表大小 */
            if (hpack_context_resize(ctx, (size_t)new_size) < 0) {
                return -1;
            }
            
            /* 动态表大小更新不产生头部字段，继续下一个 */
            continue;
            
        } else {
            /* 未知的表示类型 */
            return -1;
        }
        
        /* 添加头部到列表 */
        if (hpack_header_list_add(headers, name, value) < 0) {
            free(name);
            free(value);
            return -1;
        }
        
        free(name);
        free(value);
    }
    
    return 0;
}

/*============================================================================
 * HPACK 整数编码 (RFC 7541 Section 5.1)
 *============================================================================*/

/**
 * 编码 HPACK 整数
 * 
 * @param value 要编码的整数值
 * @param prefix_bits 前缀位数 (1-8)
 * @param prefix_value 前缀字节的高位值（已设置的标志位）
 * @param buf 输出缓冲区
 * @param buf_size 缓冲区大小
 * @return 写入的字节数，失败返回 -1
 */
static int hpack_encode_integer(uint64_t value, int prefix_bits, uint8_t prefix_value,
                                uint8_t *buf, size_t buf_size) {
    if (buf == NULL || buf_size == 0 || prefix_bits < 1 || prefix_bits > 8) {
        return -1;
    }
    
    /* 计算前缀掩码 */
    uint8_t prefix_mask = (1 << prefix_bits) - 1;
    
    /* 如果值小于 2^N - 1，直接编码在前缀位中 */
    if (value < prefix_mask) {
        buf[0] = prefix_value | (uint8_t)value;
        return 1;
    }
    
    /* 否则，设置前缀位为全 1，然后编码剩余值 */
    buf[0] = prefix_value | prefix_mask;
    value -= prefix_mask;
    
    size_t pos = 1;
    while (value >= 128) {
        if (pos >= buf_size) {
            return -1;  /* 缓冲区不足 */
        }
        buf[pos++] = (uint8_t)((value & 0x7F) | 0x80);
        value >>= 7;
    }
    
    if (pos >= buf_size) {
        return -1;
    }
    buf[pos++] = (uint8_t)value;
    
    return (int)pos;
}

/*============================================================================
 * HPACK 字符串编码 (RFC 7541 Section 5.2)
 *============================================================================*/

/**
 * 编码 HPACK 字符串（使用原始编码，不使用 Huffman）
 * 
 * @param str 输入字符串
 * @param str_len 字符串长度
 * @param buf 输出缓冲区
 * @param buf_size 缓冲区大小
 * @return 写入的字节数，失败返回 -1
 */
static int hpack_encode_string(const char *str, size_t str_len,
                               uint8_t *buf, size_t buf_size) {
    if (str == NULL || buf == NULL) {
        return -1;
    }
    
    /* 编码字符串长度（7 位前缀，最高位为 0 表示原始编码） */
    int len_bytes = hpack_encode_integer(str_len, 7, 0x00, buf, buf_size);
    if (len_bytes < 0) {
        return -1;
    }
    
    /* 检查缓冲区是否足够存放字符串 */
    if ((size_t)len_bytes + str_len > buf_size) {
        return -1;
    }
    
    /* 复制字符串内容 */
    memcpy(buf + len_bytes, str, str_len);
    
    return len_bytes + (int)str_len;
}

/*============================================================================
 * HPACK 动态表查找
 *============================================================================*/

/**
 * 在动态表中查找头部字段
 * 
 * @param ctx HPACK 上下文
 * @param name 头部名称
 * @param value 头部值（可为 NULL 表示只匹配名称）
 * @return 匹配的索引（相对于完整索引空间，从 62 开始），未找到返回 0
 *         如果只匹配名称，返回第一个匹配名称的索引
 */
static size_t hpack_dynamic_table_find(hpack_context_t *ctx, const char *name, 
                                       const char *value) {
    if (ctx == NULL || name == NULL) {
        return 0;
    }
    
    size_t name_match = 0;  /* 记录第一个名称匹配的索引 */
    
    for (size_t i = 0; i < ctx->dynamic_table_count; i++) {
        if (strcmp(ctx->dynamic_table[i].name, name) == 0) {
            /* 名称匹配 */
            size_t full_index = HPACK_STATIC_TABLE_SIZE + i + 1;  /* 转换为完整索引 */
            
            if (name_match == 0) {
                name_match = full_index;
            }
            
            /* 如果提供了 value，检查完全匹配 */
            if (value != NULL && strcmp(ctx->dynamic_table[i].value, value) == 0) {
                return full_index;  /* 返回完全匹配的索引 */
            }
            
            /* 如果没有提供 value，返回第一个名称匹配 */
            if (value == NULL) {
                return full_index;
            }
        }
    }
    
    return name_match;
}

/*============================================================================
 * HPACK 编码主函数
 *============================================================================*/

int hpack_encode(hpack_context_t *ctx, const hpack_header_list_t *headers,
                 uint8_t *buf, size_t buf_size, size_t *out_len) {
    if (ctx == NULL || buf == NULL || out_len == NULL) {
        return -1;
    }
    
    /* 空头部列表是有效的 */
    if (headers == NULL || headers->count == 0) {
        *out_len = 0;
        return 0;
    }
    
    size_t pos = 0;
    
    for (size_t i = 0; i < headers->count; i++) {
        const char *name = headers->headers[i].name;
        const char *value = headers->headers[i].value;
        
        if (name == NULL || value == NULL) {
            return -1;
        }
        
        size_t name_len = strlen(name);
        size_t value_len = strlen(value);
        int written;
        
        /* 
         * 编码策略 (RFC 7541):
         * 1. 首先在静态表中查找完全匹配（名称 + 值）
         * 2. 然后在动态表中查找完全匹配
         * 3. 如果找到完全匹配，使用索引头部字段表示
         * 4. 如果只找到名称匹配，使用带增量索引的字面头部字段
         * 5. 如果没有匹配，使用带增量索引的字面头部字段（新名称）
         */
        
        /* 在静态表中查找 */
        size_t static_exact = hpack_static_table_find(name, value);
        size_t static_name = 0;
        
        /* 检查是否是完全匹配（静态表条目的值非空时才可能完全匹配） */
        if (static_exact > 0) {
            const hpack_static_entry_t *entry = hpack_static_table_get(static_exact);
            if (entry != NULL && entry->value[0] != '\0' && 
                strcmp(entry->value, value) == 0) {
                /* 完全匹配：使用索引头部字段表示 (RFC 7541 Section 6.1) */
                /* 格式: 1xxxxxxx */
                written = hpack_encode_integer(static_exact, 7, 0x80, 
                                               buf + pos, buf_size - pos);
                if (written < 0) {
                    return -1;
                }
                pos += written;
                continue;
            }
            /* 只是名称匹配 */
            static_name = static_exact;
        }
        
        /* 在动态表中查找 */
        size_t dynamic_exact = hpack_dynamic_table_find(ctx, name, value);
        size_t dynamic_name = 0;
        
        if (dynamic_exact > 0) {
            /* 检查是否是完全匹配 */
            size_t dyn_idx = dynamic_exact - HPACK_STATIC_TABLE_SIZE;
            const hpack_entry_t *entry = hpack_dynamic_table_get(ctx, dyn_idx);
            if (entry != NULL && strcmp(entry->value, value) == 0) {
                /* 完全匹配：使用索引头部字段表示 */
                written = hpack_encode_integer(dynamic_exact, 7, 0x80,
                                               buf + pos, buf_size - pos);
                if (written < 0) {
                    return -1;
                }
                pos += written;
                continue;
            }
            /* 只是名称匹配 */
            dynamic_name = dynamic_exact;
        }
        
        /* 
         * 没有完全匹配，使用带增量索引的字面头部字段 (RFC 7541 Section 6.2.1)
         * 格式: 01xxxxxx
         * 这会将头部添加到动态表
         */
        
        /* 确定使用哪个名称索引（优先使用静态表） */
        size_t name_index = static_name > 0 ? static_name : dynamic_name;
        
        if (name_index > 0) {
            /* 使用索引名称 */
            written = hpack_encode_integer(name_index, 6, 0x40,
                                           buf + pos, buf_size - pos);
            if (written < 0) {
                return -1;
            }
            pos += written;
        } else {
            /* 使用字面名称 */
            /* 首先写入前缀字节 (01000000 = 0x40) */
            if (pos >= buf_size) {
                return -1;
            }
            buf[pos++] = 0x40;
            
            /* 编码名称字符串 */
            written = hpack_encode_string(name, name_len, buf + pos, buf_size - pos);
            if (written < 0) {
                return -1;
            }
            pos += written;
        }
        
        /* 编码值字符串 */
        written = hpack_encode_string(value, value_len, buf + pos, buf_size - pos);
        if (written < 0) {
            return -1;
        }
        pos += written;
        
        /* 添加到动态表 */
        if (hpack_dynamic_table_add(ctx, name, value) < 0) {
            /* 动态表添加失败不应该导致编码失败 */
            /* 根据 RFC 7541，如果条目太大，表会被清空但编码继续 */
        }
    }
    
    *out_len = pos;
    return 0;
}

/*============================================================================
 * Huffman 编码表 (RFC 7541 Appendix B)
 * 每个条目包含: code (Huffman 编码), bits (编码位数)
 *============================================================================*/

typedef struct {
    uint32_t code;  /* Huffman 编码 */
    uint8_t bits;   /* 编码位数 */
} huffman_entry_t;

/* RFC 7541 Appendix B - Huffman Code Table */
static const huffman_entry_t huffman_table[257] = {
    /* 0x00 */ {0x1ff8, 13},
    /* 0x01 */ {0x7fffd8, 23},
    /* 0x02 */ {0xfffffe2, 28},
    /* 0x03 */ {0xfffffe3, 28},
    /* 0x04 */ {0xfffffe4, 28},
    /* 0x05 */ {0xfffffe5, 28},
    /* 0x06 */ {0xfffffe6, 28},
    /* 0x07 */ {0xfffffe7, 28},
    /* 0x08 */ {0xfffffe8, 28},
    /* 0x09 */ {0xffffea, 24},
    /* 0x0a */ {0x3ffffffc, 30},
    /* 0x0b */ {0xfffffe9, 28},
    /* 0x0c */ {0xfffffea, 28},
    /* 0x0d */ {0x3ffffffd, 30},
    /* 0x0e */ {0xfffffeb, 28},
    /* 0x0f */ {0xfffffec, 28},
    /* 0x10 */ {0xfffffed, 28},
    /* 0x11 */ {0xfffffee, 28},
    /* 0x12 */ {0xfffffef, 28},
    /* 0x13 */ {0xffffff0, 28},
    /* 0x14 */ {0xffffff1, 28},
    /* 0x15 */ {0xffffff2, 28},
    /* 0x16 */ {0x3ffffffe, 30},
    /* 0x17 */ {0xffffff3, 28},
    /* 0x18 */ {0xffffff4, 28},
    /* 0x19 */ {0xffffff5, 28},
    /* 0x1a */ {0xffffff6, 28},
    /* 0x1b */ {0xffffff7, 28},
    /* 0x1c */ {0xffffff8, 28},
    /* 0x1d */ {0xffffff9, 28},
    /* 0x1e */ {0xffffffa, 28},
    /* 0x1f */ {0xffffffb, 28},
    /* ' '  */ {0x14, 6},
    /* '!'  */ {0x3f8, 10},
    /* '"'  */ {0x3f9, 10},
    /* '#'  */ {0xffa, 12},
    /* '$'  */ {0x1ff9, 13},
    /* '%'  */ {0x15, 6},
    /* '&'  */ {0xf8, 8},
    /* '\'' */ {0x7fa, 11},
    /* '('  */ {0x3fa, 10},
    /* ')'  */ {0x3fb, 10},
    /* '*'  */ {0xf9, 8},
    /* '+'  */ {0x7fb, 11},
    /* ','  */ {0xfa, 8},
    /* '-'  */ {0x16, 6},
    /* '.'  */ {0x17, 6},
    /* '/'  */ {0x18, 6},
    /* '0'  */ {0x0, 5},
    /* '1'  */ {0x1, 5},
    /* '2'  */ {0x2, 5},
    /* '3'  */ {0x19, 6},
    /* '4'  */ {0x1a, 6},
    /* '5'  */ {0x1b, 6},
    /* '6'  */ {0x1c, 6},
    /* '7'  */ {0x1d, 6},
    /* '8'  */ {0x1e, 6},
    /* '9'  */ {0x1f, 6},
    /* ':'  */ {0x5c, 7},
    /* ';'  */ {0xfb, 8},
    /* '<'  */ {0x7ffc, 15},
    /* '='  */ {0x20, 6},
    /* '>'  */ {0xffb, 12},
    /* '?'  */ {0x3fc, 10},
    /* '@'  */ {0x1ffa, 13},
    /* 'A'  */ {0x21, 6},
    /* 'B'  */ {0x5d, 7},
    /* 'C'  */ {0x5e, 7},
    /* 'D'  */ {0x5f, 7},
    /* 'E'  */ {0x60, 7},
    /* 'F'  */ {0x61, 7},
    /* 'G'  */ {0x62, 7},
    /* 'H'  */ {0x63, 7},
    /* 'I'  */ {0x64, 7},
    /* 'J'  */ {0x65, 7},
    /* 'K'  */ {0x66, 7},
    /* 'L'  */ {0x67, 7},
    /* 'M'  */ {0x68, 7},
    /* 'N'  */ {0x69, 7},
    /* 'O'  */ {0x6a, 7},
    /* 'P'  */ {0x6b, 7},
    /* 'Q'  */ {0x6c, 7},
    /* 'R'  */ {0x6d, 7},
    /* 'S'  */ {0x6e, 7},
    /* 'T'  */ {0x6f, 7},
    /* 'U'  */ {0x70, 7},
    /* 'V'  */ {0x71, 7},
    /* 'W'  */ {0x72, 7},
    /* 'X'  */ {0xfc, 8},
    /* 'Y'  */ {0x73, 7},
    /* 'Z'  */ {0xfd, 8},
    /* '['  */ {0x1ffb, 13},
    /* '\\' */ {0x7fff0, 19},
    /* ']'  */ {0x1ffc, 13},
    /* '^'  */ {0x3ffc, 14},
    /* '_'  */ {0x22, 6},
    /* '`'  */ {0x7ffd, 15},
    /* 'a'  */ {0x3, 5},
    /* 'b'  */ {0x23, 6},
    /* 'c'  */ {0x4, 5},
    /* 'd'  */ {0x24, 6},
    /* 'e'  */ {0x5, 5},
    /* 'f'  */ {0x25, 6},
    /* 'g'  */ {0x26, 6},
    /* 'h'  */ {0x27, 6},
    /* 'i'  */ {0x6, 5},
    /* 'j'  */ {0x74, 7},
    /* 'k'  */ {0x75, 7},
    /* 'l'  */ {0x28, 6},
    /* 'm'  */ {0x29, 6},
    /* 'n'  */ {0x2a, 6},
    /* 'o'  */ {0x7, 5},
    /* 'p'  */ {0x2b, 6},
    /* 'q'  */ {0x76, 7},
    /* 'r'  */ {0x2c, 6},
    /* 's'  */ {0x8, 5},
    /* 't'  */ {0x9, 5},
    /* 'u'  */ {0x2d, 6},
    /* 'v'  */ {0x77, 7},
    /* 'w'  */ {0x78, 7},
    /* 'x'  */ {0x79, 7},
    /* 'y'  */ {0x7a, 7},
    /* 'z'  */ {0x7b, 7},
    /* '{'  */ {0x7ffe, 15},
    /* '|'  */ {0x7fc, 11},
    /* '}'  */ {0x3ffd, 14},
    /* '~'  */ {0x1ffd, 13},
    /* 0x7f */ {0xffffffc, 28},
    /* 0x80 */ {0xfffe6, 20},
    /* 0x81 */ {0x3fffd2, 22},
    /* 0x82 */ {0xfffe7, 20},
    /* 0x83 */ {0xfffe8, 20},
    /* 0x84 */ {0x3fffd3, 22},
    /* 0x85 */ {0x3fffd4, 22},
    /* 0x86 */ {0x3fffd5, 22},
    /* 0x87 */ {0x7fffd9, 23},
    /* 0x88 */ {0x3fffd6, 22},
    /* 0x89 */ {0x7fffda, 23},
    /* 0x8a */ {0x7fffdb, 23},
    /* 0x8b */ {0x7fffdc, 23},
    /* 0x8c */ {0x7fffdd, 23},
    /* 0x8d */ {0x7fffde, 23},
    /* 0x8e */ {0xffffeb, 24},
    /* 0x8f */ {0x7fffdf, 23},
    /* 0x90 */ {0xffffec, 24},
    /* 0x91 */ {0xffffed, 24},
    /* 0x92 */ {0x3fffd7, 22},
    /* 0x93 */ {0x7fffe0, 23},
    /* 0x94 */ {0xffffee, 24},
    /* 0x95 */ {0x7fffe1, 23},
    /* 0x96 */ {0x7fffe2, 23},
    /* 0x97 */ {0x7fffe3, 23},
    /* 0x98 */ {0x7fffe4, 23},
    /* 0x99 */ {0x1fffdc, 21},
    /* 0x9a */ {0x3fffd8, 22},
    /* 0x9b */ {0x7fffe5, 23},
    /* 0x9c */ {0x3fffd9, 22},
    /* 0x9d */ {0x7fffe6, 23},
    /* 0x9e */ {0x7fffe7, 23},
    /* 0x9f */ {0xffffef, 24},
    /* 0xa0 */ {0x3fffda, 22},
    /* 0xa1 */ {0x1fffdd, 21},
    /* 0xa2 */ {0xfffe9, 20},
    /* 0xa3 */ {0x3fffdb, 22},
    /* 0xa4 */ {0x3fffdc, 22},
    /* 0xa5 */ {0x7fffe8, 23},
    /* 0xa6 */ {0x7fffe9, 23},
    /* 0xa7 */ {0x1fffde, 21},
    /* 0xa8 */ {0x7fffea, 23},
    /* 0xa9 */ {0x3fffdd, 22},
    /* 0xaa */ {0x3fffde, 22},
    /* 0xab */ {0xfffff0, 24},
    /* 0xac */ {0x1fffdf, 21},
    /* 0xad */ {0x3fffdf, 22},
    /* 0xae */ {0x7fffeb, 23},
    /* 0xaf */ {0x7fffec, 23},
    /* 0xb0 */ {0x1fffe0, 21},
    /* 0xb1 */ {0x1fffe1, 21},
    /* 0xb2 */ {0x3fffe0, 22},
    /* 0xb3 */ {0x1fffe2, 21},
    /* 0xb4 */ {0x7fffed, 23},
    /* 0xb5 */ {0x3fffe1, 22},
    /* 0xb6 */ {0x7fffee, 23},
    /* 0xb7 */ {0x7fffef, 23},
    /* 0xb8 */ {0xfffea, 20},
    /* 0xb9 */ {0x3fffe2, 22},
    /* 0xba */ {0x3fffe3, 22},
    /* 0xbb */ {0x3fffe4, 22},
    /* 0xbc */ {0x7ffff0, 23},
    /* 0xbd */ {0x3fffe5, 22},
    /* 0xbe */ {0x3fffe6, 22},
    /* 0xbf */ {0x7ffff1, 23},
    /* 0xc0 */ {0x3ffffe0, 26},
    /* 0xc1 */ {0x3ffffe1, 26},
    /* 0xc2 */ {0xfffeb, 20},
    /* 0xc3 */ {0x7fff1, 19},
    /* 0xc4 */ {0x3fffe7, 22},
    /* 0xc5 */ {0x7ffff2, 23},
    /* 0xc6 */ {0x3fffe8, 22},
    /* 0xc7 */ {0x1ffffec, 25},
    /* 0xc8 */ {0x3ffffe2, 26},
    /* 0xc9 */ {0x3ffffe3, 26},
    /* 0xca */ {0x3ffffe4, 26},
    /* 0xcb */ {0x7ffffde, 27},
    /* 0xcc */ {0x7ffffdf, 27},
    /* 0xcd */ {0x3ffffe5, 26},
    /* 0xce */ {0xfffff1, 24},
    /* 0xcf */ {0x1ffffed, 25},
    /* 0xd0 */ {0x7fff2, 19},
    /* 0xd1 */ {0x1fffe3, 21},
    /* 0xd2 */ {0x3ffffe6, 26},
    /* 0xd3 */ {0x7ffffe0, 27},
    /* 0xd4 */ {0x7ffffe1, 27},
    /* 0xd5 */ {0x3ffffe7, 26},
    /* 0xd6 */ {0x7ffffe2, 27},
    /* 0xd7 */ {0xfffff2, 24},
    /* 0xd8 */ {0x1fffe4, 21},
    /* 0xd9 */ {0x1fffe5, 21},
    /* 0xda */ {0x3ffffe8, 26},
    /* 0xdb */ {0x3ffffe9, 26},
    /* 0xdc */ {0xffffffd, 28},
    /* 0xdd */ {0x7ffffe3, 27},
    /* 0xde */ {0x7ffffe4, 27},
    /* 0xdf */ {0x7ffffe5, 27},
    /* 0xe0 */ {0xfffec, 20},
    /* 0xe1 */ {0xfffff3, 24},
    /* 0xe2 */ {0xfffed, 20},
    /* 0xe3 */ {0x1fffe6, 21},
    /* 0xe4 */ {0x3fffe9, 22},
    /* 0xe5 */ {0x1fffe7, 21},
    /* 0xe6 */ {0x1fffe8, 21},
    /* 0xe7 */ {0x7ffff3, 23},
    /* 0xe8 */ {0x3fffea, 22},
    /* 0xe9 */ {0x3fffeb, 22},
    /* 0xea */ {0x1ffffee, 25},
    /* 0xeb */ {0x1ffffef, 25},
    /* 0xec */ {0xfffff4, 24},
    /* 0xed */ {0xfffff5, 24},
    /* 0xee */ {0x3ffffea, 26},
    /* 0xef */ {0x7ffff4, 23},
    /* 0xf0 */ {0x3ffffeb, 26},
    /* 0xf1 */ {0x7ffffe6, 27},
    /* 0xf2 */ {0x3ffffec, 26},
    /* 0xf3 */ {0x3ffffed, 26},
    /* 0xf4 */ {0x7ffffe7, 27},
    /* 0xf5 */ {0x7ffffe8, 27},
    /* 0xf6 */ {0x7ffffe9, 27},
    /* 0xf7 */ {0x7ffffea, 27},
    /* 0xf8 */ {0x7ffffeb, 27},
    /* 0xf9 */ {0xffffffe, 28},
    /* 0xfa */ {0x7ffffec, 27},
    /* 0xfb */ {0x7ffffed, 27},
    /* 0xfc */ {0x7ffffee, 27},
    /* 0xfd */ {0x7ffffef, 27},
    /* 0xfe */ {0x7fffff0, 27},
    /* 0xff */ {0x3ffffee, 26},
    /* EOS (256) */ {0x3fffffff, 30}
};

int hpack_huffman_decode(const uint8_t *data, size_t len, char *out, size_t out_size) {
    if (data == NULL || out == NULL || out_size == 0) {
        return -1;
    }
    
    /* 空输入返回空字符串 */
    if (len == 0) {
        out[0] = '\0';
        return 0;
    }
    
    size_t out_pos = 0;
    uint64_t bits = 0;      /* 当前累积的位（使用 64 位以支持 30 位编码） */
    int bits_count = 0;     /* 累积的位数 */
    
    for (size_t i = 0; i < len; i++) {
        bits = (bits << 8) | data[i];
        bits_count += 8;
        
        /* 尝试解码符号 */
        while (bits_count >= 5) {  /* 最短编码是 5 位 */
            int found = 0;
            
            /* 遍历 Huffman 表查找匹配 */
            for (int sym = 0; sym < 256; sym++) {
                uint8_t code_bits = huffman_table[sym].bits;
                
                if (code_bits > bits_count) {
                    continue;
                }
                
                /* 提取高位进行比较 */
                uint64_t mask = (1ULL << code_bits) - 1;
                uint64_t code = (bits >> (bits_count - code_bits)) & mask;
                
                if (code == huffman_table[sym].code) {
                    /* 找到匹配 */
                    if (out_pos >= out_size - 1) {
                        return -1;  /* 输出缓冲区不足 */
                    }
                    out[out_pos++] = (char)sym;
                    bits_count -= code_bits;
                    bits &= (1ULL << bits_count) - 1;  /* 清除已使用的位 */
                    found = 1;
                    break;
                }
            }
            
            if (!found) {
                /* 检查是否是 EOS 符号（用于填充） */
                if (bits_count <= 7) {
                    /* 剩余位应该是 EOS 前缀（全 1） */
                    uint64_t padding_mask = (1ULL << bits_count) - 1;
                    if ((bits & padding_mask) == padding_mask) {
                        /* 有效的 EOS 填充 */
                        break;
                    }
                }
                
                /* 如果剩余位不足以形成完整编码，等待更多数据 */
                if (i < len - 1) {
                    break;  /* 继续读取下一个字节 */
                }
                
                /* 最后一个字节，检查填充 */
                if (bits_count <= 7) {
                    uint64_t padding_mask = (1ULL << bits_count) - 1;
                    if ((bits & padding_mask) == padding_mask) {
                        break;  /* 有效填充 */
                    }
                }
                
                return -1;  /* 无效的 Huffman 编码 */
            }
        }
    }
    
    /* 检查剩余位是否为有效的 EOS 填充 */
    if (bits_count > 0 && bits_count <= 7) {
        uint64_t padding_mask = (1ULL << bits_count) - 1;
        if ((bits & padding_mask) != padding_mask) {
            return -1;  /* 无效的填充 */
        }
    } else if (bits_count > 7) {
        return -1;  /* 剩余位过多 */
    }
    
    out[out_pos] = '\0';
    return (int)out_pos;
}

int hpack_huffman_encode(const char *str, size_t len, uint8_t *out, 
                         size_t out_size, size_t *out_len) {
    if (str == NULL || out == NULL || out_len == NULL) {
        return -1;
    }
    
    /* 空字符串 */
    if (len == 0) {
        *out_len = 0;
        return 0;
    }
    
    size_t out_pos = 0;
    uint64_t bits = 0;      /* 累积的位（使用 64 位以避免溢出） */
    int bits_count = 0;     /* 累积的位数 */
    
    for (size_t i = 0; i < len; i++) {
        uint8_t sym = (uint8_t)str[i];
        uint32_t code = huffman_table[sym].code;
        uint8_t code_bits = huffman_table[sym].bits;
        
        /* 将编码添加到位缓冲区 */
        bits = (bits << code_bits) | code;
        bits_count += code_bits;
        
        /* 输出完整的字节 */
        while (bits_count >= 8) {
            if (out_pos >= out_size) {
                return -1;  /* 输出缓冲区不足 */
            }
            bits_count -= 8;
            out[out_pos++] = (uint8_t)(bits >> bits_count);
            bits &= (1ULL << bits_count) - 1;
        }
    }
    
    /* 处理剩余位：用 EOS 前缀（全 1）填充到字节边界 */
    if (bits_count > 0) {
        if (out_pos >= out_size) {
            return -1;  /* 输出缓冲区不足 */
        }
        /* 左移剩余位并用 1 填充 */
        int padding_bits = 8 - bits_count;
        bits = (bits << padding_bits) | ((1U << padding_bits) - 1);
        out[out_pos++] = (uint8_t)bits;
    }
    
    *out_len = out_pos;
    return 0;
}

hpack_header_list_t *hpack_header_list_create(void) {
    hpack_header_list_t *list = calloc(1, sizeof(hpack_header_list_t));
    if (list == NULL) {
        return NULL;
    }
    list->capacity = 16;
    list->headers = calloc(list->capacity, sizeof(hpack_header_t));
    if (list->headers == NULL) {
        free(list);
        return NULL;
    }
    return list;
}

void hpack_header_list_destroy(hpack_header_list_t *list) {
    if (list == NULL) {
        return;
    }
    hpack_header_list_clear(list);
    free(list->headers);
    free(list);
}

int hpack_header_list_add(hpack_header_list_t *list, const char *name, 
                          const char *value) {
    if (list == NULL || name == NULL || value == NULL) {
        return -1;
    }
    
    /* 扩容检查 */
    if (list->count >= list->capacity) {
        size_t new_capacity = list->capacity * 2;
        hpack_header_t *new_headers = realloc(list->headers, 
                                              new_capacity * sizeof(hpack_header_t));
        if (new_headers == NULL) {
            return -1;
        }
        list->headers = new_headers;
        list->capacity = new_capacity;
    }
    
    /* 复制名称和值 */
    list->headers[list->count].name = strdup(name);
    list->headers[list->count].value = strdup(value);
    if (list->headers[list->count].name == NULL || 
        list->headers[list->count].value == NULL) {
        free(list->headers[list->count].name);
        free(list->headers[list->count].value);
        return -1;
    }
    
    list->count++;
    return 0;
}

const char *hpack_header_list_get(const hpack_header_list_t *list, 
                                  const char *name) {
    if (list == NULL || name == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->headers[i].name, name) == 0) {
            return list->headers[i].value;
        }
    }
    return NULL;
}

void hpack_header_list_clear(hpack_header_list_t *list) {
    if (list == NULL) {
        return;
    }
    for (size_t i = 0; i < list->count; i++) {
        free(list->headers[i].name);
        free(list->headers[i].value);
    }
    list->count = 0;
}

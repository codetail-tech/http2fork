/**
 * @file hpack.h
 * @brief HPACK 头部压缩编解码接口
 * 
 * 本文件定义了 HPACK (HTTP/2 头部压缩) 的数据结构和函数接口。
 * 符合 RFC 7541 规范。
 */

#ifndef HPACK_H
#define HPACK_H

#include <stdint.h>
#include <stddef.h>

/*============================================================================
 * HPACK 常量
 *============================================================================*/

/** HPACK 静态表大小 */
#define HPACK_STATIC_TABLE_SIZE 61

/** HPACK 默认动态表大小 */
#define HPACK_DEFAULT_DYNAMIC_TABLE_SIZE 4096

/** 动态表条目开销（RFC 7541 Section 4.1） */
#define HPACK_ENTRY_OVERHEAD 32

/*============================================================================
 * 头部字段结构
 *============================================================================*/

/**
 * HTTP 头部字段
 */
typedef struct hpack_header {
    char *name;   /**< 头部名称 */
    char *value;  /**< 头部值 */
} hpack_header_t;

/**
 * HTTP 头部列表
 */
typedef struct hpack_header_list {
    hpack_header_t *headers;  /**< 头部数组 */
    size_t count;             /**< 当前头部数量 */
    size_t capacity;          /**< 数组容量 */
} hpack_header_list_t;

/*============================================================================
 * 动态表结构
 *============================================================================*/

/**
 * HPACK 动态表条目
 */
typedef struct hpack_entry {
    char *name;    /**< 头部名称 */
    char *value;   /**< 头部值 */
    size_t size;   /**< 条目大小 (name_len + value_len + 32) */
} hpack_entry_t;

/**
 * HPACK 上下文
 * 
 * 维护编码/解码所需的动态表状态。
 */
typedef struct hpack_context {
    hpack_entry_t *dynamic_table;     /**< 动态表条目数组 */
    size_t dynamic_table_count;       /**< 当前条目数量 */
    size_t dynamic_table_capacity;    /**< 数组容量 */
    size_t dynamic_table_size;        /**< 当前动态表大小（字节） */
    size_t dynamic_table_max_size;    /**< 动态表最大大小 */
} hpack_context_t;

/*============================================================================
 * 静态表结构
 *============================================================================*/

/**
 * HPACK 静态表条目
 */
typedef struct hpack_static_entry {
    const char *name;   /**< 头部名称 */
    const char *value;  /**< 头部值（可为空字符串） */
} hpack_static_entry_t;

/*============================================================================
 * 静态表函数
 *============================================================================*/

/**
 * 获取静态表条目（按索引）
 * 
 * @param index 索引（1-based，范围 1-61）
 * @return 静态表条目指针，索引无效返回 NULL
 */
const hpack_static_entry_t *hpack_static_table_get(size_t index);

/**
 * 在静态表中查找头部字段
 * 
 * @param name 头部名称
 * @param value 头部值（可为 NULL 表示只匹配名称）
 * @return 匹配的索引（1-based），未找到返回 0
 *         如果只匹配名称，返回第一个匹配名称的索引
 */
size_t hpack_static_table_find(const char *name, const char *value);

/*============================================================================
 * 上下文管理函数
 *============================================================================*/

/**
 * 创建 HPACK 上下文
 * 
 * @param max_size 动态表最大大小
 * @return 新创建的上下文，失败返回 NULL
 */
hpack_context_t *hpack_context_create(size_t max_size);

/**
 * 销毁 HPACK 上下文
 * 
 * @param ctx 要销毁的上下文
 */
void hpack_context_destroy(hpack_context_t *ctx);

/**
 * 调整动态表最大大小
 * 
 * @param ctx HPACK 上下文
 * @param new_max_size 新的最大大小
 * @return 0 成功，-1 失败
 */
int hpack_context_resize(hpack_context_t *ctx, size_t new_max_size);

/*============================================================================
 * 动态表操作函数（内部使用）
 *============================================================================*/

/**
 * 向动态表添加条目
 * 
 * 按照 RFC 7541，新条目添加到表的开头（索引 0）。
 * 如果添加后表大小超过最大值，从末尾驱逐旧条目。
 * 
 * @param ctx HPACK 上下文
 * @param name 头部名称
 * @param value 头部值
 * @return 0 成功，-1 失败
 */
int hpack_dynamic_table_add(hpack_context_t *ctx, const char *name, const char *value);

/**
 * 从动态表获取条目
 * 
 * 索引是相对于动态表的（从 1 开始）。
 * 在完整的 HPACK 索引空间中，动态表从索引 62 开始。
 * 
 * @param ctx HPACK 上下文
 * @param index 动态表内的索引（1-based）
 * @return 条目指针，索引无效返回 NULL
 */
const hpack_entry_t *hpack_dynamic_table_get(hpack_context_t *ctx, size_t index);

/**
 * 计算条目大小
 * 
 * 按照 RFC 7541 Section 4.1：size = name_len + value_len + 32
 * 
 * @param name 头部名称
 * @param value 头部值
 * @return 条目大小（字节）
 */
size_t hpack_entry_size(const char *name, const char *value);

/*============================================================================
 * 解码函数
 *============================================================================*/

/**
 * 解码 HPACK 编码的头部块
 * 
 * @param ctx HPACK 上下文
 * @param data 输入数据
 * @param len 数据长度
 * @param headers 输出头部列表
 * @return 0 成功，-1 失败
 */
int hpack_decode(hpack_context_t *ctx, const uint8_t *data, size_t len, 
                 hpack_header_list_t *headers);

/*============================================================================
 * 编码函数
 *============================================================================*/

/**
 * 编码头部列表为 HPACK 格式
 * 
 * @param ctx HPACK 上下文
 * @param headers 输入头部列表
 * @param buf 输出缓冲区
 * @param buf_size 缓冲区大小
 * @param out_len 输出实际写入的字节数
 * @return 0 成功，-1 失败
 */
int hpack_encode(hpack_context_t *ctx, const hpack_header_list_t *headers,
                 uint8_t *buf, size_t buf_size, size_t *out_len);

/*============================================================================
 * Huffman 编解码函数
 *============================================================================*/

/**
 * Huffman 解码
 * 
 * @param data 输入 Huffman 编码数据
 * @param len 数据长度
 * @param out 输出缓冲区
 * @param out_size 输出缓冲区大小
 * @return 解码后的字符串长度，失败返回 -1
 */
int hpack_huffman_decode(const uint8_t *data, size_t len, char *out, size_t out_size);

/**
 * Huffman 编码
 * 
 * @param str 输入字符串
 * @param len 字符串长度
 * @param out 输出缓冲区
 * @param out_size 输出缓冲区大小
 * @param out_len 输出实际写入的字节数
 * @return 0 成功，-1 失败
 */
int hpack_huffman_encode(const char *str, size_t len, uint8_t *out, 
                         size_t out_size, size_t *out_len);

/*============================================================================
 * 头部列表操作函数
 *============================================================================*/

/**
 * 创建头部列表
 * 
 * @return 新创建的头部列表，失败返回 NULL
 */
hpack_header_list_t *hpack_header_list_create(void);

/**
 * 销毁头部列表
 * 
 * @param list 要销毁的头部列表
 */
void hpack_header_list_destroy(hpack_header_list_t *list);

/**
 * 向头部列表添加头部字段
 * 
 * @param list 头部列表
 * @param name 头部名称
 * @param value 头部值
 * @return 0 成功，-1 失败
 */
int hpack_header_list_add(hpack_header_list_t *list, const char *name, 
                          const char *value);

/**
 * 从头部列表获取头部值
 * 
 * @param list 头部列表
 * @param name 头部名称
 * @return 头部值，未找到返回 NULL
 */
const char *hpack_header_list_get(const hpack_header_list_t *list, 
                                  const char *name);

/**
 * 清空头部列表
 * 
 * @param list 头部列表
 */
void hpack_header_list_clear(hpack_header_list_t *list);

#endif /* HPACK_H */

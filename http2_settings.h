/**
 * @file http2_settings.h
 * @brief HTTP/2 SETTINGS 参数处理接口
 * 
 * 本文件定义了 HTTP/2 SETTINGS 帧的数据结构和处理函数接口。
 * 符合 RFC 7540 规范的 SETTINGS 参数定义。
 */

#ifndef HTTP2_SETTINGS_H
#define HTTP2_SETTINGS_H

#include "http2_types.h"

/*============================================================================
 * SETTINGS 默认值
 *============================================================================*/

/** 默认 HEADER_TABLE_SIZE */
#define HTTP2_DEFAULT_HEADER_TABLE_SIZE 4096

/** 默认 ENABLE_PUSH（本实现禁用） */
#define HTTP2_DEFAULT_ENABLE_PUSH 0

/** 默认 MAX_CONCURRENT_STREAMS（无限制） */
#define HTTP2_DEFAULT_MAX_CONCURRENT_STREAMS 100

/** 默认 INITIAL_WINDOW_SIZE */
#define HTTP2_DEFAULT_INITIAL_WINDOW_SIZE 65535

/** 默认 MAX_FRAME_SIZE */
#define HTTP2_DEFAULT_MAX_FRAME_SIZE 16384

/** 默认 MAX_HEADER_LIST_SIZE（无限制） */
#define HTTP2_DEFAULT_MAX_HEADER_LIST_SIZE 0xFFFFFFFF

/*============================================================================
 * SETTINGS 结构定义
 *============================================================================*/

/**
 * HTTP/2 SETTINGS 参数结构
 */
typedef struct http2_settings {
    uint32_t header_table_size;       /**< HPACK 动态表大小 */
    uint32_t enable_push;             /**< 是否启用服务器推送 */
    uint32_t max_concurrent_streams;  /**< 最大并发流数 */
    uint32_t initial_window_size;     /**< 初始窗口大小 */
    uint32_t max_frame_size;          /**< 最大帧大小 */
    uint32_t max_header_list_size;    /**< 最大头部列表大小 */
} http2_settings_t;

/*============================================================================
 * SETTINGS 操作函数
 *============================================================================*/

/**
 * 初始化默认设置
 * 
 * @param settings 要初始化的设置结构
 */
void http2_settings_init_defaults(http2_settings_t *settings);

/**
 * 解析 SETTINGS 帧载荷
 * 
 * @param payload 帧载荷数据
 * @param len 载荷长度
 * @param settings 输出设置结构（应先初始化为当前值）
 * @return 0 成功，-1 失败
 */
int http2_settings_parse(const uint8_t *payload, size_t len, 
                         http2_settings_t *settings);

/**
 * 验证设置参数
 * 
 * 验证参数值是否在 RFC 7540 规定的有效范围内。
 * 
 * @param settings 要验证的设置
 * @return 0 有效，错误码表示具体错误类型
 */
int http2_settings_validate(const http2_settings_t *settings);

/**
 * 序列化设置为 SETTINGS 帧载荷
 * 
 * @param settings 设置结构
 * @param buf 输出缓冲区
 * @param buf_size 缓冲区大小
 * @param out_len 输出实际写入的字节数
 * @return 0 成功，-1 失败
 */
int http2_settings_serialize(const http2_settings_t *settings, uint8_t *buf, 
                             size_t buf_size, size_t *out_len);

#endif /* HTTP2_SETTINGS_H */

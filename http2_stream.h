/**
 * @file http2_stream.h
 * @brief HTTP/2 流管理接口
 * 
 * 本文件定义了 HTTP/2 流的数据结构和管理函数接口。
 * 实现 HTTP/2 多路复用功能。
 */

#ifndef HTTP2_STREAM_H
#define HTTP2_STREAM_H

#include "http2_types.h"
#include "hpack.h"

/*============================================================================
 * 流结构定义
 *============================================================================*/

/**
 * HTTP/2 流结构
 * 
 * 表示单个 HTTP/2 流，承载一个请求/响应对。
 */
typedef struct http2_stream {
    uint32_t id;                        /**< 流 ID */
    stream_state_t state;               /**< 流状态 */
    int32_t send_window;                /**< 发送窗口大小 */
    int32_t recv_window;                /**< 接收窗口大小 */
    hpack_header_list_t *request_headers;  /**< 请求头部 */
    uint8_t *request_body;              /**< 请求体数据 */
    size_t request_body_len;            /**< 请求体长度 */
    size_t request_body_capacity;       /**< 请求体缓冲区容量 */
} http2_stream_t;

/*============================================================================
 * 流管理器结构定义
 *============================================================================*/

/**
 * 流管理器结构
 * 
 * 管理连接中的所有流。
 */
typedef struct stream_manager {
    http2_stream_t **streams;           /**< 流指针数组 */
    size_t stream_count;                /**< 当前流数量 */
    size_t stream_capacity;             /**< 数组容量 */
    uint32_t max_stream_id;             /**< 已接受的最大流 ID */
    uint32_t max_concurrent_streams;    /**< 最大并发流数 */
    int32_t initial_window_size;        /**< 初始窗口大小 */
} stream_manager_t;

/*============================================================================
 * 流管理器操作函数
 *============================================================================*/

/**
 * 创建流管理器
 * 
 * @param max_concurrent 最大并发流数
 * @param initial_window 初始窗口大小
 * @return 新创建的流管理器，失败返回 NULL
 */
stream_manager_t *stream_manager_create(uint32_t max_concurrent, 
                                        int32_t initial_window);

/**
 * 销毁流管理器
 * 
 * @param mgr 要销毁的流管理器
 */
void stream_manager_destroy(stream_manager_t *mgr);

/*============================================================================
 * 流操作函数
 *============================================================================*/

/**
 * 创建新流
 * 
 * @param mgr 流管理器
 * @param stream_id 流 ID
 * @return 新创建的流，失败返回 NULL
 */
http2_stream_t *stream_manager_create_stream(stream_manager_t *mgr, 
                                             uint32_t stream_id);

/**
 * 获取流
 * 
 * @param mgr 流管理器
 * @param stream_id 流 ID
 * @return 流指针，未找到返回 NULL
 */
http2_stream_t *stream_manager_get_stream(stream_manager_t *mgr, 
                                          uint32_t stream_id);

/**
 * 关闭流
 * 
 * @param mgr 流管理器
 * @param stream_id 流 ID
 * @return 0 成功，-1 失败
 */
int stream_manager_close_stream(stream_manager_t *mgr, uint32_t stream_id);

/**
 * 验证流 ID
 * 
 * 验证流 ID 是否有效（奇数且大于之前最大流 ID）。
 * 
 * @param mgr 流管理器
 * @param stream_id 要验证的流 ID
 * @return 0 有效，-1 无效
 */
int stream_manager_validate_stream_id(stream_manager_t *mgr, uint32_t stream_id);

/**
 * 获取活跃流数量
 * 
 * @param mgr 流管理器
 * @return 活跃流数量
 */
size_t stream_manager_active_count(stream_manager_t *mgr);

/*============================================================================
 * 流状态转换函数
 *============================================================================*/

/**
 * 处理收到 END_STREAM 标志
 * 
 * @param stream 流
 * @return 0 成功，-1 失败
 */
int stream_recv_end_stream(http2_stream_t *stream);

/**
 * 处理发送 END_STREAM 标志
 * 
 * @param stream 流
 * @return 0 成功，-1 失败
 */
int stream_send_end_stream(http2_stream_t *stream);

/**
 * 处理 RST_STREAM
 * 
 * @param stream 流
 * @return 0 成功，-1 失败
 */
int stream_reset(http2_stream_t *stream);

/*============================================================================
 * 流数据操作函数
 *============================================================================*/

/**
 * 向流追加请求体数据
 * 
 * @param stream 流
 * @param data 数据
 * @param len 数据长度
 * @return 0 成功，-1 失败
 */
int stream_append_request_body(http2_stream_t *stream, const uint8_t *data, 
                               size_t len);

#endif /* HTTP2_STREAM_H */

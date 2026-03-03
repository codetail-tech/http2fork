/**
 * @file http2_frame.h
 * @brief HTTP/2 帧解析与序列化接口
 * 
 * 本文件定义了 HTTP/2 帧的数据结构和解析/序列化函数接口。
 * 符合 RFC 7540 规范的帧格式。
 */

#ifndef HTTP2_FRAME_H
#define HTTP2_FRAME_H

#include "http2_types.h"

/*============================================================================
 * 前向声明
 *============================================================================*/

struct http2_connection;

/*============================================================================
 * 帧结构定义
 *============================================================================*/

/**
 * HTTP/2 帧结构
 * 
 * 帧格式:
 * +-----------------------------------------------+
 * |                 Length (24)                   |
 * +---------------+---------------+---------------+
 * |   Type (8)    |   Flags (8)   |
 * +-+-------------+---------------+---------------+
 * |R|                 Stream Identifier (31)      |
 * +=+=============================================+
 * |                   Frame Payload (0...)        |
 * +-----------------------------------------------+
 */
typedef struct http2_frame {
    uint32_t length;      /**< 24位载荷长度 */
    uint8_t type;         /**< 帧类型 */
    uint8_t flags;        /**< 帧标志 */
    uint32_t stream_id;   /**< 31位流标识符 */
    uint8_t *payload;     /**< 帧载荷（可为 NULL） */
} http2_frame_t;

/*============================================================================
 * 帧解析函数
 *============================================================================*/

/**
 * 解析帧头部
 * 
 * 从 9 字节数据中提取帧头部信息。
 * 
 * @param data 输入数据缓冲区（至少 9 字节）
 * @param frame 输出帧结构（仅填充头部字段，payload 设为 NULL）
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败
 */
int http2_frame_parse_header(const uint8_t *data, http2_frame_t *frame);

/**
 * 解析完整帧
 * 
 * 解析帧头部和载荷。调用者负责释放 frame->payload。
 * 
 * @param data 输入数据缓冲区
 * @param len 数据长度
 * @param frame 输出帧结构
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败，HTTP2_NEED_MORE_DATA 数据不足
 */
int http2_frame_parse(const uint8_t *data, size_t len, http2_frame_t *frame);

/*============================================================================
 * 帧序列化函数
 *============================================================================*/

/**
 * 计算帧序列化后的总大小
 * 
 * @param frame 帧结构
 * @return 序列化后的字节数（头部 + 载荷）
 */
size_t http2_frame_size(const http2_frame_t *frame);

/**
 * 序列化帧
 * 
 * 将帧结构序列化为符合 RFC 7540 规范的二进制格式。
 * 
 * @param frame 输入帧结构
 * @param buf 输出缓冲区
 * @param buf_size 缓冲区大小
 * @return 写入的字节数，失败返回 HTTP2_ERROR
 */
int http2_frame_serialize(const http2_frame_t *frame, uint8_t *buf, size_t buf_size);

/*============================================================================
 * 帧发送辅助函数
 *============================================================================*/

/**
 * 发送帧
 * 
 * @param conn HTTP/2 连接
 * @param frame 要发送的帧
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败
 */
int http2_send_frame(struct http2_connection *conn, const http2_frame_t *frame);

/**
 * 发送 SETTINGS 帧
 * 
 * @param conn HTTP/2 连接
 * @param ack 是否为 ACK 帧（1 = ACK，0 = 普通 SETTINGS）
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败
 */
int http2_send_settings(struct http2_connection *conn, int ack);

/**
 * 发送 GOAWAY 帧
 * 
 * @param conn HTTP/2 连接
 * @param last_stream_id 最后处理的流 ID
 * @param error_code 错误码
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败
 */
int http2_send_goaway(struct http2_connection *conn, uint32_t last_stream_id, 
                      uint32_t error_code);

/**
 * 发送 RST_STREAM 帧
 * 
 * @param conn HTTP/2 连接
 * @param stream_id 流 ID
 * @param error_code 错误码
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败
 */
int http2_send_rst_stream(struct http2_connection *conn, uint32_t stream_id, 
                          uint32_t error_code);

/**
 * 发送 PING 帧
 * 
 * @param conn HTTP/2 连接
 * @param data PING 载荷（8 字节）
 * @param ack 是否为 ACK 响应
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败
 */
int http2_send_ping(struct http2_connection *conn, const uint8_t *data, int ack);

/**
 * 发送 WINDOW_UPDATE 帧
 * 
 * @param conn HTTP/2 连接
 * @param stream_id 流 ID（0 表示连接级）
 * @param increment 窗口增量
 * @return HTTP2_SUCCESS 成功，HTTP2_ERROR 失败
 */
int http2_send_window_update(struct http2_connection *conn, uint32_t stream_id, 
                             uint32_t increment);

/*============================================================================
 * 帧内存管理
 *============================================================================*/

/**
 * 释放帧载荷内存
 * 
 * @param frame 帧结构
 */
void http2_frame_free_payload(http2_frame_t *frame);

#endif /* HTTP2_FRAME_H */

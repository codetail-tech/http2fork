/**
 * @file http2_connection.h
 * @brief HTTP/2 连接处理接口
 * 
 * 本文件定义了 HTTP/2 连接的数据结构和管理函数接口。
 * 实现连接生命周期管理和帧处理。
 */

#ifndef HTTP2_CONNECTION_H
#define HTTP2_CONNECTION_H

#include "http2_types.h"
#include "http2_settings.h"
#include "http2_stream.h"
#include "http2_flow.h"
#include "hpack.h"

/*============================================================================
 * 前向声明
 *============================================================================*/

struct http2_frame;

/*============================================================================
 * 连接结构定义
 *============================================================================*/

/**
 * HTTP/2 连接结构
 * 
 * 管理单个 HTTP/2 连接的所有状态。
 */
typedef struct http2_connection {
    int socket_fd;                    /**< 套接字文件描述符 */
    http2_settings_t local_settings;  /**< 本地设置 */
    http2_settings_t peer_settings;   /**< 对端设置 */
    hpack_context_t *hpack_encoder;   /**< HPACK 编码器上下文 */
    hpack_context_t *hpack_decoder;   /**< HPACK 解码器上下文 */
    stream_manager_t *stream_mgr;     /**< 流管理器 */
    flow_control_t *flow_ctrl;        /**< 流量控制器 */
    uint32_t last_stream_id;          /**< 最后处理的流 ID */
    int goaway_sent;                  /**< 是否已发送 GOAWAY */
    int preface_received;             /**< 是否已收到连接前言 */
    int settings_ack_received;        /**< 是否已收到 SETTINGS ACK */
} http2_connection_t;

/*============================================================================
 * 连接生命周期管理函数
 *============================================================================*/

/**
 * 创建 HTTP/2 连接
 * 
 * @param socket_fd 套接字文件描述符
 * @return 新创建的连接，失败返回 NULL
 */
http2_connection_t *http2_connection_create(int socket_fd);

/**
 * 销毁 HTTP/2 连接
 * 
 * @param conn 要销毁的连接
 */
void http2_connection_destroy(http2_connection_t *conn);

/**
 * 运行 HTTP/2 连接主循环
 * 
 * 处理连接前言、帧读取和分发。
 * 
 * @param conn HTTP/2 连接
 * @return 0 正常关闭，-1 错误
 */
int http2_connection_run(http2_connection_t *conn);

/*============================================================================
 * 连接前言处理函数
 *============================================================================*/

/**
 * 处理连接前言
 * 
 * 验证客户端发送的 24 字节魔数。
 * 
 * @param conn HTTP/2 连接
 * @return 0 成功，-1 失败
 */
int http2_handle_preface(http2_connection_t *conn);

/**
 * 发送初始 SETTINGS 帧
 * 
 * @param conn HTTP/2 连接
 * @return 0 成功，-1 失败
 */
int http2_send_initial_settings(http2_connection_t *conn);

/*============================================================================
 * 请求处理函数
 *============================================================================*/

/**
 * 处理 HEADERS 帧
 * 
 * 解析伪头部字段，验证必需字段，创建/管理流。
 * 
 * @param conn HTTP/2 连接
 * @param frame 收到的 HEADERS 帧
 * @return 0 成功，-1 失败
 */
int http2_handle_headers_frame(http2_connection_t *conn, const struct http2_frame *frame);

/**
 * 处理 DATA 帧
 * 
 * 收集请求体数据，处理 END_STREAM 标志。
 * 
 * @param conn HTTP/2 连接
 * @param frame 收到的 DATA 帧
 * @return 0 成功，-1 失败
 */
int http2_handle_data_frame(http2_connection_t *conn, const struct http2_frame *frame);

/**
 * 发送 HTTP/2 响应
 * 
 * 使用 HEADERS 帧发送响应头部，使用 DATA 帧发送响应体。
 * 
 * @param conn HTTP/2 连接
 * @param stream 目标流
 * @param status_code HTTP 状态码
 * @param content_type 内容类型（可为 NULL）
 * @param body 响应体数据（可为 NULL）
 * @param body_len 响应体长度
 * @return 0 成功，-1 失败
 */
int http2_send_response(http2_connection_t *conn, http2_stream_t *stream,
                        int status_code, const char *content_type,
                        const uint8_t *body, size_t body_len);

/**
 * 处理完整请求
 * 
 * 根据请求方法和路径，调用文件服务或 CGI 处理。
 * 
 * @param conn HTTP/2 连接
 * @param stream 包含请求信息的流
 * @return 0 成功，-1 失败
 */
int http2_process_request(http2_connection_t *conn, http2_stream_t *stream);

/*============================================================================
 * 错误处理函数
 *============================================================================*/

/**
 * 处理连接级错误
 * 
 * 发送 GOAWAY 帧并标记连接为关闭状态。
 * 
 * @param conn HTTP/2 连接
 * @param error_code 错误码
 */
void http2_handle_connection_error(http2_connection_t *conn, uint32_t error_code);

/**
 * 处理流级错误
 * 
 * 发送 RST_STREAM 帧关闭指定流。
 * 
 * @param conn HTTP/2 连接
 * @param stream_id 流 ID
 * @param error_code 错误码
 */
void http2_handle_stream_error(http2_connection_t *conn, uint32_t stream_id, 
                               uint32_t error_code);

/**
 * 验证 SETTINGS ACK 帧
 * 
 * 根据 RFC 7540 Section 6.5，带有 ACK 标志的 SETTINGS 帧
 * 载荷长度必须为 0，否则为 FRAME_SIZE_ERROR 连接错误。
 * 
 * @param frame SETTINGS 帧
 * @return HTTP2_SUCCESS 验证通过，HTTP2_FRAME_SIZE_ERROR 载荷非空
 */
int http2_validate_settings_ack(const struct http2_frame *frame);

/*============================================================================
 * 协议检测函数
 *============================================================================*/

/**
 * 检测协议类型
 * 
 * 根据接收到的数据判断使用的协议。
 * 
 * @param client 客户端套接字
 * @param buf 数据缓冲区
 * @param len 输入/输出数据长度
 * @return 协议类型
 */
protocol_type_t detect_protocol(int client, char *buf, size_t *len);

/**
 * 处理 h2c 协议升级
 * 
 * 发送 HTTP/1.1 101 Switching Protocols 响应。
 * 
 * @param client 客户端套接字
 * @return 0 成功，-1 失败
 */
int http2_send_upgrade_response(int client);

#endif /* HTTP2_CONNECTION_H */

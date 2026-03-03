/**
 * @file http2_flow.h
 * @brief HTTP/2 流量控制接口
 * 
 * 本文件定义了 HTTP/2 流量控制的数据结构和函数接口。
 * 实现连接级和流级的流量控制机制。
 */

#ifndef HTTP2_FLOW_H
#define HTTP2_FLOW_H

#include "http2_types.h"
#include "http2_stream.h"

/*============================================================================
 * 流量控制结构定义
 *============================================================================*/

/**
 * 流量控制器结构
 * 
 * 管理连接级的流量控制窗口。
 */
typedef struct flow_control {
    int32_t connection_send_window;  /**< 连接级发送窗口 */
    int32_t connection_recv_window;  /**< 连接级接收窗口 */
} flow_control_t;

/*============================================================================
 * 流量控制器管理函数
 *============================================================================*/

/**
 * 创建流量控制器
 * 
 * @param initial_window 初始窗口大小
 * @return 新创建的流量控制器，失败返回 NULL
 */
flow_control_t *flow_control_create(int32_t initial_window);

/**
 * 销毁流量控制器
 * 
 * @param fc 要销毁的流量控制器
 */
void flow_control_destroy(flow_control_t *fc);

/*============================================================================
 * 窗口操作函数
 *============================================================================*/

/**
 * 消耗发送窗口
 * 
 * 发送 DATA 帧时调用，减少连接级和流级发送窗口。
 * 
 * @param fc 流量控制器
 * @param stream 流（可为 NULL 表示仅更新连接级）
 * @param size 消耗的字节数
 * @return 0 成功，-1 失败（窗口不足）
 */
int flow_control_consume_send(flow_control_t *fc, http2_stream_t *stream, 
                              size_t size);

/**
 * 消耗接收窗口
 * 
 * 接收 DATA 帧时调用，减少连接级和流级接收窗口。
 * 
 * @param fc 流量控制器
 * @param stream 流（可为 NULL 表示仅更新连接级）
 * @param size 消耗的字节数
 * @return 0 成功，-1 失败
 */
int flow_control_consume_recv(flow_control_t *fc, http2_stream_t *stream, 
                              size_t size);

/**
 * 更新窗口大小
 * 
 * 收到 WINDOW_UPDATE 帧时调用。
 * 
 * @param fc 流量控制器
 * @param stream 流（可为 NULL 表示连接级更新）
 * @param increment 窗口增量
 * @return 0 成功，HTTP2_FLOW_CONTROL_ERROR 溢出
 */
int flow_control_update_window(flow_control_t *fc, http2_stream_t *stream, 
                               int32_t increment);

/**
 * 检查是否可以发送数据
 * 
 * @param fc 流量控制器
 * @param stream 流（可为 NULL 表示仅检查连接级）
 * @param size 要发送的字节数
 * @return 1 可以发送，0 不能发送
 */
int flow_control_can_send(flow_control_t *fc, http2_stream_t *stream, 
                          size_t size);

/**
 * 获取可发送的最大字节数
 * 
 * @param fc 流量控制器
 * @param stream 流（可为 NULL 表示仅考虑连接级）
 * @return 可发送的最大字节数
 */
size_t flow_control_available_window(flow_control_t *fc, http2_stream_t *stream);

#endif /* HTTP2_FLOW_H */

/**
 * @file http2_types.h
 * @brief HTTP/2 共享类型、常量和错误码定义
 * 
 * 本文件定义了 HTTP/2 协议实现所需的所有共享类型、常量和错误码。
 * 符合 RFC 7540 (HTTP/2) 规范。
 */

#ifndef HTTP2_TYPES_H
#define HTTP2_TYPES_H

#include <stdint.h>
#include <stddef.h>

/*============================================================================
 * HTTP/2 协议常量
 *============================================================================*/

/** HTTP/2 帧头部大小（字节） */
#define HTTP2_FRAME_HEADER_SIZE 9

/** HTTP/2 默认流量控制窗口大小（字节） */
#define HTTP2_DEFAULT_WINDOW_SIZE 65535

/** HTTP/2 最大流量控制窗口大小（2^31-1） */
#define HTTP2_MAX_WINDOW_SIZE 0x7FFFFFFF

/** HTTP/2 连接前言魔数 */
#define HTTP2_CONNECTION_PREFACE "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"

/** HTTP/2 连接前言长度 */
#define HTTP2_CONNECTION_PREFACE_LEN 24

/** HTTP/2 默认最大帧大小 */
#define HTTP2_DEFAULT_MAX_FRAME_SIZE 16384

/** HTTP/2 最小最大帧大小 */
#define HTTP2_MIN_MAX_FRAME_SIZE 16384

/** HTTP/2 最大最大帧大小 */
#define HTTP2_MAX_MAX_FRAME_SIZE 16777215

/** PING 帧载荷大小 */
#define HTTP2_PING_PAYLOAD_SIZE 8

/*============================================================================
 * HTTP/2 帧类型
 *============================================================================*/

/** HTTP/2 帧类型枚举 */
typedef enum {
    HTTP2_FRAME_DATA          = 0x0,  /**< DATA 帧 */
    HTTP2_FRAME_HEADERS       = 0x1,  /**< HEADERS 帧 */
    HTTP2_FRAME_PRIORITY      = 0x2,  /**< PRIORITY 帧 */
    HTTP2_FRAME_RST_STREAM    = 0x3,  /**< RST_STREAM 帧 */
    HTTP2_FRAME_SETTINGS      = 0x4,  /**< SETTINGS 帧 */
    HTTP2_FRAME_PUSH_PROMISE  = 0x5,  /**< PUSH_PROMISE 帧 */
    HTTP2_FRAME_PING          = 0x6,  /**< PING 帧 */
    HTTP2_FRAME_GOAWAY        = 0x7,  /**< GOAWAY 帧 */
    HTTP2_FRAME_WINDOW_UPDATE = 0x8,  /**< WINDOW_UPDATE 帧 */
    HTTP2_FRAME_CONTINUATION  = 0x9   /**< CONTINUATION 帧 */
} http2_frame_type_t;

/*============================================================================
 * HTTP/2 帧标志
 *============================================================================*/

/** END_STREAM 标志 - 表示流的最后一帧 */
#define HTTP2_FLAG_END_STREAM  0x01

/** END_HEADERS 标志 - 表示头部块的最后一帧 */
#define HTTP2_FLAG_END_HEADERS 0x04

/** PADDED 标志 - 表示帧包含填充 */
#define HTTP2_FLAG_PADDED      0x08

/** PRIORITY 标志 - 表示帧包含优先级信息 */
#define HTTP2_FLAG_PRIORITY    0x20

/** ACK 标志 - 用于 SETTINGS 和 PING 帧的确认 */
#define HTTP2_FLAG_ACK         0x01

/*============================================================================
 * HTTP/2 错误码
 *============================================================================*/

/** HTTP/2 错误码枚举 */
typedef enum {
    HTTP2_NO_ERROR            = 0x0,  /**< 正常关闭 */
    HTTP2_PROTOCOL_ERROR      = 0x1,  /**< 协议错误 */
    HTTP2_INTERNAL_ERROR      = 0x2,  /**< 内部错误 */
    HTTP2_FLOW_CONTROL_ERROR  = 0x3,  /**< 流量控制错误 */
    HTTP2_SETTINGS_TIMEOUT    = 0x4,  /**< SETTINGS 超时 */
    HTTP2_STREAM_CLOSED       = 0x5,  /**< 流已关闭 */
    HTTP2_FRAME_SIZE_ERROR    = 0x6,  /**< 帧大小错误 */
    HTTP2_REFUSED_STREAM      = 0x7,  /**< 拒绝流 */
    HTTP2_CANCEL              = 0x8,  /**< 取消 */
    HTTP2_COMPRESSION_ERROR   = 0x9,  /**< 压缩错误 */
    HTTP2_CONNECT_ERROR       = 0xa,  /**< 连接错误 */
    HTTP2_ENHANCE_YOUR_CALM   = 0xb,  /**< 请求过于频繁 */
    HTTP2_INADEQUATE_SECURITY = 0xc,  /**< 安全性不足 */
    HTTP2_HTTP_1_1_REQUIRED   = 0xd   /**< 需要 HTTP/1.1 */
} http2_error_code_t;

/*============================================================================
 * HTTP/2 SETTINGS 参数 ID
 *============================================================================*/

/** HTTP/2 SETTINGS 参数 ID 枚举 */
typedef enum {
    HTTP2_SETTINGS_HEADER_TABLE_SIZE      = 0x1,  /**< HPACK 动态表大小 */
    HTTP2_SETTINGS_ENABLE_PUSH            = 0x2,  /**< 启用服务器推送 */
    HTTP2_SETTINGS_MAX_CONCURRENT_STREAMS = 0x3,  /**< 最大并发流数 */
    HTTP2_SETTINGS_INITIAL_WINDOW_SIZE    = 0x4,  /**< 初始窗口大小 */
    HTTP2_SETTINGS_MAX_FRAME_SIZE         = 0x5,  /**< 最大帧大小 */
    HTTP2_SETTINGS_MAX_HEADER_LIST_SIZE   = 0x6   /**< 最大头部列表大小 */
} http2_settings_id_t;

/*============================================================================
 * 协议检测类型
 *============================================================================*/

/** 协议类型枚举 */
typedef enum {
    PROTO_HTTP1,           /**< HTTP/1.0 或 HTTP/1.1 */
    PROTO_HTTP2_DIRECT,    /**< 直接 HTTP/2 连接 */
    PROTO_HTTP2_UPGRADE    /**< 通过 Upgrade 升级到 HTTP/2 */
} protocol_type_t;

/*============================================================================
 * 流状态
 *============================================================================*/

/** HTTP/2 流状态枚举 */
typedef enum {
    STREAM_STATE_IDLE,              /**< 空闲状态 */
    STREAM_STATE_OPEN,              /**< 打开状态 */
    STREAM_STATE_HALF_CLOSED_LOCAL, /**< 本地半关闭 */
    STREAM_STATE_HALF_CLOSED_REMOTE,/**< 远程半关闭 */
    STREAM_STATE_CLOSED             /**< 关闭状态 */
} stream_state_t;

/*============================================================================
 * 返回值定义
 *============================================================================*/

/** 操作成功 */
#define HTTP2_SUCCESS 0

/** 操作失败 */
#define HTTP2_ERROR -1

/** 需要更多数据 */
#define HTTP2_NEED_MORE_DATA -2

#endif /* HTTP2_TYPES_H */

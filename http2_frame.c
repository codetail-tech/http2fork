/**
 * @file http2_frame.c
 * @brief HTTP/2 帧解析与序列化实现
 * 
 * 本文件实现 HTTP/2 帧的解析和序列化功能。
 * 符合 RFC 7540 规范的帧格式。
 */

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include "http2_frame.h"
#include "http2_connection.h"

/* 
 * 实现将在后续任务中完成:
 * - Task 2.1: http2_frame_parse_header
 * - Task 2.2: http2_frame_parse
 * - Task 2.3: http2_frame_serialize
 * - Task 9.5: http2_send_* 函数
 */

int http2_frame_parse_header(const uint8_t *data, http2_frame_t *frame) {
    /* 验证输入参数 */
    if (data == NULL || frame == NULL) {
        return HTTP2_ERROR;
    }
    
    /*
     * HTTP/2 帧头部格式 (9 字节):
     * +-----------------------------------------------+
     * |                 Length (24)                   |  bytes 0-2
     * +---------------+---------------+---------------+
     * |   Type (8)    |   Flags (8)   |                 bytes 3-4
     * +-+-------------+---------------+---------------+
     * |R|                 Stream Identifier (31)      |  bytes 5-8
     * +-+---------------------------------------------+
     * 
     * R: 保留位，必须忽略
     */
    
    /* 提取长度 (24位): 大端序，bytes 0-2 */
    frame->length = ((uint32_t)data[0] << 16) |
                    ((uint32_t)data[1] << 8)  |
                    ((uint32_t)data[2]);
    
    /* 提取类型 (8位): byte 3 */
    frame->type = data[3];
    
    /* 提取标志 (8位): byte 4 */
    frame->flags = data[4];
    
    /* 提取流 ID (31位): bytes 5-8，忽略最高位（保留位） */
    frame->stream_id = ((uint32_t)(data[5] & 0x7F) << 24) |  /* 忽略 R 位 */
                       ((uint32_t)data[6] << 16) |
                       ((uint32_t)data[7] << 8)  |
                       ((uint32_t)data[8]);
    
    /* 仅解析头部，载荷设为 NULL */
    frame->payload = NULL;
    
    return HTTP2_SUCCESS;
}

int http2_frame_parse(const uint8_t *data, size_t len, http2_frame_t *frame) {
    /* 验证输入参数 */
    if (data == NULL || frame == NULL) {
        return HTTP2_ERROR;
    }
    
    /* 检查是否有足够的数据来解析帧头部 */
    if (len < HTTP2_FRAME_HEADER_SIZE) {
        return HTTP2_NEED_MORE_DATA;
    }
    
    /* 解析帧头部 */
    int result = http2_frame_parse_header(data, frame);
    if (result != HTTP2_SUCCESS) {
        return HTTP2_ERROR;
    }
    
    /* 验证帧长度不超过 MAX_FRAME_SIZE (Requirements 2.4) */
    if (frame->length > HTTP2_DEFAULT_MAX_FRAME_SIZE) {
        return HTTP2_ERROR;  /* FRAME_SIZE_ERROR */
    }
    
    /* 计算完整帧所需的总字节数 */
    size_t total_frame_size = HTTP2_FRAME_HEADER_SIZE + frame->length;
    
    /* 检查是否有足够的数据来解析完整帧 */
    if (len < total_frame_size) {
        return HTTP2_NEED_MORE_DATA;
    }
    
    /* 
     * 处理未知帧类型 (Requirements 2.5):
     * 根据 RFC 7540，未知帧类型应当被忽略并继续处理。
     * 我们仍然解析它们，只是不做特殊处理。
     * 这允许协议扩展性。
     */
    
    /* 分配并复制载荷（如果有） */
    if (frame->length > 0) {
        frame->payload = (uint8_t *)malloc(frame->length);
        if (frame->payload == NULL) {
            return HTTP2_ERROR;  /* 内存分配失败 */
        }
        memcpy(frame->payload, data + HTTP2_FRAME_HEADER_SIZE, frame->length);
    } else {
        frame->payload = NULL;
    }
    
    return HTTP2_SUCCESS;
}

size_t http2_frame_size(const http2_frame_t *frame) {
    if (frame == NULL) {
        return 0;
    }
    return HTTP2_FRAME_HEADER_SIZE + frame->length;
}

int http2_frame_serialize(const http2_frame_t *frame, uint8_t *buf, size_t buf_size) {
    /* 验证输入参数 */
    if (frame == NULL || buf == NULL) {
        return HTTP2_ERROR;
    }
    
    /* 计算所需的总大小 */
    size_t total_size = http2_frame_size(frame);
    
    /* 检查缓冲区是否足够大 */
    if (buf_size < total_size) {
        return HTTP2_ERROR;
    }
    
    /* 验证帧长度不超过 24 位最大值 (2^24 - 1 = 16777215) */
    if (frame->length > 0xFFFFFF) {
        return HTTP2_ERROR;
    }
    
    /*
     * HTTP/2 帧头部格式 (9 字节, 大端序):
     * +-----------------------------------------------+
     * |                 Length (24)                   |  bytes 0-2
     * +---------------+---------------+---------------+
     * |   Type (8)    |   Flags (8)   |                 bytes 3-4
     * +-+-------------+---------------+---------------+
     * |R|                 Stream Identifier (31)      |  bytes 5-8
     * +-+---------------------------------------------+
     * 
     * R: 保留位，必须设为 0
     */
    
    /* 序列化长度 (24位): 大端序，bytes 0-2 */
    buf[0] = (uint8_t)((frame->length >> 16) & 0xFF);
    buf[1] = (uint8_t)((frame->length >> 8) & 0xFF);
    buf[2] = (uint8_t)(frame->length & 0xFF);
    
    /* 序列化类型 (8位): byte 3 */
    buf[3] = frame->type;
    
    /* 序列化标志 (8位): byte 4 */
    buf[4] = frame->flags;
    
    /* 序列化流 ID (31位): bytes 5-8，保留位设为 0 */
    buf[5] = (uint8_t)((frame->stream_id >> 24) & 0x7F);  /* 清除保留位 */
    buf[6] = (uint8_t)((frame->stream_id >> 16) & 0xFF);
    buf[7] = (uint8_t)((frame->stream_id >> 8) & 0xFF);
    buf[8] = (uint8_t)(frame->stream_id & 0xFF);
    
    /* 复制载荷（如果有） */
    if (frame->length > 0 && frame->payload != NULL) {
        memcpy(buf + HTTP2_FRAME_HEADER_SIZE, frame->payload, frame->length);
    }
    
    return (int)total_size;
}

int http2_send_frame(http2_connection_t *conn, const http2_frame_t *frame) {
    if (conn == NULL || frame == NULL) {
        return HTTP2_ERROR;
    }
    
    size_t total_size = http2_frame_size(frame);
    uint8_t *buf = (uint8_t *)malloc(total_size);
    if (buf == NULL) {
        return HTTP2_ERROR;
    }
    
    int serialized = http2_frame_serialize(frame, buf, total_size);
    if (serialized < 0) {
        free(buf);
        return HTTP2_ERROR;
    }
    
    /* Send all bytes */
    size_t sent = 0;
    while (sent < (size_t)serialized) {
        ssize_t n = send(conn->socket_fd, buf + sent, (size_t)serialized - sent, 0);
        if (n <= 0) {
            free(buf);
            return HTTP2_ERROR;
        }
        sent += (size_t)n;
    }
    
    free(buf);
    return HTTP2_SUCCESS;
}

int http2_send_settings(http2_connection_t *conn, int ack) {
    if (conn == NULL) {
        return HTTP2_ERROR;
    }
    
    http2_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTP2_FRAME_SETTINGS;
    frame.stream_id = 0;
    
    uint8_t payload[36]; /* 6 settings * 6 bytes each */
    
    if (ack) {
        /* ACK: empty payload with ACK flag */
        frame.flags = HTTP2_FLAG_ACK;
        frame.length = 0;
        frame.payload = NULL;
    } else {
        /* Serialize local settings as payload */
        size_t out_len = 0;
        if (http2_settings_serialize(&conn->local_settings, payload,
                                     sizeof(payload), &out_len) != 0) {
            return HTTP2_ERROR;
        }
        frame.length = (uint32_t)out_len;
        frame.payload = payload;
    }
    
    return http2_send_frame(conn, &frame);
}

int http2_send_goaway(http2_connection_t *conn, uint32_t last_stream_id, 
                      uint32_t error_code) {
    if (conn == NULL) {
        return HTTP2_ERROR;
    }
    
    /* GOAWAY payload: 4 bytes last_stream_id + 4 bytes error_code */
    uint8_t payload[8];
    payload[0] = (uint8_t)((last_stream_id >> 24) & 0x7F); /* clear reserved bit */
    payload[1] = (uint8_t)((last_stream_id >> 16) & 0xFF);
    payload[2] = (uint8_t)((last_stream_id >> 8) & 0xFF);
    payload[3] = (uint8_t)(last_stream_id & 0xFF);
    payload[4] = (uint8_t)((error_code >> 24) & 0xFF);
    payload[5] = (uint8_t)((error_code >> 16) & 0xFF);
    payload[6] = (uint8_t)((error_code >> 8) & 0xFF);
    payload[7] = (uint8_t)(error_code & 0xFF);
    
    http2_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTP2_FRAME_GOAWAY;
    frame.stream_id = 0;
    frame.length = 8;
    frame.payload = payload;
    
    return http2_send_frame(conn, &frame);
}

int http2_send_rst_stream(http2_connection_t *conn, uint32_t stream_id, 
                          uint32_t error_code) {
    if (conn == NULL) {
        return HTTP2_ERROR;
    }
    
    /* RST_STREAM payload: 4 bytes error_code */
    uint8_t payload[4];
    payload[0] = (uint8_t)((error_code >> 24) & 0xFF);
    payload[1] = (uint8_t)((error_code >> 16) & 0xFF);
    payload[2] = (uint8_t)((error_code >> 8) & 0xFF);
    payload[3] = (uint8_t)(error_code & 0xFF);
    
    http2_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTP2_FRAME_RST_STREAM;
    frame.stream_id = stream_id;
    frame.length = 4;
    frame.payload = payload;
    
    return http2_send_frame(conn, &frame);
}

int http2_send_ping(http2_connection_t *conn, const uint8_t *data, int ack) {
    if (conn == NULL || data == NULL) {
        return HTTP2_ERROR;
    }
    
    /* PING payload: exactly 8 bytes, copied from input */
    uint8_t payload[HTTP2_PING_PAYLOAD_SIZE];
    memcpy(payload, data, HTTP2_PING_PAYLOAD_SIZE);
    
    http2_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTP2_FRAME_PING;
    frame.flags = ack ? HTTP2_FLAG_ACK : 0;
    frame.stream_id = 0;
    frame.length = HTTP2_PING_PAYLOAD_SIZE;
    frame.payload = payload;
    
    return http2_send_frame(conn, &frame);
}

int http2_send_window_update(http2_connection_t *conn, uint32_t stream_id, 
                             uint32_t increment) {
    if (conn == NULL || increment == 0) {
        return HTTP2_ERROR;
    }
    
    /* WINDOW_UPDATE payload: 4 bytes increment (31-bit, reserved bit = 0) */
    uint8_t payload[4];
    payload[0] = (uint8_t)((increment >> 24) & 0x7F); /* clear reserved bit */
    payload[1] = (uint8_t)((increment >> 16) & 0xFF);
    payload[2] = (uint8_t)((increment >> 8) & 0xFF);
    payload[3] = (uint8_t)(increment & 0xFF);
    
    http2_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTP2_FRAME_WINDOW_UPDATE;
    frame.stream_id = stream_id;
    frame.length = 4;
    frame.payload = payload;
    
    return http2_send_frame(conn, &frame);
}

void http2_frame_free_payload(http2_frame_t *frame) {
    if (frame != NULL && frame->payload != NULL) {
        free(frame->payload);
        frame->payload = NULL;
    }
}

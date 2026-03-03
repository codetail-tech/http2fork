/**
 * @file http2_connection.c
 * @brief HTTP/2 连接处理实现
 * 
 * 本文件实现 HTTP/2 连接的管理功能。
 * 处理连接生命周期和帧分发。
 */

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "http2_connection.h"
#include "http2_frame.h"

/* 
 * 实现将在后续任务中完成:
 * - Task 9.1: 连接结构管理
 * - Task 9.2: 连接前言处理
 * - Task 9.4: 初始 SETTINGS 交换
 * - Task 11: 错误处理
 * - Task 12: 协议检测和升级
 * - Task 13: 主连接循环
 */

http2_connection_t *http2_connection_create(int socket_fd) {
    http2_connection_t *conn = calloc(1, sizeof(http2_connection_t));
    if (conn == NULL) {
        return NULL;
    }
    
    conn->socket_fd = socket_fd;
    
    /* 初始化本地设置 */
    http2_settings_init_defaults(&conn->local_settings);
    
    /* 初始化对端设置为默认值 */
    http2_settings_init_defaults(&conn->peer_settings);
    
    /* 创建 HPACK 上下文 */
    conn->hpack_encoder = hpack_context_create(
        conn->local_settings.header_table_size);
    conn->hpack_decoder = hpack_context_create(
        conn->peer_settings.header_table_size);
    if (conn->hpack_encoder == NULL || conn->hpack_decoder == NULL) {
        http2_connection_destroy(conn);
        return NULL;
    }
    
    /* 创建流管理器 */
    conn->stream_mgr = stream_manager_create(
        conn->local_settings.max_concurrent_streams,
        conn->local_settings.initial_window_size);
    if (conn->stream_mgr == NULL) {
        http2_connection_destroy(conn);
        return NULL;
    }
    
    /* 创建流量控制器 */
    conn->flow_ctrl = flow_control_create(
        conn->local_settings.initial_window_size);
    if (conn->flow_ctrl == NULL) {
        http2_connection_destroy(conn);
        return NULL;
    }
    
    return conn;
}

void http2_connection_destroy(http2_connection_t *conn) {
    if (conn == NULL) {
        return;
    }
    
    if (conn->hpack_encoder != NULL) {
        hpack_context_destroy(conn->hpack_encoder);
    }
    if (conn->hpack_decoder != NULL) {
        hpack_context_destroy(conn->hpack_decoder);
    }
    if (conn->stream_mgr != NULL) {
        stream_manager_destroy(conn->stream_mgr);
    }
    if (conn->flow_ctrl != NULL) {
        flow_control_destroy(conn->flow_ctrl);
    }
    
    free(conn);
}

/**
 * 从套接字读取指定字节数
 * 
 * @param fd 套接字文件描述符
 * @param buf 输出缓冲区
 * @param len 要读取的字节数
 * @return 0 成功，-1 失败/连接关闭
 */
static int recv_exact(int fd, uint8_t *buf, size_t len) {
    size_t total = 0;
    while (total < len) {
        ssize_t n = recv(fd, buf + total, len - total, 0);
        if (n <= 0) {
            return -1;
        }
        total += (size_t)n;
    }
    return 0;
}

/**
 * 读取一个完整的 HTTP/2 帧
 * 
 * @param conn HTTP/2 连接
 * @param frame 输出帧结构（调用者负责释放 payload）
 * @return 0 成功，-1 失败/连接关闭
 */
static int http2_read_frame(http2_connection_t *conn, http2_frame_t *frame) {
    uint8_t header_buf[HTTP2_FRAME_HEADER_SIZE];

    if (recv_exact(conn->socket_fd, header_buf, HTTP2_FRAME_HEADER_SIZE) != 0) {
        return -1;
    }

    if (http2_frame_parse_header(header_buf, frame) != HTTP2_SUCCESS) {
        return -1;
    }

    /* Validate frame size against peer's MAX_FRAME_SIZE */
    if (frame->length > conn->local_settings.max_frame_size) {
        http2_handle_connection_error(conn, HTTP2_FRAME_SIZE_ERROR);
        return -1;
    }

    if (frame->length > 0) {
        frame->payload = (uint8_t *)malloc(frame->length);
        if (frame->payload == NULL) {
            return -1;
        }
        if (recv_exact(conn->socket_fd, frame->payload, frame->length) != 0) {
            free(frame->payload);
            frame->payload = NULL;
            return -1;
        }
    } else {
        frame->payload = NULL;
    }

    return 0;
}

/**
 * 处理 SETTINGS 帧
 */
static int http2_handle_settings_frame(http2_connection_t *conn,
                                       const http2_frame_t *frame) {
    if (frame->stream_id != 0) {
        http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        return -1;
    }

    if (frame->flags & HTTP2_FLAG_ACK) {
        /* SETTINGS ACK */
        int v = http2_validate_settings_ack(frame);
        if (v != HTTP2_SUCCESS) {
            http2_handle_connection_error(conn, HTTP2_FRAME_SIZE_ERROR);
            return -1;
        }
        conn->settings_ack_received = 1;
        return 0;
    }

    /* Parse and apply peer settings */
    if (frame->length > 0 && frame->payload != NULL) {
        if (http2_settings_parse(frame->payload, frame->length,
                                 &conn->peer_settings) != 0) {
            http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
            return -1;
        }
        int validation = http2_settings_validate(&conn->peer_settings);
        if (validation != 0) {
            http2_handle_connection_error(conn, (uint32_t)validation);
            return -1;
        }
    }

    /* Send SETTINGS ACK */
    return http2_send_settings(conn, 1) == HTTP2_SUCCESS ? 0 : -1;
}

/**
 * 处理 PING 帧
 */
static int http2_handle_ping_frame(http2_connection_t *conn,
                                   const http2_frame_t *frame) {
    if (frame->stream_id != 0) {
        http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        return -1;
    }
    if (frame->length != HTTP2_PING_PAYLOAD_SIZE) {
        http2_handle_connection_error(conn, HTTP2_FRAME_SIZE_ERROR);
        return -1;
    }
    /* If it's already an ACK, nothing to do */
    if (frame->flags & HTTP2_FLAG_ACK) {
        return 0;
    }
    /* Send PING ACK with same payload */
    return http2_send_ping(conn, frame->payload, 1) == HTTP2_SUCCESS ? 0 : -1;
}

/**
 * 处理 WINDOW_UPDATE 帧
 */
static int http2_handle_window_update_frame(http2_connection_t *conn,
                                            const http2_frame_t *frame) {
    if (frame->length != 4 || frame->payload == NULL) {
        http2_handle_connection_error(conn, HTTP2_FRAME_SIZE_ERROR);
        return -1;
    }

    uint32_t increment = ((uint32_t)(frame->payload[0] & 0x7F) << 24) |
                         ((uint32_t)frame->payload[1] << 16) |
                         ((uint32_t)frame->payload[2] << 8) |
                         ((uint32_t)frame->payload[3]);

    if (increment == 0) {
        if (frame->stream_id == 0) {
            http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        } else {
            http2_handle_stream_error(conn, frame->stream_id, HTTP2_PROTOCOL_ERROR);
        }
        return -1;
    }

    http2_stream_t *stream = NULL;
    if (frame->stream_id != 0) {
        stream = stream_manager_get_stream(conn->stream_mgr, frame->stream_id);
    }

    int rc = flow_control_update_window(conn->flow_ctrl, stream, (int32_t)increment);
    if (rc != 0) {
        if (frame->stream_id == 0) {
            http2_handle_connection_error(conn, HTTP2_FLOW_CONTROL_ERROR);
        } else {
            http2_handle_stream_error(conn, frame->stream_id, HTTP2_FLOW_CONTROL_ERROR);
        }
        return -1;
    }
    return 0;
}

/**
 * 处理 RST_STREAM 帧
 */
static int http2_handle_rst_stream_frame(http2_connection_t *conn,
                                         const http2_frame_t *frame) {
    if (frame->stream_id == 0) {
        http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        return -1;
    }
    if (frame->length != 4) {
        http2_handle_connection_error(conn, HTTP2_FRAME_SIZE_ERROR);
        return -1;
    }
    stream_manager_close_stream(conn->stream_mgr, frame->stream_id);
    return 0;
}

/**
 * 处理 GOAWAY 帧
 */
static int http2_handle_goaway_frame(http2_connection_t *conn,
                                     const http2_frame_t *frame) {
    (void)frame;
    /* Peer wants to shut down - stop accepting new streams */
    conn->goaway_sent = 1;
    return -1; /* Signal to exit the loop */
}

/**
 * 分发帧到相应处理函数
 */
static int http2_dispatch_frame(http2_connection_t *conn,
                                const http2_frame_t *frame) {
    switch (frame->type) {
    case HTTP2_FRAME_DATA:
        return http2_handle_data_frame(conn, frame);
    case HTTP2_FRAME_HEADERS:
        return http2_handle_headers_frame(conn, frame);
    case HTTP2_FRAME_SETTINGS:
        return http2_handle_settings_frame(conn, frame);
    case HTTP2_FRAME_PING:
        return http2_handle_ping_frame(conn, frame);
    case HTTP2_FRAME_WINDOW_UPDATE:
        return http2_handle_window_update_frame(conn, frame);
    case HTTP2_FRAME_RST_STREAM:
        return http2_handle_rst_stream_frame(conn, frame);
    case HTTP2_FRAME_GOAWAY:
        return http2_handle_goaway_frame(conn, frame);
    case HTTP2_FRAME_PRIORITY:
        /* PRIORITY frames are advisory; ignore for simplicity */
        return 0;
    default:
        /* Unknown frame types: ignore per RFC 7540 Section 4.1 */
        return 0;
    }
}

int http2_connection_run(http2_connection_t *conn) {
    if (conn == NULL) {
        return -1;
    }

    /* Step 1: Handle connection preface (Requirement 1.1) */
    if (http2_handle_preface(conn) != 0) {
        fprintf(stderr, "HTTP/2: invalid connection preface\n");
        return -1;
    }

    /* Step 2: Send server's initial SETTINGS and process client SETTINGS
     * (Requirements 1.3, 1.4, 1.5) */
    if (http2_send_initial_settings(conn) != 0) {
        fprintf(stderr, "HTTP/2: initial SETTINGS exchange failed\n");
        return -1;
    }

    /* Step 3: Main frame processing loop */
    while (!conn->goaway_sent) {
        http2_frame_t frame;
        memset(&frame, 0, sizeof(frame));

        if (http2_read_frame(conn, &frame) != 0) {
            /* Connection closed or read error */
            break;
        }

        int rc = http2_dispatch_frame(conn, &frame);

        /* Free frame payload */
        http2_frame_free_payload(&frame);

        if (rc != 0) {
            /* For GOAWAY received, we already set goaway_sent */
            if (conn->goaway_sent) {
                break;
            }
            /* Stream-level errors don't kill the connection loop;
             * connection-level errors do (goaway_sent gets set). */
            if (conn->goaway_sent) {
                break;
            }
        }
    }

    /* Send GOAWAY with NO_ERROR if we haven't already */
    if (!conn->goaway_sent) {
        http2_handle_connection_error(conn, HTTP2_NO_ERROR);
    }

    return 0;
}

int http2_handle_preface(http2_connection_t *conn) {
    if (conn == NULL) {
        return -1;
    }
    
    /* Read 24-byte client connection preface magic */
    uint8_t buf[HTTP2_CONNECTION_PREFACE_LEN];
    size_t total_read = 0;
    
    while (total_read < HTTP2_CONNECTION_PREFACE_LEN) {
        ssize_t n = recv(conn->socket_fd, buf + total_read,
                         HTTP2_CONNECTION_PREFACE_LEN - total_read, 0);
        if (n <= 0) {
            return -1;
        }
        total_read += (size_t)n;
    }
    
    /* Validate magic string: "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n" */
    if (memcmp(buf, HTTP2_CONNECTION_PREFACE, HTTP2_CONNECTION_PREFACE_LEN) != 0) {
        return -1;
    }
    
    conn->preface_received = 1;
    return 0;
}

int http2_send_initial_settings(http2_connection_t *conn) {
    if (conn == NULL) {
        return -1;
    }
    
    /* Ensure ENABLE_PUSH is disabled (Requirement 7.6) */
    conn->local_settings.enable_push = 0;
    
    /* Send server's initial SETTINGS frame */
    if (http2_send_settings(conn, 0) != HTTP2_SUCCESS) {
        return -1;
    }
    
    /* Read client's initial SETTINGS frame */
    uint8_t header_buf[HTTP2_FRAME_HEADER_SIZE];
    size_t total_read = 0;
    
    while (total_read < HTTP2_FRAME_HEADER_SIZE) {
        ssize_t n = recv(conn->socket_fd, header_buf + total_read,
                         HTTP2_FRAME_HEADER_SIZE - total_read, 0);
        if (n <= 0) {
            return -1;
        }
        total_read += (size_t)n;
    }
    
    http2_frame_t frame;
    if (http2_frame_parse_header(header_buf, &frame) != HTTP2_SUCCESS) {
        return -1;
    }
    
    /* Must be a SETTINGS frame on stream 0 */
    if (frame.type != HTTP2_FRAME_SETTINGS || frame.stream_id != 0) {
        return -1;
    }
    
    /* If it's an ACK, that's not what we expect first */
    if (frame.flags & HTTP2_FLAG_ACK) {
        /* ACK with non-zero payload is an error */
        if (frame.length != 0) {
            return -1;
        }
        /* Received ACK for our settings - that's fine but we still need their settings */
        conn->settings_ack_received = 1;
        return 0;
    }
    
    /* Read the SETTINGS payload */
    if (frame.length > 0) {
        uint8_t *payload = (uint8_t *)malloc(frame.length);
        if (payload == NULL) {
            return -1;
        }
        
        total_read = 0;
        while (total_read < frame.length) {
            ssize_t n = recv(conn->socket_fd, payload + total_read,
                             frame.length - total_read, 0);
            if (n <= 0) {
                free(payload);
                return -1;
            }
            total_read += (size_t)n;
        }
        
        /* Parse and apply peer settings */
        if (http2_settings_parse(payload, frame.length, &conn->peer_settings) != 0) {
            free(payload);
            return -1;
        }
        free(payload);
        
        /* Validate peer settings */
        int validation = http2_settings_validate(&conn->peer_settings);
        if (validation != 0) {
            http2_handle_connection_error(conn, (uint32_t)validation);
            return -1;
        }
    }
    
    /* Send SETTINGS ACK */
    if (http2_send_settings(conn, 1) != HTTP2_SUCCESS) {
        return -1;
    }
    
    return 0;
}

/*============================================================================
 * Task 10.1: HEADERS 帧处理
 *============================================================================*/

int http2_handle_headers_frame(http2_connection_t *conn, const http2_frame_t *frame) {
    if (conn == NULL || frame == NULL) {
        return -1;
    }
    
    /* Stream ID must be non-zero for HEADERS frames */
    if (frame->stream_id == 0) {
        http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        return -1;
    }
    
    /* Client-initiated streams must use odd IDs */
    if ((frame->stream_id & 1) == 0) {
        http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        return -1;
    }
    
    /* Create or get the stream */
    http2_stream_t *stream = stream_manager_get_stream(conn->stream_mgr, 
                                                        frame->stream_id);
    if (stream == NULL) {
        /* New stream - create it */
        stream = stream_manager_create_stream(conn->stream_mgr, frame->stream_id);
        if (stream == NULL) {
            /* Could be concurrent limit or invalid ID */
            http2_handle_stream_error(conn, frame->stream_id, HTTP2_REFUSED_STREAM);
            return -1;
        }
    }
    
    /* Update last_stream_id */
    if (frame->stream_id > conn->last_stream_id) {
        conn->last_stream_id = frame->stream_id;
    }
    
    /* Decode HPACK headers from the frame payload */
    if (stream->request_headers == NULL) {
        stream->request_headers = hpack_header_list_create();
        if (stream->request_headers == NULL) {
            http2_handle_stream_error(conn, frame->stream_id, HTTP2_INTERNAL_ERROR);
            return -1;
        }
    }
    
    if (frame->payload != NULL && frame->length > 0) {
        if (hpack_decode(conn->hpack_decoder, frame->payload, frame->length,
                         stream->request_headers) != 0) {
            http2_handle_connection_error(conn, HTTP2_COMPRESSION_ERROR);
            return -1;
        }
    }
    
    /* Validate required pseudo-headers (Requirements 5.1, 5.2) */
    const char *method = hpack_header_list_get(stream->request_headers, ":method");
    const char *path = hpack_header_list_get(stream->request_headers, ":path");
    const char *scheme = hpack_header_list_get(stream->request_headers, ":scheme");
    
    if (method == NULL || path == NULL || scheme == NULL) {
        /* Missing required pseudo-headers - send 400 Bad Request */
        http2_send_response(conn, stream, 400, "text/html",
                           (const uint8_t *)"<html><body><p>Bad Request: missing required pseudo-headers</p></body></html>", 75);
        return -1;
    }
    
    /* Handle END_STREAM flag */
    if (frame->flags & HTTP2_FLAG_END_STREAM) {
        stream_recv_end_stream(stream);
        /* Request is complete (e.g., GET with no body), process it */
        http2_process_request(conn, stream);
    }
    
    return 0;
}

/*============================================================================
 * Task 10.2: DATA 帧处理
 *============================================================================*/

int http2_handle_data_frame(http2_connection_t *conn, const http2_frame_t *frame) {
    if (conn == NULL || frame == NULL) {
        return -1;
    }
    
    /* DATA frames must have non-zero stream ID */
    if (frame->stream_id == 0) {
        http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        return -1;
    }
    
    /* Get the stream */
    http2_stream_t *stream = stream_manager_get_stream(conn->stream_mgr,
                                                        frame->stream_id);
    if (stream == NULL) {
        http2_handle_connection_error(conn, HTTP2_PROTOCOL_ERROR);
        return -1;
    }
    
    /* Stream must be in a state that can receive data */
    if (stream->state != STREAM_STATE_OPEN &&
        stream->state != STREAM_STATE_HALF_CLOSED_LOCAL) {
        http2_handle_stream_error(conn, frame->stream_id, HTTP2_STREAM_CLOSED);
        return -1;
    }
    
    /* Consume receive flow control window */
    if (frame->length > 0) {
        if (flow_control_consume_recv(conn->flow_ctrl, stream, frame->length) != 0) {
            http2_handle_connection_error(conn, HTTP2_FLOW_CONTROL_ERROR);
            return -1;
        }
    }
    
    /* Append payload data to stream request body */
    if (frame->payload != NULL && frame->length > 0) {
        if (stream_append_request_body(stream, frame->payload, frame->length) != 0) {
            http2_handle_stream_error(conn, frame->stream_id, HTTP2_INTERNAL_ERROR);
            return -1;
        }
    }
    
    /* Handle END_STREAM flag */
    if (frame->flags & HTTP2_FLAG_END_STREAM) {
        stream_recv_end_stream(stream);
        /* Request is complete, process it */
        http2_process_request(conn, stream);
    }
    
    return 0;
}

/*============================================================================
 * Task 10.3: 响应发送
 *============================================================================*/

int http2_send_response(http2_connection_t *conn, http2_stream_t *stream,
                        int status_code, const char *content_type,
                        const uint8_t *body, size_t body_len) {
    if (conn == NULL || stream == NULL) {
        return -1;
    }
    
    /* Build response header list with :status pseudo-header */
    hpack_header_list_t *resp_headers = hpack_header_list_create();
    if (resp_headers == NULL) {
        return -1;
    }
    
    /* Add :status pseudo-header */
    char status_str[16];
    snprintf(status_str, sizeof(status_str), "%d", status_code);
    hpack_header_list_add(resp_headers, ":status", status_str);
    
    /* Add content-type if provided */
    if (content_type != NULL) {
        hpack_header_list_add(resp_headers, "content-type", content_type);
    }
    
    /* Add content-length */
    if (body != NULL && body_len > 0) {
        char len_str[32];
        snprintf(len_str, sizeof(len_str), "%zu", body_len);
        hpack_header_list_add(resp_headers, "content-length", len_str);
    }
    
    /* Encode headers using HPACK */
    uint8_t hpack_buf[8192];
    size_t hpack_len = 0;
    if (hpack_encode(conn->hpack_encoder, resp_headers, hpack_buf,
                     sizeof(hpack_buf), &hpack_len) != 0) {
        hpack_header_list_destroy(resp_headers);
        return -1;
    }
    hpack_header_list_destroy(resp_headers);
    
    /* Send HEADERS frame with END_HEADERS flag */
    http2_frame_t headers_frame;
    memset(&headers_frame, 0, sizeof(headers_frame));
    headers_frame.type = HTTP2_FRAME_HEADERS;
    headers_frame.stream_id = stream->id;
    headers_frame.flags = HTTP2_FLAG_END_HEADERS;
    headers_frame.length = (uint32_t)hpack_len;
    headers_frame.payload = hpack_buf;
    
    /* If no body, set END_STREAM on the HEADERS frame */
    if (body == NULL || body_len == 0) {
        headers_frame.flags |= HTTP2_FLAG_END_STREAM;
    }
    
    if (http2_send_frame(conn, &headers_frame) != HTTP2_SUCCESS) {
        return -1;
    }
    
    /* Send DATA frame(s) with body if present */
    if (body != NULL && body_len > 0) {
        size_t max_frame_size = conn->peer_settings.max_frame_size;
        size_t offset = 0;
        
        while (offset < body_len) {
            size_t chunk_size = body_len - offset;
            if (chunk_size > max_frame_size) {
                chunk_size = max_frame_size;
            }
            
            /* Check flow control before sending */
            size_t available = flow_control_available_window(conn->flow_ctrl, stream);
            if (available == 0) {
                /* Window exhausted - for simplicity, send what we can */
                break;
            }
            if (chunk_size > available) {
                chunk_size = available;
            }
            
            /* Consume send flow control window */
            flow_control_consume_send(conn->flow_ctrl, stream, chunk_size);
            
            http2_frame_t data_frame;
            memset(&data_frame, 0, sizeof(data_frame));
            data_frame.type = HTTP2_FRAME_DATA;
            data_frame.stream_id = stream->id;
            data_frame.length = (uint32_t)chunk_size;
            data_frame.payload = (uint8_t *)(body + offset);
            
            /* Set END_STREAM on the last DATA frame */
            if (offset + chunk_size >= body_len) {
                data_frame.flags = HTTP2_FLAG_END_STREAM;
            }
            
            if (http2_send_frame(conn, &data_frame) != HTTP2_SUCCESS) {
                return -1;
            }
            
            offset += chunk_size;
        }
    }
    
    /* Update stream state */
    stream_send_end_stream(stream);
    
    return 0;
}

/*============================================================================
 * Task 10.4: 请求处理与文件服务/CGI 集成
 *============================================================================*/

/**
 * 读取文件内容到缓冲区
 * 
 * @param filename 文件路径
 * @param out_buf 输出缓冲区指针（调用者负责释放）
 * @param out_len 输出文件长度
 * @return 0 成功，-1 失败
 */
static int read_file_content(const char *filename, uint8_t **out_buf, size_t *out_len) {
    FILE *fp = fopen(filename, "rb");
    if (fp == NULL) {
        return -1;
    }
    
    /* Get file size */
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    
    if (file_size < 0) {
        fclose(fp);
        return -1;
    }
    
    uint8_t *buf = (uint8_t *)malloc((size_t)file_size);
    if (buf == NULL) {
        fclose(fp);
        return -1;
    }
    
    size_t read_len = fread(buf, 1, (size_t)file_size, fp);
    fclose(fp);
    
    *out_buf = buf;
    *out_len = read_len;
    return 0;
}

/**
 * 执行 CGI 脚本并收集输出（HTTP/2 版本）
 * 
 * @param cgi_path CGI 脚本路径
 * @param method 请求方法
 * @param query_string 查询字符串
 * @param request_body 请求体
 * @param request_body_len 请求体长度
 * @param out_buf 输出缓冲区指针（调用者负责释放）
 * @param out_len 输出数据长度
 * @return 0 成功，-1 失败
 */
static int execute_cgi_h2(const char *cgi_path, const char *method,
                          const char *query_string,
                          const uint8_t *request_body, size_t request_body_len,
                          uint8_t **out_buf, size_t *out_len) {
    int cgi_output[2];
    int cgi_input[2];
    pid_t pid;
    int status;
    
    if (pipe(cgi_output) < 0) {
        return -1;
    }
    if (pipe(cgi_input) < 0) {
        close(cgi_output[0]);
        close(cgi_output[1]);
        return -1;
    }
    
    pid = fork();
    if (pid < 0) {
        close(cgi_output[0]);
        close(cgi_output[1]);
        close(cgi_input[0]);
        close(cgi_input[1]);
        return -1;
    }
    
    if (pid == 0) {
        /* Child: CGI script */
        char meth_env[255];
        char query_env[255];
        char length_env[255];
        
        dup2(cgi_output[1], STDOUT_FILENO);
        dup2(cgi_input[0], STDIN_FILENO);
        close(cgi_output[0]);
        close(cgi_input[1]);
        
        snprintf(meth_env, sizeof(meth_env), "REQUEST_METHOD=%s", method);
        putenv(meth_env);
        
        if (strcasecmp(method, "GET") == 0) {
            snprintf(query_env, sizeof(query_env), "QUERY_STRING=%s",
                     query_string ? query_string : "");
            putenv(query_env);
        } else {
            snprintf(length_env, sizeof(length_env), "CONTENT_LENGTH=%zu",
                     request_body_len);
            putenv(length_env);
        }
        
        execl(cgi_path, cgi_path, NULL);
        _exit(1);
    }
    
    /* Parent */
    close(cgi_output[1]);
    close(cgi_input[0]);
    
    /* Write request body to CGI stdin */
    if (strcasecmp(method, "POST") == 0 && request_body != NULL && request_body_len > 0) {
        write(cgi_input[1], request_body, request_body_len);
    }
    close(cgi_input[1]);
    
    /* Read CGI output */
    size_t buf_capacity = 4096;
    size_t buf_len = 0;
    uint8_t *buf = (uint8_t *)malloc(buf_capacity);
    if (buf == NULL) {
        close(cgi_output[0]);
        waitpid(pid, &status, 0);
        return -1;
    }
    
    ssize_t n;
    while ((n = read(cgi_output[0], buf + buf_len, buf_capacity - buf_len)) > 0) {
        buf_len += (size_t)n;
        if (buf_len >= buf_capacity) {
            buf_capacity *= 2;
            uint8_t *new_buf = (uint8_t *)realloc(buf, buf_capacity);
            if (new_buf == NULL) {
                free(buf);
                close(cgi_output[0]);
                waitpid(pid, &status, 0);
                return -1;
            }
            buf = new_buf;
        }
    }
    
    close(cgi_output[0]);
    waitpid(pid, &status, 0);
    
    *out_buf = buf;
    *out_len = buf_len;
    return 0;
}

/**
 * 根据文件扩展名获取 Content-Type
 */
static const char *get_content_type(const char *path) {
    const char *ext = strrchr(path, '.');
    if (ext == NULL) return "application/octet-stream";
    if (strcmp(ext, ".html") == 0 || strcmp(ext, ".htm") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0) return "text/css";
    if (strcmp(ext, ".js") == 0) return "application/javascript";
    if (strcmp(ext, ".json") == 0) return "application/json";
    if (strcmp(ext, ".png") == 0) return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".gif") == 0) return "image/gif";
    if (strcmp(ext, ".txt") == 0) return "text/plain";
    return "application/octet-stream";
}

int http2_process_request(http2_connection_t *conn, http2_stream_t *stream) {
    if (conn == NULL || stream == NULL || stream->request_headers == NULL) {
        return -1;
    }
    
    /* Extract :method and :path from request headers */
    const char *method = hpack_header_list_get(stream->request_headers, ":method");
    const char *req_path = hpack_header_list_get(stream->request_headers, ":path");
    
    if (method == NULL || req_path == NULL) {
        http2_send_response(conn, stream, 400, "text/html",
                           (const uint8_t *)"<html><body><p>Bad Request</p></body></html>", 43);
        return -1;
    }
    
    /* Build file path from :path (prepend "htdocs") */
    char filepath[512];
    
    /* Extract path without query string */
    char clean_path[256];
    strncpy(clean_path, req_path, sizeof(clean_path) - 1);
    clean_path[sizeof(clean_path) - 1] = '\0';
    
    char *query_string = strchr(clean_path, '?');
    if (query_string != NULL) {
        *query_string = '\0';
        query_string++;
    }
    
    snprintf(filepath, sizeof(filepath), "htdocs%s", clean_path);
    
    /* If path ends with '/', append index.html */
    size_t path_len = strlen(filepath);
    if (path_len > 0 && filepath[path_len - 1] == '/') {
        strncat(filepath, "index.html", sizeof(filepath) - path_len - 1);
    }
    
    /* Check if file exists */
    struct stat st;
    if (stat(filepath, &st) == -1) {
        /* 404 Not Found (Requirement 5.5) */
        const char *not_found_body = 
            "<html><head><title>Not Found</title></head>"
            "<body><p>The server could not fulfill your request because "
            "the resource specified is unavailable or nonexistent.</p>"
            "</body></html>";
        http2_send_response(conn, stream, 404, "text/html",
                           (const uint8_t *)not_found_body, strlen(not_found_body));
        return 0;
    }
    
    /* If it's a directory, append /index.html */
    if ((st.st_mode & S_IFMT) == S_IFDIR) {
        strncat(filepath, "/index.html", sizeof(filepath) - strlen(filepath) - 1);
        if (stat(filepath, &st) == -1) {
            const char *not_found_body = 
                "<html><head><title>Not Found</title></head>"
                "<body><p>The server could not fulfill your request because "
                "the resource specified is unavailable or nonexistent.</p>"
                "</body></html>";
            http2_send_response(conn, stream, 404, "text/html",
                               (const uint8_t *)not_found_body, strlen(not_found_body));
            return 0;
        }
    }
    
    /* Check if file is executable (CGI) */
    int is_cgi = ((st.st_mode & S_IXUSR) || (st.st_mode & S_IXGRP) || 
                  (st.st_mode & S_IXOTH));
    
    if (strcasecmp(method, "GET") == 0 && !is_cgi) {
        /* GET request: serve static file (Requirement 5.3) */
        uint8_t *file_buf = NULL;
        size_t file_len = 0;
        
        if (read_file_content(filepath, &file_buf, &file_len) != 0) {
            const char *err_body = "<html><body><p>Internal Server Error</p></body></html>";
            http2_send_response(conn, stream, 500, "text/html",
                               (const uint8_t *)err_body, strlen(err_body));
            return -1;
        }
        
        const char *ctype = get_content_type(filepath);
        http2_send_response(conn, stream, 200, ctype, file_buf, file_len);
        free(file_buf);
        return 0;
        
    } else if (strcasecmp(method, "POST") == 0 || is_cgi) {
        /* POST request or CGI: execute CGI script (Requirement 5.4) */
        uint8_t *cgi_output = NULL;
        size_t cgi_len = 0;
        
        if (execute_cgi_h2(filepath, method, query_string,
                           stream->request_body, stream->request_body_len,
                           &cgi_output, &cgi_len) != 0) {
            const char *err_body = "<html><body><p>CGI Execution Error</p></body></html>";
            http2_send_response(conn, stream, 500, "text/html",
                               (const uint8_t *)err_body, strlen(err_body));
            return -1;
        }
        
        http2_send_response(conn, stream, 200, "text/html", cgi_output, cgi_len);
        free(cgi_output);
        return 0;
        
    } else {
        /* Unsupported method */
        const char *err_body = "<html><body><p>Method Not Allowed</p></body></html>";
        http2_send_response(conn, stream, 405, "text/html",
                           (const uint8_t *)err_body, strlen(err_body));
        return 0;
    }
}

void http2_handle_connection_error(http2_connection_t *conn, uint32_t error_code) {
    if (conn == NULL) {
        return;
    }
    
    if (!conn->goaway_sent) {
        http2_send_goaway(conn, conn->last_stream_id, error_code);
        conn->goaway_sent = 1;
    }
}

void http2_handle_stream_error(http2_connection_t *conn, uint32_t stream_id, 
                               uint32_t error_code) {
    if (conn == NULL) {
        return;
    }
    
    http2_send_rst_stream(conn, stream_id, error_code);
    stream_manager_close_stream(conn->stream_mgr, stream_id);
}

int http2_validate_settings_ack(const http2_frame_t *frame) {
    if (frame == NULL) {
        return HTTP2_ERROR;
    }
    
    /* Per RFC 7540 Section 6.5: Receipt of a SETTINGS frame with the ACK flag
     * set and a length field value other than 0 MUST be treated as a connection
     * error of type FRAME_SIZE_ERROR. */
    if ((frame->flags & HTTP2_FLAG_ACK) && frame->length != 0) {
        return HTTP2_FRAME_SIZE_ERROR;
    }
    
    return HTTP2_SUCCESS;
}

protocol_type_t detect_protocol(int client, char *buf, size_t *len) {
    if (buf == NULL || len == NULL) {
        return PROTO_HTTP1;
    }

    /*
     * Step 1: Peek at the first bytes to check for HTTP/2 connection preface.
     * Use MSG_PEEK so data remains in the socket buffer.
     */
    ssize_t peeked = recv(client, buf, HTTP2_CONNECTION_PREFACE_LEN, MSG_PEEK);
    if (peeked <= 0) {
        *len = 0;
        return PROTO_HTTP1;
    }

    /* Check if the data matches the HTTP/2 connection preface magic string */
    if ((size_t)peeked >= HTTP2_CONNECTION_PREFACE_LEN &&
        memcmp(buf, HTTP2_CONNECTION_PREFACE, HTTP2_CONNECTION_PREFACE_LEN) == 0) {
        *len = (size_t)peeked;
        return PROTO_HTTP2_DIRECT;
    }

    /*
     * Step 2: Not a direct HTTP/2 connection. Read the request line and
     * headers to check for an HTTP/1.1 Upgrade: h2c request.
     * We read the full request headers (up to buffer capacity) to look
     * for the Upgrade header.
     */
    size_t buf_size = 1024;  /* Expected buffer size from caller */
    size_t total_read = 0;
    int found_end = 0;

    /* Read headers byte by byte using get_line-style approach,
     * but we can peek a larger chunk first */
    peeked = recv(client, buf, buf_size - 1, MSG_PEEK);
    if (peeked <= 0) {
        *len = 0;
        return PROTO_HTTP1;
    }
    total_read = (size_t)peeked;
    buf[total_read] = '\0';

    /* Check if we have the end of headers (\r\n\r\n) */
    if (strstr(buf, "\r\n\r\n") != NULL) {
        found_end = 1;
    }

    /*
     * Look for "Upgrade: h2c" header (case-insensitive).
     * Also verify this is an HTTP/1.1 request (not HTTP/1.0).
     */
    if (found_end || total_read > 0) {
        /* Check for HTTP/1.1 in the request line */
        char *first_line_end = strstr(buf, "\r\n");
        if (first_line_end != NULL) {
            size_t first_line_len = (size_t)(first_line_end - buf);
            /* Look for "HTTP/1.1" in the first line */
            char *http11 = NULL;
            for (size_t i = 0; i + 8 <= first_line_len; i++) {
                if (strncmp(buf + i, "HTTP/1.1", 8) == 0) {
                    http11 = buf + i;
                    break;
                }
            }

            if (http11 != NULL) {
                /* Search for "Upgrade:" header with "h2c" value */
                const char *search_pos = first_line_end + 2; /* Skip past first \r\n */
                while (*search_pos != '\0') {
                    /* Case-insensitive check for "Upgrade:" at start of header line */
                    if (strncasecmp(search_pos, "Upgrade:", 8) == 0) {
                        const char *value = search_pos + 8;
                        /* Skip whitespace */
                        while (*value == ' ' || *value == '\t') {
                            value++;
                        }
                        /* Check if value contains "h2c" */
                        if (strncasecmp(value, "h2c", 3) == 0) {
                            char next = value[3];
                            if (next == '\r' || next == '\n' || next == '\0' ||
                                next == ',' || next == ' ') {
                                *len = total_read;
                                return PROTO_HTTP2_UPGRADE;
                            }
                        }
                    }
                    /* Move to next line */
                    char *next_line = strstr((char *)search_pos, "\r\n");
                    if (next_line == NULL) {
                        break;
                    }
                    search_pos = next_line + 2;
                    /* Stop at end of headers */
                    if (*search_pos == '\r' || *search_pos == '\0') {
                        break;
                    }
                }
            }
        }
    }

    /* Default: HTTP/1.0 or HTTP/1.1 without upgrade */
    *len = total_read;
    return PROTO_HTTP1;
}

int http2_send_upgrade_response(int client) {
    const char *response = 
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Connection: Upgrade\r\n"
        "Upgrade: h2c\r\n"
        "\r\n";
    
    ssize_t sent = send(client, response, strlen(response), 0);
    return (sent > 0) ? 0 : -1;
}

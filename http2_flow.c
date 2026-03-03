/**
 * @file http2_flow.c
 * @brief HTTP/2 流量控制实现
 * 
 * 本文件实现 HTTP/2 流量控制功能。
 * 管理连接级和流级的流量控制窗口。
 */

#include <stdlib.h>
#include "http2_flow.h"

flow_control_t *flow_control_create(int32_t initial_window) {
    flow_control_t *fc = calloc(1, sizeof(flow_control_t));
    if (fc == NULL) {
        return NULL;
    }
    
    fc->connection_send_window = initial_window;
    fc->connection_recv_window = initial_window;
    
    return fc;
}

void flow_control_destroy(flow_control_t *fc) {
    free(fc);
}

int flow_control_consume_send(flow_control_t *fc, http2_stream_t *stream, 
                              size_t size) {
    if (fc == NULL || size == 0) {
        return 0;
    }

    int32_t sz = (int32_t)size;

    /* Check connection-level window */
    if (fc->connection_send_window < sz) {
        return -1;
    }

    /* Check stream-level window */
    if (stream != NULL && stream->send_window < sz) {
        return -1;
    }

    /* Consume connection-level window */
    fc->connection_send_window -= sz;

    /* Consume stream-level window */
    if (stream != NULL) {
        stream->send_window -= sz;
    }

    return 0;
}

int flow_control_consume_recv(flow_control_t *fc, http2_stream_t *stream, 
                              size_t size) {
    if (fc == NULL || size == 0) {
        return 0;
    }

    int32_t sz = (int32_t)size;

    /* Consume connection-level receive window */
    fc->connection_recv_window -= sz;

    /* Consume stream-level receive window */
    if (stream != NULL) {
        stream->recv_window -= sz;
    }

    return 0;
}

int flow_control_update_window(flow_control_t *fc, http2_stream_t *stream, 
                               int32_t increment) {
    if (fc == NULL || increment <= 0) {
        return -1;
    }

    if (stream != NULL) {
        /* Stream-level window update */
        int64_t new_window = (int64_t)stream->send_window + increment;
        if (new_window > HTTP2_MAX_WINDOW_SIZE) {
            return HTTP2_FLOW_CONTROL_ERROR;
        }
        stream->send_window = (int32_t)new_window;
    } else {
        /* Connection-level window update */
        int64_t new_window = (int64_t)fc->connection_send_window + increment;
        if (new_window > HTTP2_MAX_WINDOW_SIZE) {
            return HTTP2_FLOW_CONTROL_ERROR;
        }
        fc->connection_send_window = (int32_t)new_window;
    }

    return 0;
}

int flow_control_can_send(flow_control_t *fc, http2_stream_t *stream, 
                          size_t size) {
    if (fc == NULL) {
        return 0;
    }

    int32_t sz = (int32_t)size;

    /* Check connection-level window */
    if (fc->connection_send_window < sz) {
        return 0;
    }

    /* Check stream-level window */
    if (stream != NULL && stream->send_window < sz) {
        return 0;
    }

    return 1;
}

size_t flow_control_available_window(flow_control_t *fc, http2_stream_t *stream) {
    if (fc == NULL) {
        return 0;
    }
    
    int32_t conn_window = fc->connection_send_window;
    if (conn_window < 0) {
        return 0;
    }
    
    if (stream != NULL) {
        int32_t stream_window = stream->send_window;
        if (stream_window < 0) {
            return 0;
        }
        return (size_t)(conn_window < stream_window ? conn_window : stream_window);
    }
    
    return (size_t)conn_window;
}

/**
 * @file http2_stream.c
 * @brief HTTP/2 流管理实现
 * 
 * 本文件实现 HTTP/2 流的管理功能。
 * 实现多路复用和流状态机。
 */

#include <stdlib.h>
#include <string.h>
#include "http2_stream.h"

stream_manager_t *stream_manager_create(uint32_t max_concurrent, 
                                        int32_t initial_window) {
    stream_manager_t *mgr = calloc(1, sizeof(stream_manager_t));
    if (mgr == NULL) {
        return NULL;
    }
    
    mgr->max_concurrent_streams = max_concurrent;
    mgr->initial_window_size = initial_window;
    mgr->stream_capacity = 16;
    mgr->streams = calloc(mgr->stream_capacity, sizeof(http2_stream_t *));
    if (mgr->streams == NULL) {
        free(mgr);
        return NULL;
    }
    
    return mgr;
}

void stream_manager_destroy(stream_manager_t *mgr) {
    if (mgr == NULL) {
        return;
    }
    
    /* 释放所有流 */
    for (size_t i = 0; i < mgr->stream_count; i++) {
        if (mgr->streams[i] != NULL) {
            if (mgr->streams[i]->request_headers != NULL) {
                hpack_header_list_destroy(mgr->streams[i]->request_headers);
            }
            free(mgr->streams[i]->request_body);
            free(mgr->streams[i]);
        }
    }
    free(mgr->streams);
    free(mgr);
}

http2_stream_t *stream_manager_create_stream(stream_manager_t *mgr, 
                                             uint32_t stream_id) {
    if (mgr == NULL) {
        return NULL;
    }

    /* Validate stream ID */
    if (stream_manager_validate_stream_id(mgr, stream_id) != 0) {
        return NULL;
    }

    /* Check concurrent stream limit */
    if (stream_manager_active_count(mgr) >= mgr->max_concurrent_streams) {
        return NULL;
    }

    /* Grow streams array if needed */
    if (mgr->stream_count >= mgr->stream_capacity) {
        size_t new_capacity = mgr->stream_capacity * 2;
        http2_stream_t **new_streams = realloc(mgr->streams, 
                                               new_capacity * sizeof(http2_stream_t *));
        if (new_streams == NULL) {
            return NULL;
        }
        mgr->streams = new_streams;
        mgr->stream_capacity = new_capacity;
    }

    /* Allocate new stream */
    http2_stream_t *stream = calloc(1, sizeof(http2_stream_t));
    if (stream == NULL) {
        return NULL;
    }

    stream->id = stream_id;
    stream->state = STREAM_STATE_OPEN;
    stream->send_window = mgr->initial_window_size;
    stream->recv_window = mgr->initial_window_size;

    /* Update manager state */
    mgr->max_stream_id = stream_id;
    mgr->streams[mgr->stream_count] = stream;
    mgr->stream_count++;

    return stream;
}

http2_stream_t *stream_manager_get_stream(stream_manager_t *mgr, 
                                          uint32_t stream_id) {
    if (mgr == NULL) {
        return NULL;
    }
    
    for (size_t i = 0; i < mgr->stream_count; i++) {
        if (mgr->streams[i] != NULL && mgr->streams[i]->id == stream_id) {
            return mgr->streams[i];
        }
    }
    return NULL;
}

int stream_manager_close_stream(stream_manager_t *mgr, uint32_t stream_id) {
    http2_stream_t *stream = stream_manager_get_stream(mgr, stream_id);
    if (stream == NULL) {
        return -1;
    }
    stream->state = STREAM_STATE_CLOSED;
    return 0;
}

int stream_manager_validate_stream_id(stream_manager_t *mgr, uint32_t stream_id) {
    if (mgr == NULL) {
        return -1;
    }

    /* Stream ID must be non-zero */
    if (stream_id == 0) {
        return -1;
    }

    /* Client-initiated streams must use odd IDs */
    if ((stream_id & 1) == 0) {
        return -1;
    }

    /* Stream ID must be strictly greater than the last accepted stream ID */
    if (stream_id <= mgr->max_stream_id) {
        return -1;
    }

    return 0;
}

size_t stream_manager_active_count(stream_manager_t *mgr) {
    if (mgr == NULL) {
        return 0;
    }
    
    size_t count = 0;
    for (size_t i = 0; i < mgr->stream_count; i++) {
        if (mgr->streams[i] != NULL && 
            mgr->streams[i]->state != STREAM_STATE_CLOSED) {
            count++;
        }
    }
    return count;
}

int stream_recv_end_stream(http2_stream_t *stream) {
    if (stream == NULL) {
        return -1;
    }
    switch (stream->state) {
    case STREAM_STATE_OPEN:
        stream->state = STREAM_STATE_HALF_CLOSED_REMOTE;
        return 0;
    case STREAM_STATE_HALF_CLOSED_LOCAL:
        stream->state = STREAM_STATE_CLOSED;
        return 0;
    default:
        return -1;
    }
}

int stream_send_end_stream(http2_stream_t *stream) {
    if (stream == NULL) {
        return -1;
    }
    switch (stream->state) {
    case STREAM_STATE_OPEN:
        stream->state = STREAM_STATE_HALF_CLOSED_LOCAL;
        return 0;
    case STREAM_STATE_HALF_CLOSED_REMOTE:
        stream->state = STREAM_STATE_CLOSED;
        return 0;
    default:
        return -1;
    }
}

int stream_reset(http2_stream_t *stream) {
    if (stream == NULL) {
        return -1;
    }
    if (stream->state == STREAM_STATE_CLOSED) {
        return -1;
    }
    stream->state = STREAM_STATE_CLOSED;
    return 0;
}

int stream_append_request_body(http2_stream_t *stream, const uint8_t *data, 
                               size_t len) {
    if (stream == NULL || data == NULL || len == 0) {
        return -1;
    }
    
    /* 扩容检查 */
    size_t new_len = stream->request_body_len + len;
    if (new_len > stream->request_body_capacity) {
        size_t new_capacity = stream->request_body_capacity == 0 ? 
                              1024 : stream->request_body_capacity * 2;
        while (new_capacity < new_len) {
            new_capacity *= 2;
        }
        uint8_t *new_body = realloc(stream->request_body, new_capacity);
        if (new_body == NULL) {
            return -1;
        }
        stream->request_body = new_body;
        stream->request_body_capacity = new_capacity;
    }
    
    memcpy(stream->request_body + stream->request_body_len, data, len);
    stream->request_body_len = new_len;
    return 0;
}

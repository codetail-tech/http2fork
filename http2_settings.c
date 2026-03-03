/**
 * @file http2_settings.c
 * @brief HTTP/2 SETTINGS 参数处理实现
 * 
 * 本文件实现 HTTP/2 SETTINGS 帧的处理功能。
 * 符合 RFC 7540 规范的 SETTINGS 参数定义。
 */

#include <stdlib.h>
#include <string.h>
#include "http2_settings.h"

/* 
 * 实现将在后续任务中完成:
 * - Task 5.1: SETTINGS 默认值初始化
 * - Task 5.2: SETTINGS 帧解析和验证
 * - Task 5.3: SETTINGS 帧序列化
 */

void http2_settings_init_defaults(http2_settings_t *settings) {
    if (settings == NULL) {
        return;
    }
    
    settings->header_table_size = HTTP2_DEFAULT_HEADER_TABLE_SIZE;
    settings->enable_push = HTTP2_DEFAULT_ENABLE_PUSH;
    settings->max_concurrent_streams = HTTP2_DEFAULT_MAX_CONCURRENT_STREAMS;
    settings->initial_window_size = HTTP2_DEFAULT_INITIAL_WINDOW_SIZE;
    settings->max_frame_size = HTTP2_DEFAULT_MAX_FRAME_SIZE;
    settings->max_header_list_size = HTTP2_DEFAULT_MAX_HEADER_LIST_SIZE;
}

int http2_settings_parse(const uint8_t *payload, size_t len, 
                         http2_settings_t *settings) {
    /* Validate parameters */
    if (settings == NULL) {
        return -1;
    }
    
    /* Empty payload is valid (no settings to update) */
    if (payload == NULL && len == 0) {
        return 0;
    }
    
    if (payload == NULL && len > 0) {
        return -1;
    }
    
    /* SETTINGS payload must be a multiple of 6 bytes (2-byte ID + 4-byte value) */
    if (len % 6 != 0) {
        return -1;
    }
    
    /* Parse each setting */
    size_t offset = 0;
    while (offset < len) {
        /* Extract 2-byte identifier (big-endian) */
        uint16_t id = ((uint16_t)payload[offset] << 8) | payload[offset + 1];
        
        /* Extract 4-byte value (big-endian) */
        uint32_t value = ((uint32_t)payload[offset + 2] << 24) |
                         ((uint32_t)payload[offset + 3] << 16) |
                         ((uint32_t)payload[offset + 4] << 8) |
                         payload[offset + 5];
        
        /* Apply setting based on identifier */
        /* Unknown settings are ignored per RFC 7540 Section 6.5.2 */
        switch (id) {
            case HTTP2_SETTINGS_HEADER_TABLE_SIZE:
                settings->header_table_size = value;
                break;
            case HTTP2_SETTINGS_ENABLE_PUSH:
                settings->enable_push = value;
                break;
            case HTTP2_SETTINGS_MAX_CONCURRENT_STREAMS:
                settings->max_concurrent_streams = value;
                break;
            case HTTP2_SETTINGS_INITIAL_WINDOW_SIZE:
                settings->initial_window_size = value;
                break;
            case HTTP2_SETTINGS_MAX_FRAME_SIZE:
                settings->max_frame_size = value;
                break;
            case HTTP2_SETTINGS_MAX_HEADER_LIST_SIZE:
                settings->max_header_list_size = value;
                break;
            default:
                /* Unknown settings MUST be ignored (RFC 7540 Section 6.5.2) */
                break;
        }
        
        offset += 6;
    }
    
    return 0;
}

int http2_settings_validate(const http2_settings_t *settings) {
    if (settings == NULL) {
        return HTTP2_PROTOCOL_ERROR;
    }
    
    /* 
     * Validate ENABLE_PUSH: must be 0 or 1
     * RFC 7540 Section 6.5.2: Any value other than 0 or 1 MUST be treated
     * as a connection error of type PROTOCOL_ERROR.
     */
    if (settings->enable_push > 1) {
        return HTTP2_PROTOCOL_ERROR;
    }
    
    /*
     * Validate INITIAL_WINDOW_SIZE: must be <= 2^31-1
     * RFC 7540 Section 6.5.2: Values above the maximum flow-control window
     * size of 2^31-1 MUST be treated as a connection error of type
     * FLOW_CONTROL_ERROR.
     */
    if (settings->initial_window_size > HTTP2_MAX_WINDOW_SIZE) {
        return HTTP2_FLOW_CONTROL_ERROR;
    }
    
    /*
     * Validate MAX_FRAME_SIZE: must be in range [16384, 16777215]
     * RFC 7540 Section 6.5.2: The initial value is 2^14 (16,384) octets.
     * The value advertised by an endpoint MUST be between this initial
     * value and the maximum allowed frame size (2^24-1 or 16,777,215 octets),
     * inclusive. Values outside this range MUST be treated as a connection
     * error of type PROTOCOL_ERROR.
     */
    if (settings->max_frame_size < HTTP2_MIN_MAX_FRAME_SIZE ||
        settings->max_frame_size > HTTP2_MAX_MAX_FRAME_SIZE) {
        return HTTP2_PROTOCOL_ERROR;
    }
    
    /* All validations passed */
    return 0;
}

int http2_settings_serialize(const http2_settings_t *settings, uint8_t *buf, 
                             size_t buf_size, size_t *out_len) {
    if (settings == NULL || buf == NULL || out_len == NULL) {
        return -1;
    }
    
    /* Each setting is 6 bytes: 2-byte identifier + 4-byte value
     * We serialize all 6 settings = 36 bytes total */
    const size_t required_size = 6 * 6;  /* 6 settings * 6 bytes each */
    
    if (buf_size < required_size) {
        return -1;
    }
    
    size_t offset = 0;
    
    /* Helper macro to write a single setting */
    #define WRITE_SETTING(id, value) do { \
        buf[offset++] = (uint8_t)((id) >> 8); \
        buf[offset++] = (uint8_t)((id) & 0xFF); \
        buf[offset++] = (uint8_t)((value) >> 24); \
        buf[offset++] = (uint8_t)(((value) >> 16) & 0xFF); \
        buf[offset++] = (uint8_t)(((value) >> 8) & 0xFF); \
        buf[offset++] = (uint8_t)((value) & 0xFF); \
    } while(0)
    
    /* Serialize all settings in order */
    WRITE_SETTING(HTTP2_SETTINGS_HEADER_TABLE_SIZE, settings->header_table_size);
    WRITE_SETTING(HTTP2_SETTINGS_ENABLE_PUSH, settings->enable_push);
    WRITE_SETTING(HTTP2_SETTINGS_MAX_CONCURRENT_STREAMS, settings->max_concurrent_streams);
    WRITE_SETTING(HTTP2_SETTINGS_INITIAL_WINDOW_SIZE, settings->initial_window_size);
    WRITE_SETTING(HTTP2_SETTINGS_MAX_FRAME_SIZE, settings->max_frame_size);
    WRITE_SETTING(HTTP2_SETTINGS_MAX_HEADER_LIST_SIZE, settings->max_header_list_size);
    
    #undef WRITE_SETTING
    
    *out_len = offset;
    return 0;
}

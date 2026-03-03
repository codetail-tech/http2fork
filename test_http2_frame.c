/**
 * @file test_http2_frame.c
 * @brief Unit tests for HTTP/2 frame parsing functions
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "http2_frame.h"
#include "http2_types.h"

/* Test counter */
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) static void test_##name(void)
#define RUN_TEST(name) do { \
    printf("Running %s... ", #name); \
    test_##name(); \
    printf("PASSED\n"); \
    tests_passed++; \
} while(0)

/*============================================================================
 * Test Cases for http2_frame_parse_header
 *============================================================================*/

/* Test: Parse a basic DATA frame header */
TEST(parse_header_data_frame) {
    /* 
     * Frame header (9 bytes):
     * Length: 0x000100 (256 bytes)
     * Type: 0x00 (DATA)
     * Flags: 0x01 (END_STREAM)
     * Stream ID: 0x00000001 (1)
     */
    uint8_t data[9] = {
        0x00, 0x01, 0x00,  /* Length: 256 */
        0x00,              /* Type: DATA */
        0x01,              /* Flags: END_STREAM */
        0x00, 0x00, 0x00, 0x01  /* Stream ID: 1 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 256);
    assert(frame.type == HTTP2_FRAME_DATA);
    assert(frame.flags == HTTP2_FLAG_END_STREAM);
    assert(frame.stream_id == 1);
    assert(frame.payload == NULL);
}

/* Test: Parse a HEADERS frame header */
TEST(parse_header_headers_frame) {
    /* 
     * Frame header (9 bytes):
     * Length: 0x00002A (42 bytes)
     * Type: 0x01 (HEADERS)
     * Flags: 0x05 (END_STREAM | END_HEADERS)
     * Stream ID: 0x00000003 (3)
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x2A,  /* Length: 42 */
        0x01,              /* Type: HEADERS */
        0x05,              /* Flags: END_STREAM | END_HEADERS */
        0x00, 0x00, 0x00, 0x03  /* Stream ID: 3 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 42);
    assert(frame.type == HTTP2_FRAME_HEADERS);
    assert(frame.flags == (HTTP2_FLAG_END_STREAM | HTTP2_FLAG_END_HEADERS));
    assert(frame.stream_id == 3);
    assert(frame.payload == NULL);
}

/* Test: Parse a SETTINGS frame header (stream ID must be 0) */
TEST(parse_header_settings_frame) {
    /* 
     * Frame header (9 bytes):
     * Length: 0x000012 (18 bytes = 3 settings)
     * Type: 0x04 (SETTINGS)
     * Flags: 0x00
     * Stream ID: 0x00000000 (0)
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x12,  /* Length: 18 */
        0x04,              /* Type: SETTINGS */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x00  /* Stream ID: 0 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 18);
    assert(frame.type == HTTP2_FRAME_SETTINGS);
    assert(frame.flags == 0);
    assert(frame.stream_id == 0);
    assert(frame.payload == NULL);
}

/* Test: Parse header with maximum length (24-bit max) */
TEST(parse_header_max_length) {
    /* 
     * Frame header with max length: 0xFFFFFF (16777215 bytes)
     */
    uint8_t data[9] = {
        0xFF, 0xFF, 0xFF,  /* Length: 16777215 (max) */
        0x00,              /* Type: DATA */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x01  /* Stream ID: 1 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 16777215);
}

/* Test: Parse header with maximum stream ID (31-bit max) */
TEST(parse_header_max_stream_id) {
    /* 
     * Frame header with max stream ID: 0x7FFFFFFF (2147483647)
     * Note: The reserved bit (MSB of byte 5) should be ignored
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x00,  /* Length: 0 */
        0x00,              /* Type: DATA */
        0x00,              /* Flags: none */
        0x7F, 0xFF, 0xFF, 0xFF  /* Stream ID: 2147483647 (max) */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.stream_id == 0x7FFFFFFF);
}

/* Test: Reserved bit in stream ID should be ignored */
TEST(parse_header_reserved_bit_ignored) {
    /* 
     * Frame header with reserved bit set (should be ignored)
     * Byte 5 = 0x80 | 0x00 = 0x80 (reserved bit set, stream ID high byte = 0)
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x00,  /* Length: 0 */
        0x00,              /* Type: DATA */
        0x00,              /* Flags: none */
        0x80, 0x00, 0x00, 0x01  /* Reserved bit set, Stream ID should be 1 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.stream_id == 1);  /* Reserved bit should be masked out */
}

/* Test: Parse PING frame header */
TEST(parse_header_ping_frame) {
    /* 
     * PING frame header
     * Length: 8 (PING payload is always 8 bytes)
     * Type: 0x06 (PING)
     * Flags: 0x01 (ACK)
     * Stream ID: 0 (PING must be on stream 0)
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x08,  /* Length: 8 */
        0x06,              /* Type: PING */
        0x01,              /* Flags: ACK */
        0x00, 0x00, 0x00, 0x00  /* Stream ID: 0 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 8);
    assert(frame.type == HTTP2_FRAME_PING);
    assert(frame.flags == HTTP2_FLAG_ACK);
    assert(frame.stream_id == 0);
}

/* Test: Parse GOAWAY frame header */
TEST(parse_header_goaway_frame) {
    /* 
     * GOAWAY frame header
     * Length: 8 (minimum: last_stream_id + error_code)
     * Type: 0x07 (GOAWAY)
     * Flags: 0x00
     * Stream ID: 0 (GOAWAY must be on stream 0)
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x08,  /* Length: 8 */
        0x07,              /* Type: GOAWAY */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x00  /* Stream ID: 0 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 8);
    assert(frame.type == HTTP2_FRAME_GOAWAY);
    assert(frame.stream_id == 0);
}

/* Test: Parse WINDOW_UPDATE frame header */
TEST(parse_header_window_update_frame) {
    /* 
     * WINDOW_UPDATE frame header
     * Length: 4 (window size increment)
     * Type: 0x08 (WINDOW_UPDATE)
     * Flags: 0x00
     * Stream ID: 5
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x04,  /* Length: 4 */
        0x08,              /* Type: WINDOW_UPDATE */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x05  /* Stream ID: 5 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 4);
    assert(frame.type == HTTP2_FRAME_WINDOW_UPDATE);
    assert(frame.stream_id == 5);
}

/* Test: NULL data pointer should return error */
TEST(parse_header_null_data) {
    http2_frame_t frame;
    int result = http2_frame_parse_header(NULL, &frame);
    
    assert(result == HTTP2_ERROR);
}

/* Test: NULL frame pointer should return error */
TEST(parse_header_null_frame) {
    uint8_t data[9] = {0};
    int result = http2_frame_parse_header(data, NULL);
    
    assert(result == HTTP2_ERROR);
}

/* Test: Zero-length frame */
TEST(parse_header_zero_length) {
    uint8_t data[9] = {
        0x00, 0x00, 0x00,  /* Length: 0 */
        0x04,              /* Type: SETTINGS */
        0x01,              /* Flags: ACK */
        0x00, 0x00, 0x00, 0x00  /* Stream ID: 0 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse_header(data, &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 0);
}

/*============================================================================
 * Test Cases for http2_frame_parse (Task 2.2)
 *============================================================================*/

/* Test: Parse complete DATA frame with payload */
TEST(parse_frame_data_with_payload) {
    /* 
     * Complete DATA frame:
     * Header (9 bytes) + Payload (5 bytes) = 14 bytes total
     */
    uint8_t data[14] = {
        0x00, 0x00, 0x05,  /* Length: 5 */
        0x00,              /* Type: DATA */
        0x01,              /* Flags: END_STREAM */
        0x00, 0x00, 0x00, 0x01,  /* Stream ID: 1 */
        'H', 'e', 'l', 'l', 'o'  /* Payload: "Hello" */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 5);
    assert(frame.type == HTTP2_FRAME_DATA);
    assert(frame.flags == HTTP2_FLAG_END_STREAM);
    assert(frame.stream_id == 1);
    assert(frame.payload != NULL);
    assert(memcmp(frame.payload, "Hello", 5) == 0);
    
    http2_frame_free_payload(&frame);
}

/* Test: Parse frame with zero-length payload */
TEST(parse_frame_zero_payload) {
    /* 
     * SETTINGS ACK frame (no payload)
     */
    uint8_t data[9] = {
        0x00, 0x00, 0x00,  /* Length: 0 */
        0x04,              /* Type: SETTINGS */
        0x01,              /* Flags: ACK */
        0x00, 0x00, 0x00, 0x00  /* Stream ID: 0 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 0);
    assert(frame.type == HTTP2_FRAME_SETTINGS);
    assert(frame.flags == HTTP2_FLAG_ACK);
    assert(frame.stream_id == 0);
    assert(frame.payload == NULL);
}

/* Test: Parse PING frame with 8-byte payload */
TEST(parse_frame_ping) {
    /* 
     * PING frame with 8-byte payload
     */
    uint8_t data[17] = {
        0x00, 0x00, 0x08,  /* Length: 8 */
        0x06,              /* Type: PING */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x00,  /* Stream ID: 0 */
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08  /* Payload */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 8);
    assert(frame.type == HTTP2_FRAME_PING);
    assert(frame.payload != NULL);
    
    uint8_t expected_payload[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    assert(memcmp(frame.payload, expected_payload, 8) == 0);
    
    http2_frame_free_payload(&frame);
}

/* Test: Parse WINDOW_UPDATE frame */
TEST(parse_frame_window_update) {
    /* 
     * WINDOW_UPDATE frame with 4-byte payload (window increment)
     */
    uint8_t data[13] = {
        0x00, 0x00, 0x04,  /* Length: 4 */
        0x08,              /* Type: WINDOW_UPDATE */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x05,  /* Stream ID: 5 */
        0x00, 0x00, 0x10, 0x00   /* Window increment: 4096 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 4);
    assert(frame.type == HTTP2_FRAME_WINDOW_UPDATE);
    assert(frame.stream_id == 5);
    assert(frame.payload != NULL);
    
    http2_frame_free_payload(&frame);
}

/* Test: Not enough data for header - should return NEED_MORE_DATA */
TEST(parse_frame_need_more_data_header) {
    uint8_t data[5] = {0x00, 0x00, 0x05, 0x00, 0x00};  /* Only 5 bytes */
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_NEED_MORE_DATA);
}

/* Test: Not enough data for payload - should return NEED_MORE_DATA */
TEST(parse_frame_need_more_data_payload) {
    /* 
     * Header says 10 bytes payload, but we only provide 5
     */
    uint8_t data[14] = {
        0x00, 0x00, 0x0A,  /* Length: 10 */
        0x00,              /* Type: DATA */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x01,  /* Stream ID: 1 */
        'H', 'e', 'l', 'l', 'o'  /* Only 5 bytes of payload */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_NEED_MORE_DATA);
}

/* Test: Frame length exceeds MAX_FRAME_SIZE - should return error (Requirement 2.4) */
TEST(parse_frame_exceeds_max_size) {
    /* 
     * Frame with length > 16384 (HTTP2_DEFAULT_MAX_FRAME_SIZE)
     * Length: 0x004001 = 16385 bytes
     */
    uint8_t data[9] = {
        0x00, 0x40, 0x01,  /* Length: 16385 (exceeds 16384) */
        0x00,              /* Type: DATA */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x01  /* Stream ID: 1 */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_ERROR);  /* FRAME_SIZE_ERROR */
}

/* Test: Frame at exactly MAX_FRAME_SIZE should succeed */
TEST(parse_frame_at_max_size) {
    /* 
     * Frame with length = 16384 (HTTP2_DEFAULT_MAX_FRAME_SIZE)
     * We only provide header + minimal data to test the length validation
     */
    uint8_t header[9] = {
        0x00, 0x40, 0x00,  /* Length: 16384 (exactly max) */
        0x00,              /* Type: DATA */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x01  /* Stream ID: 1 */
    };
    
    http2_frame_t frame;
    /* Not enough data for full payload, should return NEED_MORE_DATA (not error) */
    int result = http2_frame_parse(header, sizeof(header), &frame);
    
    assert(result == HTTP2_NEED_MORE_DATA);  /* Valid length, just need more data */
}

/* Test: Unknown frame type should be parsed successfully (Requirement 2.5) */
TEST(parse_frame_unknown_type) {
    /* 
     * Frame with unknown type 0xFF
     * According to RFC 7540, unknown frame types should be ignored
     */
    uint8_t data[12] = {
        0x00, 0x00, 0x03,  /* Length: 3 */
        0xFF,              /* Type: Unknown (255) */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x01,  /* Stream ID: 1 */
        0xAA, 0xBB, 0xCC   /* Payload */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);  /* Unknown types should be parsed, not rejected */
    assert(frame.type == 0xFF);
    assert(frame.length == 3);
    assert(frame.payload != NULL);
    
    http2_frame_free_payload(&frame);
}

/* Test: Another unknown frame type (0x0A - not defined in RFC 7540) */
TEST(parse_frame_unknown_type_0x0a) {
    /* 
     * Frame type 0x0A is not defined in RFC 7540
     */
    uint8_t data[11] = {
        0x00, 0x00, 0x02,  /* Length: 2 */
        0x0A,              /* Type: Unknown (10) */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x00,  /* Stream ID: 0 */
        0x12, 0x34         /* Payload */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.type == 0x0A);
    
    http2_frame_free_payload(&frame);
}

/* Test: NULL data pointer should return error */
TEST(parse_frame_null_data) {
    http2_frame_t frame;
    int result = http2_frame_parse(NULL, 100, &frame);
    
    assert(result == HTTP2_ERROR);
}

/* Test: NULL frame pointer should return error */
TEST(parse_frame_null_frame) {
    uint8_t data[9] = {0};
    int result = http2_frame_parse(data, sizeof(data), NULL);
    
    assert(result == HTTP2_ERROR);
}

/* Test: Parse GOAWAY frame */
TEST(parse_frame_goaway) {
    /* 
     * GOAWAY frame with last_stream_id and error_code
     */
    uint8_t data[17] = {
        0x00, 0x00, 0x08,  /* Length: 8 */
        0x07,              /* Type: GOAWAY */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x00,  /* Stream ID: 0 */
        0x00, 0x00, 0x00, 0x03,  /* Last-Stream-ID: 3 */
        0x00, 0x00, 0x00, 0x00   /* Error Code: NO_ERROR */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 8);
    assert(frame.type == HTTP2_FRAME_GOAWAY);
    assert(frame.payload != NULL);
    
    http2_frame_free_payload(&frame);
}

/* Test: Parse RST_STREAM frame */
TEST(parse_frame_rst_stream) {
    /* 
     * RST_STREAM frame with error code
     */
    uint8_t data[13] = {
        0x00, 0x00, 0x04,  /* Length: 4 */
        0x03,              /* Type: RST_STREAM */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x05,  /* Stream ID: 5 */
        0x00, 0x00, 0x00, 0x08   /* Error Code: CANCEL */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 4);
    assert(frame.type == HTTP2_FRAME_RST_STREAM);
    assert(frame.stream_id == 5);
    
    http2_frame_free_payload(&frame);
}

/* Test: Extra data after frame should not affect parsing */
TEST(parse_frame_extra_data) {
    /* 
     * Frame with 5 bytes payload, but buffer has extra data
     */
    uint8_t data[20] = {
        0x00, 0x00, 0x05,  /* Length: 5 */
        0x00,              /* Type: DATA */
        0x00,              /* Flags: none */
        0x00, 0x00, 0x00, 0x01,  /* Stream ID: 1 */
        'H', 'e', 'l', 'l', 'o',  /* Payload: "Hello" */
        'E', 'X', 'T', 'R', 'A'   /* Extra data (should be ignored) */
    };
    
    http2_frame_t frame;
    int result = http2_frame_parse(data, sizeof(data), &frame);
    
    assert(result == HTTP2_SUCCESS);
    assert(frame.length == 5);
    assert(frame.payload != NULL);
    assert(memcmp(frame.payload, "Hello", 5) == 0);
    
    http2_frame_free_payload(&frame);
}

/*============================================================================
 * Test Cases for http2_frame_serialize (Task 2.3)
 *============================================================================*/

/* Test: Serialize a basic DATA frame */
TEST(serialize_data_frame) {
    uint8_t payload[] = {'H', 'e', 'l', 'l', 'o'};
    http2_frame_t frame = {
        .length = 5,
        .type = HTTP2_FRAME_DATA,
        .flags = HTTP2_FLAG_END_STREAM,
        .stream_id = 1,
        .payload = payload
    };
    
    uint8_t buf[14];
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == 14);  /* 9 header + 5 payload */
    
    /* Verify header */
    assert(buf[0] == 0x00 && buf[1] == 0x00 && buf[2] == 0x05);  /* Length: 5 */
    assert(buf[3] == HTTP2_FRAME_DATA);  /* Type */
    assert(buf[4] == HTTP2_FLAG_END_STREAM);  /* Flags */
    assert(buf[5] == 0x00 && buf[6] == 0x00 && buf[7] == 0x00 && buf[8] == 0x01);  /* Stream ID: 1 */
    
    /* Verify payload */
    assert(memcmp(buf + 9, "Hello", 5) == 0);
}

/* Test: Serialize a SETTINGS frame with no payload */
TEST(serialize_settings_ack) {
    http2_frame_t frame = {
        .length = 0,
        .type = HTTP2_FRAME_SETTINGS,
        .flags = HTTP2_FLAG_ACK,
        .stream_id = 0,
        .payload = NULL
    };
    
    uint8_t buf[9];
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == 9);  /* Header only */
    
    /* Verify header */
    assert(buf[0] == 0x00 && buf[1] == 0x00 && buf[2] == 0x00);  /* Length: 0 */
    assert(buf[3] == HTTP2_FRAME_SETTINGS);  /* Type */
    assert(buf[4] == HTTP2_FLAG_ACK);  /* Flags */
    assert(buf[5] == 0x00 && buf[6] == 0x00 && buf[7] == 0x00 && buf[8] == 0x00);  /* Stream ID: 0 */
}

/* Test: Serialize a PING frame */
TEST(serialize_ping_frame) {
    uint8_t payload[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    http2_frame_t frame = {
        .length = 8,
        .type = HTTP2_FRAME_PING,
        .flags = 0,
        .stream_id = 0,
        .payload = payload
    };
    
    uint8_t buf[17];
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == 17);  /* 9 header + 8 payload */
    
    /* Verify header */
    assert(buf[0] == 0x00 && buf[1] == 0x00 && buf[2] == 0x08);  /* Length: 8 */
    assert(buf[3] == HTTP2_FRAME_PING);  /* Type */
    
    /* Verify payload */
    assert(memcmp(buf + 9, payload, 8) == 0);
}

/* Test: Serialize frame with maximum stream ID */
TEST(serialize_max_stream_id) {
    http2_frame_t frame = {
        .length = 0,
        .type = HTTP2_FRAME_DATA,
        .flags = 0,
        .stream_id = 0x7FFFFFFF,  /* Max 31-bit value */
        .payload = NULL
    };
    
    uint8_t buf[9];
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == 9);
    
    /* Verify stream ID (big-endian, reserved bit should be 0) */
    assert(buf[5] == 0x7F);
    assert(buf[6] == 0xFF);
    assert(buf[7] == 0xFF);
    assert(buf[8] == 0xFF);
}

/* Test: Serialize frame with large length */
TEST(serialize_large_length) {
    /* Create a frame with length 0x001234 (4660 bytes) */
    /* We need to allocate actual payload for a valid frame */
    uint8_t *payload = (uint8_t *)malloc(0x001234);
    assert(payload != NULL);
    memset(payload, 0xAB, 0x001234);
    
    http2_frame_t frame = {
        .length = 0x001234,
        .type = HTTP2_FRAME_DATA,
        .flags = 0,
        .stream_id = 1,
        .payload = payload
    };
    
    /* Buffer needs to hold header + payload */
    size_t buf_size = 9 + 0x001234;
    uint8_t *buf = (uint8_t *)malloc(buf_size);
    assert(buf != NULL);
    
    int result = http2_frame_serialize(&frame, buf, buf_size);
    
    assert(result == (int)buf_size);  /* Header + payload */
    
    /* Verify length encoding (big-endian) */
    assert(buf[0] == 0x00);
    assert(buf[1] == 0x12);
    assert(buf[2] == 0x34);
    
    free(payload);
    free(buf);
}

/* Test: Buffer too small should return error */
TEST(serialize_buffer_too_small) {
    uint8_t payload[] = {'H', 'e', 'l', 'l', 'o'};
    http2_frame_t frame = {
        .length = 5,
        .type = HTTP2_FRAME_DATA,
        .flags = 0,
        .stream_id = 1,
        .payload = payload
    };
    
    uint8_t buf[10];  /* Need 14 bytes, only have 10 */
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == HTTP2_ERROR);
}

/* Test: NULL frame pointer should return error */
TEST(serialize_null_frame) {
    uint8_t buf[9];
    int result = http2_frame_serialize(NULL, buf, sizeof(buf));
    
    assert(result == HTTP2_ERROR);
}

/* Test: NULL buffer pointer should return error */
TEST(serialize_null_buffer) {
    http2_frame_t frame = {
        .length = 0,
        .type = HTTP2_FRAME_SETTINGS,
        .flags = 0,
        .stream_id = 0,
        .payload = NULL
    };
    
    int result = http2_frame_serialize(&frame, NULL, 100);
    
    assert(result == HTTP2_ERROR);
}

/* Test: Roundtrip - serialize then parse should produce equivalent frame */
TEST(serialize_parse_roundtrip) {
    uint8_t original_payload[] = {0xDE, 0xAD, 0xBE, 0xEF};
    http2_frame_t original = {
        .length = 4,
        .type = HTTP2_FRAME_DATA,
        .flags = HTTP2_FLAG_END_STREAM,
        .stream_id = 123,
        .payload = original_payload
    };
    
    /* Serialize */
    uint8_t buf[13];
    int serialize_result = http2_frame_serialize(&original, buf, sizeof(buf));
    assert(serialize_result == 13);
    
    /* Parse */
    http2_frame_t parsed;
    int parse_result = http2_frame_parse(buf, sizeof(buf), &parsed);
    assert(parse_result == HTTP2_SUCCESS);
    
    /* Verify equivalence */
    assert(parsed.length == original.length);
    assert(parsed.type == original.type);
    assert(parsed.flags == original.flags);
    assert(parsed.stream_id == original.stream_id);
    assert(memcmp(parsed.payload, original.payload, original.length) == 0);
    
    http2_frame_free_payload(&parsed);
}

/* Test: Roundtrip with HEADERS frame */
TEST(serialize_parse_roundtrip_headers) {
    uint8_t original_payload[] = {0x82, 0x86, 0x84, 0x41, 0x8A};  /* Sample HPACK data */
    http2_frame_t original = {
        .length = 5,
        .type = HTTP2_FRAME_HEADERS,
        .flags = HTTP2_FLAG_END_HEADERS | HTTP2_FLAG_END_STREAM,
        .stream_id = 7,
        .payload = original_payload
    };
    
    /* Serialize */
    uint8_t buf[14];
    int serialize_result = http2_frame_serialize(&original, buf, sizeof(buf));
    assert(serialize_result == 14);
    
    /* Parse */
    http2_frame_t parsed;
    int parse_result = http2_frame_parse(buf, sizeof(buf), &parsed);
    assert(parse_result == HTTP2_SUCCESS);
    
    /* Verify equivalence */
    assert(parsed.length == original.length);
    assert(parsed.type == original.type);
    assert(parsed.flags == original.flags);
    assert(parsed.stream_id == original.stream_id);
    assert(memcmp(parsed.payload, original.payload, original.length) == 0);
    
    http2_frame_free_payload(&parsed);
}

/* Test: Serialize GOAWAY frame */
TEST(serialize_goaway_frame) {
    uint8_t payload[8] = {
        0x00, 0x00, 0x00, 0x05,  /* Last-Stream-ID: 5 */
        0x00, 0x00, 0x00, 0x00   /* Error Code: NO_ERROR */
    };
    http2_frame_t frame = {
        .length = 8,
        .type = HTTP2_FRAME_GOAWAY,
        .flags = 0,
        .stream_id = 0,
        .payload = payload
    };
    
    uint8_t buf[17];
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == 17);
    assert(buf[3] == HTTP2_FRAME_GOAWAY);
    assert(buf[5] == 0x00 && buf[6] == 0x00 && buf[7] == 0x00 && buf[8] == 0x00);  /* Stream ID: 0 */
    assert(memcmp(buf + 9, payload, 8) == 0);
}

/* Test: Serialize WINDOW_UPDATE frame */
TEST(serialize_window_update_frame) {
    uint8_t payload[4] = {0x00, 0x00, 0x10, 0x00};  /* Window increment: 4096 */
    http2_frame_t frame = {
        .length = 4,
        .type = HTTP2_FRAME_WINDOW_UPDATE,
        .flags = 0,
        .stream_id = 3,
        .payload = payload
    };
    
    uint8_t buf[13];
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == 13);
    assert(buf[3] == HTTP2_FRAME_WINDOW_UPDATE);
    assert(buf[8] == 0x03);  /* Stream ID: 3 */
    assert(memcmp(buf + 9, payload, 4) == 0);
}

/* Test: Serialize RST_STREAM frame */
TEST(serialize_rst_stream_frame) {
    uint8_t payload[4] = {0x00, 0x00, 0x00, 0x08};  /* Error Code: CANCEL */
    http2_frame_t frame = {
        .length = 4,
        .type = HTTP2_FRAME_RST_STREAM,
        .flags = 0,
        .stream_id = 5,
        .payload = payload
    };
    
    uint8_t buf[13];
    int result = http2_frame_serialize(&frame, buf, sizeof(buf));
    
    assert(result == 13);
    assert(buf[3] == HTTP2_FRAME_RST_STREAM);
    assert(buf[8] == 0x05);  /* Stream ID: 5 */
}

/* Test: http2_frame_size function */
TEST(frame_size_calculation) {
    http2_frame_t frame1 = {.length = 0, .payload = NULL};
    assert(http2_frame_size(&frame1) == 9);  /* Header only */
    
    http2_frame_t frame2 = {.length = 100, .payload = NULL};
    assert(http2_frame_size(&frame2) == 109);  /* Header + 100 */
    
    http2_frame_t frame3 = {.length = 16384, .payload = NULL};
    assert(http2_frame_size(&frame3) == 16393);  /* Header + max default frame size */
    
    assert(http2_frame_size(NULL) == 0);  /* NULL frame */
}

/*============================================================================
 * Main
 *============================================================================*/

int main(void) {
    printf("=== HTTP/2 Frame Header Parsing Tests ===\n\n");
    
    RUN_TEST(parse_header_data_frame);
    RUN_TEST(parse_header_headers_frame);
    RUN_TEST(parse_header_settings_frame);
    RUN_TEST(parse_header_max_length);
    RUN_TEST(parse_header_max_stream_id);
    RUN_TEST(parse_header_reserved_bit_ignored);
    RUN_TEST(parse_header_ping_frame);
    RUN_TEST(parse_header_goaway_frame);
    RUN_TEST(parse_header_window_update_frame);
    RUN_TEST(parse_header_null_data);
    RUN_TEST(parse_header_null_frame);
    RUN_TEST(parse_header_zero_length);
    
    printf("\n=== HTTP/2 Frame Parse Tests (Task 2.2) ===\n\n");
    
    RUN_TEST(parse_frame_data_with_payload);
    RUN_TEST(parse_frame_zero_payload);
    RUN_TEST(parse_frame_ping);
    RUN_TEST(parse_frame_window_update);
    RUN_TEST(parse_frame_need_more_data_header);
    RUN_TEST(parse_frame_need_more_data_payload);
    RUN_TEST(parse_frame_exceeds_max_size);
    RUN_TEST(parse_frame_at_max_size);
    RUN_TEST(parse_frame_unknown_type);
    RUN_TEST(parse_frame_unknown_type_0x0a);
    RUN_TEST(parse_frame_null_data);
    RUN_TEST(parse_frame_null_frame);
    RUN_TEST(parse_frame_goaway);
    RUN_TEST(parse_frame_rst_stream);
    RUN_TEST(parse_frame_extra_data);
    
    printf("\n=== HTTP/2 Frame Serialize Tests (Task 2.3) ===\n\n");
    
    RUN_TEST(serialize_data_frame);
    RUN_TEST(serialize_settings_ack);
    RUN_TEST(serialize_ping_frame);
    RUN_TEST(serialize_max_stream_id);
    RUN_TEST(serialize_large_length);
    RUN_TEST(serialize_buffer_too_small);
    RUN_TEST(serialize_null_frame);
    RUN_TEST(serialize_null_buffer);
    RUN_TEST(serialize_parse_roundtrip);
    RUN_TEST(serialize_parse_roundtrip_headers);
    RUN_TEST(serialize_goaway_frame);
    RUN_TEST(serialize_window_update_frame);
    RUN_TEST(serialize_rst_stream_frame);
    RUN_TEST(frame_size_calculation);
    
    printf("\n=== Results ===\n");
    printf("Passed: %d\n", tests_passed);
    printf("Failed: %d\n", tests_failed);
    
    return tests_failed > 0 ? 1 : 0;
}

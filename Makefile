# TinyHTTPD Makefile with HTTP/2 Support
# 
# Build targets:
#   all     - Build httpd server and client
#   httpd   - Build HTTP server with HTTP/2 support
#   client  - Build simple test client
#   clean   - Remove build artifacts
#   test    - Run tests (requires test framework)

CC = gcc
CFLAGS = -g -W -Wall -std=c99
LIBS = -lpthread

# HTTP/2 source files
HTTP2_SRCS = http2_frame.c hpack.c http2_stream.c http2_flow.c \
             http2_settings.c http2_connection.c

# HTTP/2 header files
HTTP2_HDRS = http2_types.h http2_frame.h hpack.h http2_stream.h \
             http2_flow.h http2_settings.h http2_connection.h

# HTTP/2 object files
HTTP2_OBJS = $(HTTP2_SRCS:.c=.o)

# Main targets
all: httpd client

# HTTP server with HTTP/2 support
httpd: httpd.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) $(LIBS) -o $@ $^

# Simple test client
client: simpleclient.c
	$(CC) $(CFLAGS) -o $@ $<

# HTTP/2 module compilation rules
http2_frame.o: http2_frame.c http2_frame.h http2_types.h http2_connection.h
	$(CC) $(CFLAGS) -c -o $@ $<

hpack.o: hpack.c hpack.h http2_types.h
	$(CC) $(CFLAGS) -c -o $@ $<

http2_stream.o: http2_stream.c http2_stream.h http2_types.h hpack.h
	$(CC) $(CFLAGS) -c -o $@ $<

http2_flow.o: http2_flow.c http2_flow.h http2_types.h http2_stream.h
	$(CC) $(CFLAGS) -c -o $@ $<

http2_settings.o: http2_settings.c http2_settings.h http2_types.h
	$(CC) $(CFLAGS) -c -o $@ $<

http2_connection.o: http2_connection.c http2_connection.h http2_types.h \
                    http2_settings.h http2_stream.h http2_flow.h hpack.h \
                    http2_frame.h
	$(CC) $(CFLAGS) -c -o $@ $<

# Test targets
test_http2_frame: test_http2_frame.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_frame_pbt: test_http2_frame_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_hpack_huffman_pbt: test_hpack_huffman_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_hpack_dynamic: test_hpack_dynamic.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_hpack_decode: test_hpack_decode.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_hpack_encode: test_hpack_encode.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_hpack_pbt: test_hpack_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_settings: test_http2_settings.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_settings_pbt: test_http2_settings_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_stream_id_pbt: test_http2_stream_id_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_stream_state_pbt: test_http2_stream_state_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_stream_concurrent_pbt: test_http2_stream_concurrent_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_upgrade_pbt: test_http2_upgrade_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_flow_window_pbt: test_http2_flow_window_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_flow_block_pbt: test_http2_flow_block_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_preface_pbt: test_http2_preface_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_ping_pbt: test_http2_ping_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_http2_goaway_pbt: test_http2_goaway_pbt.c $(HTTP2_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

# Run all tests
test: test_http2_frame test_http2_frame_pbt test_hpack_huffman_pbt test_hpack_dynamic test_hpack_decode test_hpack_pbt test_http2_stream_id_pbt test_http2_stream_state_pbt test_http2_stream_concurrent_pbt test_http2_upgrade_pbt test_http2_flow_window_pbt test_http2_flow_block_pbt test_http2_preface_pbt test_http2_ping_pbt test_http2_goaway_pbt
	@echo "=== Running Unit Tests ==="
	./test_http2_frame
	@echo ""
	@echo "=== Running HPACK Dynamic Table Tests ==="
	./test_hpack_dynamic
	@echo ""
	@echo "=== Running HPACK Decoder Tests ==="
	./test_hpack_decode
	@echo ""
	@echo "=== Running Property-Based Tests ==="
	./test_http2_frame_pbt
	@echo ""
	@echo "=== Running Huffman Property-Based Tests ==="
	./test_hpack_huffman_pbt
	@echo ""
	@echo "=== Running HPACK Encode/Decode Property-Based Tests ==="
	./test_hpack_pbt
	@echo ""
	@echo "=== Running Stream ID Property-Based Tests ==="
	./test_http2_stream_id_pbt
	@echo ""
	@echo "=== Running Stream State Property-Based Tests ==="
	./test_http2_stream_state_pbt
	@echo ""
	@echo "=== Running Stream Concurrent Property-Based Tests ==="
	./test_http2_stream_concurrent_pbt
	@echo ""
	@echo "=== Running Protocol Upgrade Property-Based Tests ==="
	./test_http2_upgrade_pbt
	@echo ""
	@echo "=== Running Flow Control Window Property-Based Tests ==="
	./test_http2_flow_window_pbt
	@echo ""
	@echo "=== Running Flow Control Blocking Property-Based Tests ==="
	./test_http2_flow_block_pbt
	@echo ""
	@echo "=== Running Connection Preface Property-Based Tests ==="
	./test_http2_preface_pbt
	@echo ""
	@echo "=== Running PING Response Property-Based Tests ==="
	./test_http2_ping_pbt
	@echo ""
	@echo "=== Running GOAWAY Frame Property-Based Tests ==="
	./test_http2_goaway_pbt

# Run only property-based tests
test-pbt: test_http2_frame_pbt test_hpack_huffman_pbt test_hpack_pbt test_http2_stream_id_pbt test_http2_stream_state_pbt test_http2_stream_concurrent_pbt test_http2_upgrade_pbt test_http2_flow_window_pbt test_http2_flow_block_pbt test_http2_preface_pbt test_http2_ping_pbt test_http2_goaway_pbt
	./test_http2_frame_pbt
	./test_hpack_huffman_pbt
	./test_hpack_pbt
	./test_http2_stream_id_pbt
	./test_http2_stream_state_pbt
	./test_http2_stream_concurrent_pbt
	./test_http2_upgrade_pbt
	./test_http2_flow_window_pbt
	./test_http2_flow_block_pbt
	./test_http2_preface_pbt
	./test_http2_ping_pbt
	./test_http2_goaway_pbt

# Clean build artifacts
clean:
	rm -f httpd client $(HTTP2_OBJS) test_http2_frame test_http2_frame_pbt test_hpack_huffman_pbt test_hpack_dynamic test_hpack_decode test_hpack_pbt test_http2_settings test_http2_settings_pbt test_http2_stream_id_pbt test_http2_stream_state_pbt test_http2_stream_concurrent_pbt test_http2_upgrade_pbt test_http2_flow_window_pbt test_http2_flow_block_pbt test_http2_preface_pbt test_http2_ping_pbt test_http2_goaway_pbt

# Phony targets
.PHONY: all clean test test-pbt

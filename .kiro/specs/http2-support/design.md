# Technical Design Document: HTTP/2 Support

## Overview

本设计文档描述了为 TinyHTTPD 教学项目添加 HTTP/2 协议支持的技术方案。设计目标是在保持代码简洁性和教学价值的前提下，实现 HTTP/2 核心协议机制。

### 设计目标

1. **协议合规性**: 实现符合 RFC 7540 (HTTP/2) 和 RFC 7541 (HPACK) 规范的核心功能
2. **教学价值**: 代码结构清晰，便于理解 HTTP/2 协议原理
3. **向后兼容**: 同一端口支持 HTTP/1.0 和 HTTP/2 协议
4. **简化实现**: 聚焦核心功能，禁用服务器推送等高级特性

### 技术选型

- **语言**: C (与现有代码保持一致)
- **并发模型**: 多线程 (pthread)，每个连接一个线程
- **协议升级**: 支持 h2c (HTTP/2 over cleartext) 和直接 HTTP/2 连接

## Architecture

### 系统架构图

```mermaid
graph TB
    subgraph "TinyHTTPD Server"
        Main[main.c<br/>主入口] --> PD[Protocol Detector<br/>协议检测]
        PD -->|HTTP/1.0| H1[HTTP/1.0 Handler<br/>现有处理逻辑]
        PD -->|HTTP/2| H2[HTTP/2 Handler<br/>新增模块]
        
        subgraph "HTTP/2 Core Modules"
            H2 --> CH[Connection Handler<br/>连接管理]
            CH --> FP[Frame Parser<br/>帧解析]
            CH --> FS[Frame Serializer<br/>帧序列化]
            CH --> SM[Stream Manager<br/>流管理]
            CH --> SH[Settings Handler<br/>设置处理]
            CH --> FC[Flow Controller<br/>流量控制]
            
            subgraph "HPACK Module"
                HP[HPACK Encoder/Decoder]
                ST[Static Table]
                DT[Dynamic Table]
            end
            
            FP --> HP
            FS --> HP
        end
        
        H1 --> SF[serve_file<br/>静态文件]
        H1 --> CGI[execute_cgi<br/>CGI执行]
        SM --> SF
        SM --> CGI
    end
    
    Client[客户端] --> Main
```

### 模块职责

| 模块 | 职责 | 文件 |
|------|------|------|
| Protocol Detector | 检测连接使用的协议版本 | httpd.c |
| Connection Handler | 管理 HTTP/2 连接生命周期 | http2_connection.c |
| Frame Parser | 解析 HTTP/2 二进制帧 | http2_frame.c |
| Frame Serializer | 序列化 HTTP/2 帧 | http2_frame.c |
| Stream Manager | 管理多路复用流 | http2_stream.c |
| Settings Handler | 处理 SETTINGS 帧 | http2_settings.c |
| Flow Controller | 流量控制 | http2_flow.c |
| HPACK | 头部压缩/解压缩 | hpack.c |

## Components and Interfaces

### 1. 协议检测器 (Protocol Detector)

```c
// 在 httpd.c 中修改 accept_request 函数
typedef enum {
    PROTO_HTTP1,
    PROTO_HTTP2_DIRECT,
    PROTO_HTTP2_UPGRADE
} protocol_type_t;

protocol_type_t detect_protocol(int client, char *buf, size_t *len);
```

协议检测逻辑：
1. 读取前 24 字节
2. 如果匹配 HTTP/2 连接前言魔数，返回 `PROTO_HTTP2_DIRECT`
3. 如果是 HTTP/1.1 请求且包含 `Upgrade: h2c`，返回 `PROTO_HTTP2_UPGRADE`
4. 否则返回 `PROTO_HTTP1`

### 2. HTTP/2 连接处理器 (Connection Handler)

```c
// http2_connection.h
typedef struct http2_connection {
    int socket_fd;
    http2_settings_t local_settings;
    http2_settings_t peer_settings;
    hpack_context_t *hpack_encoder;
    hpack_context_t *hpack_decoder;
    stream_manager_t *stream_mgr;
    flow_control_t *flow_ctrl;
    uint32_t last_stream_id;
    int goaway_sent;
} http2_connection_t;

// 连接生命周期管理
http2_connection_t *http2_connection_create(int socket_fd);
void http2_connection_destroy(http2_connection_t *conn);
int http2_connection_run(http2_connection_t *conn);

// 连接前言处理
int http2_handle_preface(http2_connection_t *conn);
int http2_send_initial_settings(http2_connection_t *conn);
```

### 3. 帧解析器与序列化器 (Frame Parser/Serializer)

```c
// http2_frame.h
#define HTTP2_FRAME_HEADER_SIZE 9

// 帧类型定义
typedef enum {
    HTTP2_FRAME_DATA          = 0x0,
    HTTP2_FRAME_HEADERS       = 0x1,
    HTTP2_FRAME_PRIORITY      = 0x2,
    HTTP2_FRAME_RST_STREAM    = 0x3,
    HTTP2_FRAME_SETTINGS      = 0x4,
    HTTP2_FRAME_PUSH_PROMISE  = 0x5,
    HTTP2_FRAME_PING          = 0x6,
    HTTP2_FRAME_GOAWAY        = 0x7,
    HTTP2_FRAME_WINDOW_UPDATE = 0x8,
    HTTP2_FRAME_CONTINUATION  = 0x9
} http2_frame_type_t;

// 帧标志
#define HTTP2_FLAG_END_STREAM  0x01
#define HTTP2_FLAG_END_HEADERS 0x04
#define HTTP2_FLAG_PADDED      0x08
#define HTTP2_FLAG_PRIORITY    0x20
#define HTTP2_FLAG_ACK         0x01

// 帧结构
typedef struct http2_frame {
    uint32_t length;      // 24-bit payload length
    uint8_t type;         // frame type
    uint8_t flags;        // frame flags
    uint32_t stream_id;   // 31-bit stream identifier
    uint8_t *payload;     // frame payload
} http2_frame_t;

// 帧解析
int http2_frame_parse(const uint8_t *data, size_t len, http2_frame_t *frame);
int http2_frame_parse_header(const uint8_t *data, http2_frame_t *frame);

// 帧序列化
int http2_frame_serialize(const http2_frame_t *frame, uint8_t *buf, size_t buf_size);
size_t http2_frame_size(const http2_frame_t *frame);

// 帧发送辅助函数
int http2_send_frame(http2_connection_t *conn, const http2_frame_t *frame);
int http2_send_settings(http2_connection_t *conn, int ack);
int http2_send_goaway(http2_connection_t *conn, uint32_t last_stream_id, uint32_t error_code);
int http2_send_rst_stream(http2_connection_t *conn, uint32_t stream_id, uint32_t error_code);
int http2_send_ping(http2_connection_t *conn, const uint8_t *data, int ack);
int http2_send_window_update(http2_connection_t *conn, uint32_t stream_id, uint32_t increment);
```

### 4. HPACK 编解码器

```c
// hpack.h
#define HPACK_STATIC_TABLE_SIZE 61
#define HPACK_DEFAULT_DYNAMIC_TABLE_SIZE 4096

// 头部字段
typedef struct hpack_header {
    char *name;
    char *value;
} hpack_header_t;

// 头部列表
typedef struct hpack_header_list {
    hpack_header_t *headers;
    size_t count;
    size_t capacity;
} hpack_header_list_t;

// 动态表条目
typedef struct hpack_entry {
    char *name;
    char *value;
    size_t size;  // name_len + value_len + 32
} hpack_entry_t;

// HPACK 上下文
typedef struct hpack_context {
    hpack_entry_t *dynamic_table;
    size_t dynamic_table_count;
    size_t dynamic_table_size;
    size_t dynamic_table_max_size;
} hpack_context_t;

// 上下文管理
hpack_context_t *hpack_context_create(size_t max_size);
void hpack_context_destroy(hpack_context_t *ctx);
int hpack_context_resize(hpack_context_t *ctx, size_t new_max_size);

// 解码
int hpack_decode(hpack_context_t *ctx, const uint8_t *data, size_t len, 
                 hpack_header_list_t *headers);

// 编码
int hpack_encode(hpack_context_t *ctx, const hpack_header_list_t *headers,
                 uint8_t *buf, size_t buf_size, size_t *out_len);

// Huffman 编解码
int hpack_huffman_decode(const uint8_t *data, size_t len, char *out, size_t out_size);
int hpack_huffman_encode(const char *str, size_t len, uint8_t *out, size_t out_size, size_t *out_len);

// 头部列表操作
hpack_header_list_t *hpack_header_list_create(void);
void hpack_header_list_destroy(hpack_header_list_t *list);
int hpack_header_list_add(hpack_header_list_t *list, const char *name, const char *value);
const char *hpack_header_list_get(const hpack_header_list_t *list, const char *name);
```

### 5. 流管理器 (Stream Manager)

```c
// http2_stream.h
typedef enum {
    STREAM_STATE_IDLE,
    STREAM_STATE_OPEN,
    STREAM_STATE_HALF_CLOSED_LOCAL,
    STREAM_STATE_HALF_CLOSED_REMOTE,
    STREAM_STATE_CLOSED
} stream_state_t;

typedef struct http2_stream {
    uint32_t id;
    stream_state_t state;
    int32_t send_window;
    int32_t recv_window;
    hpack_header_list_t *request_headers;
    uint8_t *request_body;
    size_t request_body_len;
    size_t request_body_capacity;
} http2_stream_t;

typedef struct stream_manager {
    http2_stream_t **streams;
    size_t stream_count;
    size_t stream_capacity;
    uint32_t max_stream_id;
    uint32_t max_concurrent_streams;
    int32_t initial_window_size;
} stream_manager_t;

// 流管理器操作
stream_manager_t *stream_manager_create(uint32_t max_concurrent, int32_t initial_window);
void stream_manager_destroy(stream_manager_t *mgr);

// 流操作
http2_stream_t *stream_manager_create_stream(stream_manager_t *mgr, uint32_t stream_id);
http2_stream_t *stream_manager_get_stream(stream_manager_t *mgr, uint32_t stream_id);
int stream_manager_close_stream(stream_manager_t *mgr, uint32_t stream_id);
int stream_manager_validate_stream_id(stream_manager_t *mgr, uint32_t stream_id);
size_t stream_manager_active_count(stream_manager_t *mgr);
```

### 6. 流量控制器 (Flow Controller)

```c
// http2_flow.h
#define HTTP2_DEFAULT_WINDOW_SIZE 65535
#define HTTP2_MAX_WINDOW_SIZE 0x7FFFFFFF

typedef struct flow_control {
    int32_t connection_send_window;
    int32_t connection_recv_window;
} flow_control_t;

flow_control_t *flow_control_create(int32_t initial_window);
void flow_control_destroy(flow_control_t *fc);

// 窗口操作
int flow_control_consume_send(flow_control_t *fc, http2_stream_t *stream, size_t size);
int flow_control_consume_recv(flow_control_t *fc, http2_stream_t *stream, size_t size);
int flow_control_update_window(flow_control_t *fc, http2_stream_t *stream, int32_t increment);
int flow_control_can_send(flow_control_t *fc, http2_stream_t *stream, size_t size);
```

### 7. Settings 处理器

```c
// http2_settings.h
typedef enum {
    HTTP2_SETTINGS_HEADER_TABLE_SIZE      = 0x1,
    HTTP2_SETTINGS_ENABLE_PUSH            = 0x2,
    HTTP2_SETTINGS_MAX_CONCURRENT_STREAMS = 0x3,
    HTTP2_SETTINGS_INITIAL_WINDOW_SIZE    = 0x4,
    HTTP2_SETTINGS_MAX_FRAME_SIZE         = 0x5,
    HTTP2_SETTINGS_MAX_HEADER_LIST_SIZE   = 0x6
} http2_settings_id_t;

typedef struct http2_settings {
    uint32_t header_table_size;
    uint32_t enable_push;
    uint32_t max_concurrent_streams;
    uint32_t initial_window_size;
    uint32_t max_frame_size;
    uint32_t max_header_list_size;
} http2_settings_t;

// 默认设置
void http2_settings_init_defaults(http2_settings_t *settings);

// 解析和验证
int http2_settings_parse(const uint8_t *payload, size_t len, http2_settings_t *settings);
int http2_settings_validate(const http2_settings_t *settings);

// 序列化
int http2_settings_serialize(const http2_settings_t *settings, uint8_t *buf, size_t buf_size, size_t *out_len);
```

## Data Models

### HTTP/2 帧格式

```
+-----------------------------------------------+
|                 Length (24)                   |
+---------------+---------------+---------------+
|   Type (8)    |   Flags (8)   |
+-+-------------+---------------+-------------------------------+
|R|                 Stream Identifier (31)                      |
+=+=============================================================+
|                   Frame Payload (0...)                      ...
+---------------------------------------------------------------+
```

### 帧类型载荷结构

#### DATA 帧 (0x0)
```
+---------------+
|Pad Length? (8)|
+---------------+-----------------------------------------------+
|                            Data (*)                         ...
+---------------------------------------------------------------+
|                           Padding (*)                       ...
+---------------------------------------------------------------+
```

#### HEADERS 帧 (0x1)
```
+---------------+
|Pad Length? (8)|
+-+-------------+-----------------------------------------------+
|E|                 Stream Dependency? (31)                     |
+-+-------------+-----------------------------------------------+
|  Weight? (8)  |
+-+-------------+-----------------------------------------------+
|                   Header Block Fragment (*)                 ...
+---------------------------------------------------------------+
|                           Padding (*)                       ...
+---------------------------------------------------------------+
```

#### SETTINGS 帧 (0x4)
```
+-------------------------------+
|       Identifier (16)         |
+-------------------------------+-------------------------------+
|                        Value (32)                             |
+---------------------------------------------------------------+
```
每个设置项 6 字节，可包含多个设置项。

#### WINDOW_UPDATE 帧 (0x8)
```
+-+-------------------------------------------------------------+
|R|              Window Size Increment (31)                     |
+-+-------------------------------------------------------------+
```

#### GOAWAY 帧 (0x7)
```
+-+-------------------------------------------------------------+
|R|                  Last-Stream-ID (31)                        |
+-+-------------------------------------------------------------+
|                      Error Code (32)                          |
+---------------------------------------------------------------+
|                  Additional Debug Data (*)                    |
+---------------------------------------------------------------+
```

### HPACK 静态表 (部分)

| Index | Header Name | Header Value |
|-------|-------------|--------------|
| 1 | :authority | |
| 2 | :method | GET |
| 3 | :method | POST |
| 4 | :path | / |
| 5 | :path | /index.html |
| 6 | :scheme | http |
| 7 | :scheme | https |
| 8 | :status | 200 |
| ... | ... | ... |
| 61 | www-authenticate | |

### 错误码定义

```c
typedef enum {
    HTTP2_NO_ERROR            = 0x0,
    HTTP2_PROTOCOL_ERROR      = 0x1,
    HTTP2_INTERNAL_ERROR      = 0x2,
    HTTP2_FLOW_CONTROL_ERROR  = 0x3,
    HTTP2_SETTINGS_TIMEOUT    = 0x4,
    HTTP2_STREAM_CLOSED       = 0x5,
    HTTP2_FRAME_SIZE_ERROR    = 0x6,
    HTTP2_REFUSED_STREAM      = 0x7,
    HTTP2_CANCEL              = 0x8,
    HTTP2_COMPRESSION_ERROR   = 0x9,
    HTTP2_CONNECT_ERROR       = 0xa,
    HTTP2_ENHANCE_YOUR_CALM   = 0xb,
    HTTP2_INADEQUATE_SECURITY = 0xc,
    HTTP2_HTTP_1_1_REQUIRED   = 0xd
} http2_error_code_t;
```

### 连接状态机

```mermaid
stateDiagram-v2
    [*] --> WaitingPreface: 接受连接
    WaitingPreface --> Active: 收到有效连接前言
    WaitingPreface --> [*]: 无效前言，关闭连接
    Active --> Active: 处理帧
    Active --> GoingAway: 发送 GOAWAY
    GoingAway --> [*]: 完成剩余流处理
    Active --> [*]: 连接错误
```

### 流状态机

```mermaid
stateDiagram-v2
    idle --> open: 收到 HEADERS
    open --> half_closed_remote: 收到 END_STREAM
    open --> half_closed_local: 发送 END_STREAM
    open --> closed: 收到/发送 RST_STREAM
    half_closed_remote --> closed: 发送 END_STREAM
    half_closed_local --> closed: 收到 END_STREAM
    half_closed_remote --> closed: 收到/发送 RST_STREAM
    half_closed_local --> closed: 收到/发送 RST_STREAM
```



## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system—essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

### Property 1: 帧解析序列化往返一致性

*For any* 有效的 HTTP/2 帧对象，将其序列化为二进制格式后再解析，应当产生与原始帧等价的帧对象（长度、类型、标志、流 ID 和载荷完全相同）。

**Validates: Requirements 2.1, 2.2, 2.6, 2.7**

### Property 2: HPACK 编解码往返一致性

*For any* 有效的 HTTP 头部字段列表，使用 HPACK 编码后再解码，应当产生与原始头部列表等价的头部字段列表（所有头部名称和值完全相同，顺序保持一致）。

**Validates: Requirements 3.1, 3.3, 3.4, 3.7, 3.9**

### Property 3: Huffman 编解码往返一致性

*For any* 有效的 ASCII 字符串，使用 Huffman 编码后再解码，应当产生与原始字符串完全相同的结果。

**Validates: Requirements 3.5, 3.8**

### Property 4: 流 ID 验证规则

*For any* 客户端发起的流 ID，流管理器应当验证该 ID 为奇数且严格大于之前接受的最大流 ID。对于有效的流 ID，应当成功创建流；对于无效的流 ID，应当返回 PROTOCOL_ERROR。

**Validates: Requirements 4.2**

### Property 5: 流状态转换正确性

*For any* 处于 open 状态的流，当收到带有 END_STREAM 标志的帧时，流状态应当转换为 half-closed (remote)；当收到 RST_STREAM 帧时，流状态应当立即转换为 closed。

**Validates: Requirements 4.4, 4.5, 4.6**

### Property 6: 并发流数量限制

*For any* 流管理器配置的 max_concurrent_streams 值 N，活跃流的数量永远不应超过 N。当活跃流数量达到 N 时，新的流创建请求应当被拒绝并返回 REFUSED_STREAM 错误。

**Validates: Requirements 4.7**

### Property 7: 流量控制窗口不变量

*For any* 连接和流，发送 DATA 帧后，连接级和流级发送窗口应当减少相应的字节数；收到 WINDOW_UPDATE 帧后，相应的窗口应当增加指定的增量。窗口大小永远不应超过 2^31-1。

**Validates: Requirements 6.1, 6.2, 6.3, 6.5**

### Property 8: 流量控制阻塞行为

*For any* 发送窗口大小为 W 的连接或流，当尝试发送大小为 S > W 的数据时，发送操作应当被阻塞，直到收到足够的 WINDOW_UPDATE 帧使窗口大小 >= S。

**Validates: Requirements 6.4**

### Property 9: SETTINGS 参数验证

*For any* SETTINGS 帧载荷，解析后的参数值应当在 RFC 7540 规定的有效范围内：INITIAL_WINDOW_SIZE <= 2^31-1，MAX_FRAME_SIZE 在 [16384, 16777215] 范围内。超出范围的值应当返回相应的错误码。

**Validates: Requirements 7.2**

### Property 10: GOAWAY 帧内容正确性

*For any* 发送的 GOAWAY 帧，应当包含正确的最后处理流 ID（即服务器成功处理的最大流 ID）和适当的错误码。

**Validates: Requirements 8.3**

### Property 11: PING 响应正确性

*For any* 收到的不带 ACK 标志的 PING 帧，服务器应当发送一个带有 ACK 标志的 PING 响应帧，且响应帧的载荷与请求帧的载荷完全相同（8 字节）。

**Validates: Requirements 8.4**

### Property 12: 协议升级响应格式

*For any* 成功的 h2c 协议升级，服务器发送的 HTTP/1.1 101 Switching Protocols 响应应当包含 "Upgrade: h2c" 头部。

**Validates: Requirements 9.5**

### Property 13: 连接前言验证

*For any* 接收到的连接前言，如果前 24 字节完全匹配 HTTP/2 魔数 "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"，则应当被识别为有效的 HTTP/2 连接；否则应当被拒绝。

**Validates: Requirements 1.1**

## Error Handling

### 连接级错误处理

当检测到以下连接级错误时，服务器应当发送 GOAWAY 帧并关闭连接：

| 错误场景 | 错误码 | 处理方式 |
|---------|--------|---------|
| 无效的连接前言 | PROTOCOL_ERROR | 直接关闭 TCP 连接 |
| 帧长度超过 MAX_FRAME_SIZE | FRAME_SIZE_ERROR | 发送 GOAWAY 后关闭 |
| 无效的流 ID | PROTOCOL_ERROR | 发送 GOAWAY 后关闭 |
| SETTINGS 参数无效 | PROTOCOL_ERROR 或 FLOW_CONTROL_ERROR | 发送 GOAWAY 后关闭 |
| HPACK 解码错误 | COMPRESSION_ERROR | 发送 GOAWAY 后关闭 |
| 窗口大小溢出 | FLOW_CONTROL_ERROR | 发送 GOAWAY 后关闭 |

### 流级错误处理

当检测到以下流级错误时，服务器应当发送 RST_STREAM 帧关闭该流：

| 错误场景 | 错误码 | 处理方式 |
|---------|--------|---------|
| 在 closed 流上收到帧 | STREAM_CLOSED | 发送 RST_STREAM |
| 并发流数量超限 | REFUSED_STREAM | 发送 RST_STREAM |
| 请求缺少必需伪头部 | PROTOCOL_ERROR | 发送 RST_STREAM |
| 内部处理错误 | INTERNAL_ERROR | 发送 RST_STREAM |

### 错误恢复策略

```c
// 错误处理函数
void http2_handle_connection_error(http2_connection_t *conn, uint32_t error_code) {
    if (!conn->goaway_sent) {
        http2_send_goaway(conn, conn->last_stream_id, error_code);
        conn->goaway_sent = 1;
    }
    // 等待已处理的流完成后关闭连接
}

void http2_handle_stream_error(http2_connection_t *conn, uint32_t stream_id, uint32_t error_code) {
    http2_send_rst_stream(conn, stream_id, error_code);
    stream_manager_close_stream(conn->stream_mgr, stream_id);
}
```

## Testing Strategy

### 测试框架选择

- **单元测试**: 使用 [Check](https://libcheck.github.io/check/) 或 [Unity](http://www.throwtheswitch.org/unity) C 测试框架
- **属性测试**: 使用 [theft](https://github.com/silentbicycle/theft) C 属性测试库
- **集成测试**: 使用 curl 和 nghttp2 客户端工具

### 单元测试覆盖

单元测试应聚焦于：
- 特定示例和边界情况
- 组件间集成点
- 错误条件处理

| 测试模块 | 测试重点 |
|---------|---------|
| http2_frame | 各类型帧的解析和序列化 |
| hpack | 静态表查找、动态表操作、Huffman 编解码 |
| http2_stream | 流状态转换、流 ID 验证 |
| http2_flow | 窗口大小计算、溢出检测 |
| http2_settings | 参数解析、范围验证 |

### 属性测试配置

属性测试应使用 theft 库，每个属性测试至少运行 100 次迭代。

```c
// 属性测试示例配置
struct theft_run_config config = {
    .name = "frame_roundtrip",
    .prop1 = prop_frame_roundtrip,
    .type_info = { &frame_type_info },
    .trials = 100,
    .seed = theft_seed_of_time(),
};
```

每个属性测试必须包含注释引用设计文档中的属性：

```c
// Feature: http2-support, Property 1: 帧解析序列化往返一致性
// For any 有效的 HTTP/2 帧对象，将其序列化为二进制格式后再解析，
// 应当产生与原始帧等价的帧对象
static enum theft_trial_res prop_frame_roundtrip(struct theft *t, void *arg) {
    http2_frame_t *frame = (http2_frame_t *)arg;
    // ... 测试实现
}
```

### 属性测试实现计划

| 属性 | 生成器 | 验证逻辑 |
|-----|--------|---------|
| Property 1 | 生成随机有效帧 | 序列化 -> 解析 -> 比较 |
| Property 2 | 生成随机头部列表 | 编码 -> 解码 -> 比较 |
| Property 3 | 生成随机 ASCII 字符串 | Huffman 编码 -> 解码 -> 比较 |
| Property 4 | 生成随机流 ID 序列 | 验证奇数且递增 |
| Property 5 | 生成随机帧序列 | 验证状态转换 |
| Property 6 | 生成随机流创建请求 | 验证并发限制 |
| Property 7 | 生成随机 DATA/WINDOW_UPDATE 序列 | 验证窗口计算 |
| Property 8 | 生成窗口耗尽场景 | 验证阻塞行为 |
| Property 9 | 生成随机 SETTINGS 参数 | 验证范围检查 |
| Property 10 | 生成错误场景 | 验证 GOAWAY 内容 |
| Property 11 | 生成随机 PING 载荷 | 验证响应匹配 |
| Property 12 | 生成升级请求 | 验证响应头部 |
| Property 13 | 生成随机 24 字节序列 | 验证魔数匹配 |

### 集成测试

使用 nghttp2 客户端进行端到端测试：

```bash
# 测试 HTTP/2 直接连接
nghttp -v http://localhost:4000/index.html

# 测试 h2c 升级
nghttp -v --upgrade http://localhost:4000/index.html

# 测试并发请求
nghttp -v -m 10 http://localhost:4000/index.html
```

### 测试优先级

1. **高优先级**: 帧解析/序列化、HPACK 编解码（核心协议功能）
2. **中优先级**: 流管理、流量控制（多路复用功能）
3. **低优先级**: 协议升级、错误处理（边缘场景）

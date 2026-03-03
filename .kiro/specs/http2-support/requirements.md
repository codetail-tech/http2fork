# Requirements Document

## Introduction

本文档定义了为 TinyHTTPD 教学项目添加 HTTP/2 协议支持的需求。TinyHTTPD 是一个用 C 语言编写的微型 HTTP 服务器，当前仅支持 HTTP/1.0 协议。本次升级旨在引入 HTTP/2 核心特性，同时保持代码的简洁性和教学价值。

HTTP/2 是 HTTP 协议的重大升级，引入了二进制分帧、多路复用、头部压缩（HPACK）和服务器推送等特性。考虑到教学项目的定位，本实现将聚焦于核心协议机制，采用简化但符合规范的实现方式。

## Glossary

- **HTTP2_Server**: TinyHTTPD 服务器的 HTTP/2 协议处理模块
- **Connection_Handler**: 负责管理单个 HTTP/2 连接的组件
- **Frame_Parser**: 解析 HTTP/2 二进制帧的组件
- **Frame_Serializer**: 将 HTTP/2 帧序列化为二进制格式的组件
- **Stream_Manager**: 管理 HTTP/2 连接中多个流的组件
- **HPACK_Encoder**: 使用 HPACK 算法压缩 HTTP 头部的组件
- **HPACK_Decoder**: 使用 HPACK 算法解压缩 HTTP 头部的组件
- **Settings_Handler**: 处理 HTTP/2 SETTINGS 帧的组件
- **Flow_Controller**: 管理 HTTP/2 流量控制的组件
- **Connection_Preface**: HTTP/2 连接前言，包含客户端魔数和初始 SETTINGS 帧
- **Frame**: HTTP/2 协议的基本通信单元，包含 9 字节头部和可变长度载荷
- **Stream**: HTTP/2 中的双向字节流，用于承载单个请求/响应对
- **Stream_ID**: 流的唯一标识符，客户端发起的流使用奇数 ID
- **HPACK**: HTTP/2 头部压缩算法
- **Static_Table**: HPACK 预定义的 61 个常用头部字段表
- **Dynamic_Table**: HPACK 运行时维护的头部字段缓存表
- **Window_Size**: 流量控制窗口大小，控制发送方可发送的数据量

## Requirements

### Requirement 1: HTTP/2 连接建立

**User Story:** 作为客户端，我希望能够与服务器建立 HTTP/2 连接，以便使用 HTTP/2 协议进行通信。

#### Acceptance Criteria

1. WHEN 客户端发送 HTTP/2 连接前言（24 字节魔数 "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"），THE Connection_Handler SHALL 验证魔数的正确性
2. IF 连接前言魔数不正确，THEN THE Connection_Handler SHALL 关闭 TCP 连接并记录错误
3. WHEN 连接前言验证成功，THE Settings_Handler SHALL 发送服务器的初始 SETTINGS 帧
4. WHEN 收到客户端的初始 SETTINGS 帧，THE Settings_Handler SHALL 解析并应用设置参数
5. WHEN 成功处理客户端的 SETTINGS 帧，THE Settings_Handler SHALL 发送 SETTINGS ACK 帧
6. THE HTTP2_Server SHALL 支持 h2c（HTTP/2 over cleartext TCP）升级方式

### Requirement 2: HTTP/2 帧解析与序列化

**User Story:** 作为开发者，我希望服务器能够正确解析和生成 HTTP/2 帧，以便实现协议通信。

#### Acceptance Criteria

1. THE Frame_Parser SHALL 解析符合 RFC 7540 规范的 HTTP/2 帧格式（9 字节头部 + 载荷）
2. WHEN 收到帧数据，THE Frame_Parser SHALL 提取帧长度（24位）、类型（8位）、标志（8位）、流 ID（31位）
3. THE Frame_Parser SHALL 支持以下帧类型：DATA (0x0)、HEADERS (0x1)、PRIORITY (0x2)、RST_STREAM (0x3)、SETTINGS (0x4)、PING (0x6)、GOAWAY (0x7)、WINDOW_UPDATE (0x8)
4. IF 帧长度超过 SETTINGS_MAX_FRAME_SIZE 设置值，THEN THE Frame_Parser SHALL 返回 FRAME_SIZE_ERROR 错误
5. IF 收到未知帧类型，THEN THE Frame_Parser SHALL 忽略该帧并继续处理
6. THE Frame_Serializer SHALL 将帧结构序列化为符合 RFC 7540 规范的二进制格式
7. FOR ALL 有效的 Frame 对象，解析后序列化再解析 SHALL 产生等价的 Frame 对象（往返一致性）

### Requirement 3: HPACK 头部压缩

**User Story:** 作为开发者，我希望服务器支持 HPACK 头部压缩，以便减少头部传输开销。

#### Acceptance Criteria

1. THE HPACK_Decoder SHALL 使用 RFC 7541 定义的 61 条目静态表解码头部字段
2. THE HPACK_Decoder SHALL 维护动态表以存储最近使用的头部字段
3. WHEN 收到索引头部字段表示，THE HPACK_Decoder SHALL 从静态表或动态表中查找对应的头部名值对
4. WHEN 收到字面头部字段表示，THE HPACK_Decoder SHALL 解码头部名称和值，并根据索引标志决定是否加入动态表
5. THE HPACK_Decoder SHALL 支持 Huffman 编码的字符串解码
6. WHEN 收到动态表大小更新指令，THE HPACK_Decoder SHALL 调整动态表最大容量并执行必要的条目驱逐
7. THE HPACK_Encoder SHALL 使用静态表和动态表压缩头部字段
8. THE HPACK_Encoder SHALL 支持 Huffman 编码的字符串编码
9. FOR ALL 有效的头部字段列表，编码后解码 SHALL 产生等价的头部字段列表（往返一致性）

### Requirement 4: 流管理

**User Story:** 作为客户端，我希望能够在单个连接上并发发送多个请求，以便提高通信效率。

#### Acceptance Criteria

1. THE Stream_Manager SHALL 为每个新请求创建独立的流对象
2. WHEN 收到客户端发起的请求，THE Stream_Manager SHALL 验证流 ID 为奇数且大于之前使用的最大流 ID
3. IF 流 ID 无效，THEN THE Stream_Manager SHALL 返回 PROTOCOL_ERROR 并发送 GOAWAY 帧
4. THE Stream_Manager SHALL 跟踪每个流的状态（idle、open、half-closed、closed）
5. WHEN 收到带有 END_STREAM 标志的帧，THE Stream_Manager SHALL 将流状态转换为 half-closed 或 closed
6. WHEN 收到 RST_STREAM 帧，THE Stream_Manager SHALL 立即关闭指定流
7. THE Stream_Manager SHALL 限制并发流数量不超过 SETTINGS_MAX_CONCURRENT_STREAMS 设置值
8. IF 并发流数量达到上限，THEN THE Stream_Manager SHALL 拒绝新流并返回 REFUSED_STREAM 错误

### Requirement 5: 请求处理

**User Story:** 作为客户端，我希望服务器能够处理 HTTP/2 格式的请求并返回响应，以便获取所需资源。

#### Acceptance Criteria

1. WHEN 收到 HEADERS 帧，THE HTTP2_Server SHALL 解析伪头部字段（:method、:path、:scheme、:authority）
2. IF 请求缺少必需的伪头部字段，THEN THE HTTP2_Server SHALL 返回 400 Bad Request 响应
3. WHEN 收到 GET 请求，THE HTTP2_Server SHALL 查找并返回请求路径对应的静态文件
4. WHEN 收到 POST 请求，THE HTTP2_Server SHALL 收集 DATA 帧中的请求体并执行 CGI 脚本
5. IF 请求的资源不存在，THEN THE HTTP2_Server SHALL 返回 404 Not Found 响应
6. THE HTTP2_Server SHALL 使用 HEADERS 帧发送响应头部（包含 :status 伪头部）
7. THE HTTP2_Server SHALL 使用 DATA 帧发送响应体，最后一个 DATA 帧设置 END_STREAM 标志

### Requirement 6: 流量控制

**User Story:** 作为开发者，我希望服务器实现流量控制机制，以便防止发送方压垮接收方。

#### Acceptance Criteria

1. THE Flow_Controller SHALL 为每个连接维护连接级流量控制窗口
2. THE Flow_Controller SHALL 为每个流维护流级流量控制窗口
3. WHEN 发送 DATA 帧，THE Flow_Controller SHALL 减少相应的连接级和流级窗口大小
4. IF 窗口大小不足以发送数据，THEN THE Flow_Controller SHALL 阻塞发送直到收到 WINDOW_UPDATE 帧
5. WHEN 收到 WINDOW_UPDATE 帧，THE Flow_Controller SHALL 增加指定流或连接的窗口大小
6. IF WINDOW_UPDATE 导致窗口大小溢出（超过 2^31-1），THEN THE Flow_Controller SHALL 返回 FLOW_CONTROL_ERROR
7. THE Flow_Controller SHALL 使用默认初始窗口大小 65535 字节

### Requirement 7: SETTINGS 参数处理

**User Story:** 作为开发者，我希望服务器能够协商连接参数，以便优化通信性能。

#### Acceptance Criteria

1. THE Settings_Handler SHALL 支持以下设置参数：HEADER_TABLE_SIZE、ENABLE_PUSH、MAX_CONCURRENT_STREAMS、INITIAL_WINDOW_SIZE、MAX_FRAME_SIZE
2. WHEN 收到 SETTINGS 帧，THE Settings_Handler SHALL 验证参数值在有效范围内
3. IF INITIAL_WINDOW_SIZE 超过 2^31-1，THEN THE Settings_Handler SHALL 返回 FLOW_CONTROL_ERROR
4. IF MAX_FRAME_SIZE 不在 16384 到 16777215 范围内，THEN THE Settings_Handler SHALL 返回 PROTOCOL_ERROR
5. WHEN 设置参数更新成功，THE Settings_Handler SHALL 发送 SETTINGS ACK 帧
6. THE HTTP2_Server SHALL 将 ENABLE_PUSH 设置为 0（禁用服务器推送以保持简洁性）

### Requirement 8: 错误处理

**User Story:** 作为开发者，我希望服务器能够正确处理协议错误，以便保持连接稳定性。

#### Acceptance Criteria

1. WHEN 检测到连接级错误，THE HTTP2_Server SHALL 发送 GOAWAY 帧并关闭连接
2. WHEN 检测到流级错误，THE HTTP2_Server SHALL 发送 RST_STREAM 帧关闭该流
3. THE HTTP2_Server SHALL 在 GOAWAY 帧中包含最后处理的流 ID 和错误码
4. WHEN 收到 PING 帧，THE HTTP2_Server SHALL 发送带有 ACK 标志的 PING 响应帧
5. IF 收到带有 ACK 标志的 SETTINGS 帧且载荷非空，THEN THE HTTP2_Server SHALL 返回 FRAME_SIZE_ERROR
6. THE HTTP2_Server SHALL 支持以下错误码：NO_ERROR (0x0)、PROTOCOL_ERROR (0x1)、INTERNAL_ERROR (0x2)、FLOW_CONTROL_ERROR (0x3)、SETTINGS_TIMEOUT (0x4)、STREAM_CLOSED (0x5)、FRAME_SIZE_ERROR (0x6)、REFUSED_STREAM (0x7)

### Requirement 9: 协议版本兼容

**User Story:** 作为用户，我希望服务器同时支持 HTTP/1.0 和 HTTP/2，以便兼容不同的客户端。

#### Acceptance Criteria

1. THE HTTP2_Server SHALL 在同一端口上同时支持 HTTP/1.0 和 HTTP/2 协议
2. WHEN 收到 HTTP/1.1 Upgrade 请求头包含 "h2c"，THE HTTP2_Server SHALL 切换到 HTTP/2 协议
3. WHEN 收到 HTTP/2 连接前言，THE HTTP2_Server SHALL 直接使用 HTTP/2 协议处理
4. WHEN 收到传统 HTTP/1.0 请求，THE HTTP2_Server SHALL 使用现有的 HTTP/1.0 处理逻辑
5. THE HTTP2_Server SHALL 在 HTTP/1.1 101 Switching Protocols 响应中包含 Upgrade: h2c 头部

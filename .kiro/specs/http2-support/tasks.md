# Implementation Plan: HTTP/2 Support

## Overview

本实现计划将 HTTP/2 协议支持分解为可增量执行的编码任务。每个任务构建在前一个任务的基础上，确保代码始终处于可编译和可测试状态。实现顺序遵循自底向上的原则：先实现基础数据结构和工具函数，再构建核心协议组件，最后集成到主服务器。

## Tasks

- [x] 1. 创建项目结构和基础头文件
  - 创建 http2_types.h 定义所有共享类型、常量和错误码
  - 创建 http2_frame.h、hpack.h、http2_stream.h、http2_flow.h、http2_settings.h、http2_connection.h 头文件
  - 配置 Makefile 添加新的编译目标
  - _Requirements: 2.3, 8.6_

- [x] 2. 实现 HTTP/2 帧解析与序列化模块
  - [x] 2.1 实现帧头部解析函数 http2_frame_parse_header
    - 从 9 字节数据中提取长度(24位)、类型(8位)、标志(8位)、流ID(31位)
    - _Requirements: 2.1, 2.2_
  
  - [x] 2.2 实现完整帧解析函数 http2_frame_parse
    - 解析帧头部和载荷
    - 验证帧长度不超过 MAX_FRAME_SIZE
    - 处理未知帧类型（忽略并继续）
    - _Requirements: 2.3, 2.4, 2.5_
  
  - [x] 2.3 实现帧序列化函数 http2_frame_serialize
    - 将帧结构序列化为符合 RFC 7540 的二进制格式
    - _Requirements: 2.6_
  
  - [x] 2.4 编写帧解析序列化属性测试
    - **Property 1: 帧解析序列化往返一致性**
    - **Validates: Requirements 2.1, 2.2, 2.6, 2.7**

- [x] 3. 实现 HPACK 头部压缩模块
  - [x] 3.1 实现 HPACK 静态表
    - 定义 RFC 7541 规定的 61 条目静态表
    - 实现静态表查找函数
    - _Requirements: 3.1_
  
  - [x] 3.2 实现 Huffman 编解码
    - 实现 hpack_huffman_decode 函数
    - 实现 hpack_huffman_encode 函数
    - _Requirements: 3.5, 3.8_
  
  - [x] 3.3 编写 Huffman 编解码属性测试
    - **Property 3: Huffman 编解码往返一致性**
    - **Validates: Requirements 3.5, 3.8**
  
  - [x] 3.4 实现 HPACK 动态表
    - 实现 hpack_context_create/destroy 函数
    - 实现动态表条目添加和驱逐逻辑
    - 实现 hpack_context_resize 函数
    - _Requirements: 3.2, 3.6_
  
  - [x] 3.5 实现 HPACK 解码器
    - 实现索引头部字段解码
    - 实现字面头部字段解码
    - 实现 hpack_decode 主函数
    - _Requirements: 3.3, 3.4_
  
  - [x] 3.6 实现 HPACK 编码器
    - 实现头部字段压缩逻辑
    - 实现 hpack_encode 主函数
    - _Requirements: 3.7_
  
  - [x] 3.7 编写 HPACK 编解码属性测试
    - **Property 2: HPACK 编解码往返一致性**
    - **Validates: Requirements 3.1, 3.3, 3.4, 3.7, 3.9**

- [x] 4. Checkpoint - 确保所有测试通过
  - 确保所有测试通过，如有问题请询问用户。

- [x] 5. 实现 SETTINGS 参数处理模块
  - [x] 5.1 实现 SETTINGS 默认值初始化
    - 实现 http2_settings_init_defaults 函数
    - _Requirements: 7.1_
  
  - [x] 5.2 实现 SETTINGS 帧解析和验证
    - 实现 http2_settings_parse 函数
    - 实现 http2_settings_validate 函数（验证参数范围）
    - _Requirements: 7.2, 7.3, 7.4_
  
  - [x] 5.3 实现 SETTINGS 帧序列化
    - 实现 http2_settings_serialize 函数
    - _Requirements: 7.5_
  
  - [x] 5.4 编写 SETTINGS 参数验证属性测试
    - **Property 9: SETTINGS 参数验证**
    - **Validates: Requirements 7.2**

- [x] 6. 实现流管理模块
  - [x] 6.1 实现流管理器基础结构
    - 实现 stream_manager_create/destroy 函数
    - 实现流数组管理
    - _Requirements: 4.1_
  
  - [x] 6.2 实现流 ID 验证
    - 实现 stream_manager_validate_stream_id 函数
    - 验证流 ID 为奇数且大于之前最大流 ID
    - _Requirements: 4.2, 4.3_
  
  - [x] 6.3 编写流 ID 验证属性测试
    - **Property 4: 流 ID 验证规则**
    - **Validates: Requirements 4.2**
  
  - [x] 6.4 实现流状态管理
    - 实现 stream_manager_create_stream 函数
    - 实现 stream_manager_get_stream 函数
    - 实现 stream_manager_close_stream 函数
    - 实现流状态转换逻辑
    - _Requirements: 4.4, 4.5, 4.6_
  
  - [x] 6.5 编写流状态转换属性测试
    - **Property 5: 流状态转换正确性**
    - **Validates: Requirements 4.4, 4.5, 4.6**
  
  - [x] 6.6 实现并发流数量限制
    - 实现 stream_manager_active_count 函数
    - 在创建流时检查并发限制
    - _Requirements: 4.7, 4.8_
  
  - [x] 6.7 编写并发流限制属性测试
    - **Property 6: 并发流数量限制**
    - **Validates: Requirements 4.7**

- [x] 7. 实现流量控制模块
  - [x] 7.1 实现流量控制器基础结构
    - 实现 flow_control_create/destroy 函数
    - 初始化默认窗口大小 65535 字节
    - _Requirements: 6.1, 6.2, 6.7_
  
  - [x] 7.2 实现窗口消耗和更新
    - 实现 flow_control_consume_send 函数
    - 实现 flow_control_consume_recv 函数
    - 实现 flow_control_update_window 函数
    - 检测窗口溢出（超过 2^31-1）
    - _Requirements: 6.3, 6.5, 6.6_
  
  - [x] 7.3 编写流量控制窗口属性测试
    - **Property 7: 流量控制窗口不变量**
    - **Validates: Requirements 6.1, 6.2, 6.3, 6.5**
  
  - [x] 7.4 实现发送阻塞检查
    - 实现 flow_control_can_send 函数
    - _Requirements: 6.4_
  
  - [x] 7.5 编写流量控制阻塞属性测试
    - **Property 8: 流量控制阻塞行为**
    - **Validates: Requirements 6.4**

- [x] 8. Checkpoint - 确保所有测试通过
  - 确保所有测试通过，如有问题请询问用户。

- [x] 9. 实现 HTTP/2 连接处理器
  - [x] 9.1 实现连接结构管理
    - 实现 http2_connection_create/destroy 函数
    - 初始化 HPACK 上下文、流管理器、流量控制器
    - _Requirements: 1.3, 1.4_
  
  - [x] 9.2 实现连接前言处理
    - 实现 http2_handle_preface 函数
    - 验证 24 字节魔数 "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"
    - _Requirements: 1.1, 1.2_
  
  - [x] 9.3 编写连接前言验证属性测试
    - **Property 13: 连接前言验证**
    - **Validates: Requirements 1.1**
  
  - [x] 9.4 实现初始 SETTINGS 交换
    - 实现 http2_send_initial_settings 函数
    - 处理客户端 SETTINGS 帧并发送 ACK
    - 设置 ENABLE_PUSH = 0
    - _Requirements: 1.3, 1.4, 1.5, 7.6_
  
  - [x] 9.5 实现帧发送辅助函数
    - 实现 http2_send_frame 函数
    - 实现 http2_send_settings 函数
    - 实现 http2_send_goaway 函数
    - 实现 http2_send_rst_stream 函数
    - 实现 http2_send_ping 函数
    - 实现 http2_send_window_update 函数
    - _Requirements: 8.1, 8.2, 8.3, 8.4_
  
  - [x] 9.6 编写 PING 响应属性测试
    - **Property 11: PING 响应正确性**
    - **Validates: Requirements 8.4**
  
  - [x] 9.7 编写 GOAWAY 帧属性测试
    - **Property 10: GOAWAY 帧内容正确性**
    - **Validates: Requirements 8.3**

- [x] 10. 实现请求处理逻辑
  - [x] 10.1 实现 HEADERS 帧处理
    - 解析伪头部字段 (:method, :path, :scheme, :authority)
    - 验证必需伪头部字段存在
    - _Requirements: 5.1, 5.2_
  
  - [x] 10.2 实现 DATA 帧处理
    - 收集请求体数据
    - 处理 END_STREAM 标志
    - _Requirements: 5.4_
  
  - [x] 10.3 实现响应发送
    - 使用 HEADERS 帧发送响应头部（包含 :status）
    - 使用 DATA 帧发送响应体
    - 设置最后一个 DATA 帧的 END_STREAM 标志
    - _Requirements: 5.6, 5.7_
  
  - [x] 10.4 集成现有文件服务和 CGI 处理
    - GET 请求调用 serve_file 函数
    - POST 请求调用 execute_cgi 函数
    - 处理 404 Not Found 响应
    - _Requirements: 5.3, 5.4, 5.5_

- [x] 11. 实现错误处理
  - [x] 11.1 实现连接级错误处理
    - 实现 http2_handle_connection_error 函数
    - 发送 GOAWAY 帧并关闭连接
    - _Requirements: 8.1, 8.3_
  
  - [x] 11.2 实现流级错误处理
    - 实现 http2_handle_stream_error 函数
    - 发送 RST_STREAM 帧关闭流
    - _Requirements: 8.2_
  
  - [x] 11.3 实现 SETTINGS ACK 验证
    - 验证带 ACK 标志的 SETTINGS 帧载荷为空
    - _Requirements: 8.5_

- [x] 12. 实现协议检测和升级
  - [x] 12.1 实现协议检测器
    - 在 httpd.c 中实现 detect_protocol 函数
    - 检测 HTTP/2 直接连接（魔数匹配）
    - 检测 HTTP/1.1 Upgrade: h2c 请求
    - _Requirements: 9.1, 9.3, 9.4_
  
  - [x] 12.2 实现 h2c 协议升级
    - 发送 HTTP/1.1 101 Switching Protocols 响应
    - 包含 Upgrade: h2c 头部
    - _Requirements: 1.6, 9.2, 9.5_
  
  - [x] 12.3 编写协议升级响应属性测试
    - **Property 12: 协议升级响应格式**
    - **Validates: Requirements 9.5**

- [x] 13. 实现主连接循环
  - [x] 13.1 实现 http2_connection_run 函数
    - 处理连接前言
    - 循环读取和处理帧
    - 分发帧到相应处理函数
    - _Requirements: 1.1, 1.3, 1.4, 1.5_
  
  - [x] 13.2 集成到 httpd.c 主循环
    - 修改 accept_request 函数调用协议检测
    - 根据协议类型分发到 HTTP/1.0 或 HTTP/2 处理器
    - _Requirements: 9.1, 9.4_

- [x] 14. Final Checkpoint - 确保所有测试通过
  - 确保所有测试通过，如有问题请询问用户。
  - 使用 nghttp 客户端进行端到端集成测试

## Notes

- 标记 `*` 的任务为可选任务，可跳过以加快 MVP 开发
- 每个任务引用具体需求以确保可追溯性
- 属性测试验证设计文档中定义的正确性属性
- 单元测试验证特定示例和边界情况
- 检查点确保增量验证

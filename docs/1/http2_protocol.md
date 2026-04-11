# HTTP/2 协议详细运行过程

## 概述

HTTP/2 是 HTTP 协议的重大升级，旨在解决 HTTP/1.x 的性能瓶颈。本项目实现了完整的 HTTP/2 协议支持，包括多路复用、头部压缩、流量控制、服务器推送等核心特性。

---

## 协议运行流程

### 1. 连接建立阶段

#### 1.1 协议协商

HTTP/2 支持两种连接方式：

**方式一：TLS + ALPN（推荐）**

```
客户端                          服务器
  |                               |
  | -- Client Hello (ALPN: h2) --> |
  |                               |
  | <-- Server Hello (ALPN: h2) -- |
  |                               |
  | ========== TLS 握手完成 ======= |
  |                               |
  | -- HTTP/2 Connection Preface ->|
```

**方式二：明文升级（h2c）**

```
客户端                          服务器
  |                               |
  | -- GET / HTTP/1.1            --> |
  | -- Upgrade: h2c              --> |
  | -- Connection: Upgrade       --> |
  |                               |
  | <-- 101 Switching Protocols -- |
  |                               |
  | -- HTTP/2 Connection Preface ->|
```

#### 1.2 Connection Preface

HTTP/2 连接建立后，客户端必须发送连接前置字符串：

```
PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n
```

这是一个固定的 24 字节字符串，用于标识 HTTP/2 连接。

#### 1.3 SETTINGS 交换

连接建立后，双方立即交换 SETTINGS 帧：

```cpp
// 服务器发送的 SETTINGS 示例
struct Setting {
    uint16_t identifier;  // 设置项标识
    uint32_t value;       // 设置值
};

// 常见 SETTINGS 参数
const uint16_t SETTINGS_HEADER_TABLE_SIZE = 0x1;      // 头部表大小
const uint16_t SETTINGS_ENABLE_PUSH = 0x2;            // 启用服务器推送
const uint16_t SETTINGS_MAX_CONCURRENT_STREAMS = 0x3; // 最大并发流数
const uint16_t SETTINGS_INITIAL_WINDOW_SIZE = 0x4;    // 初始窗口大小
const uint16_t SETTINGS_MAX_FRAME_SIZE = 0x5;         // 最大帧大小
```

---

### 2. 帧处理阶段

#### 2.1 帧结构

HTTP/2 所有数据都以帧的形式传输：

```
┌─────────────────────────────────────────────────────────────────┐
│                        Frame Header (9 bytes)                  │
├──────────────┬──────────┬──────────┬───────────────────────────┤
│ Length (24)  │ Type (8) │ Flags(8) │ Stream ID (31) + R (1)   │
├──────────────┴──────────┴──────────┴───────────────────────────┤
│                      Frame Payload (0-16384 bytes)            │
└─────────────────────────────────────────────────────────────────┘
```

**帧类型**：

| 类型 | 名称 | 用途 |
|------|------|------|
| 0x0 | DATA | 传输请求/响应体数据 |
| 0x1 | HEADERS | 传输请求/响应头部 |
| 0x2 | PRIORITY | 指定流优先级 |
| 0x3 | RST_STREAM | 终止流 |
| 0x4 | SETTINGS | 配置连接参数 |
| 0x5 | PUSH_PROMISE | 服务器推送 |
| 0x6 | PING | 测量往返时间 |
| 0x7 | GOAWAY | 优雅关闭连接 |
| 0x8 | WINDOW_UPDATE | 流量控制 |
| 0x9 | CONTINUATION | 延续头部块 |

#### 2.2 帧解析流程

```cpp
void Http2Handler::do_read_frame() {
    // 1. 读取 9 字节帧头部
    asio::async_read(socket_, asio::buffer(read_buffer_, 9),
        [this, self](const asio::error_code& ec, size_t) {
            if (!ec) {
                // 2. 解析帧头部
                Http2FrameHeader header;
                Http2FrameHeader::parse(read_buffer_.data(), header);
                
                // 3. 根据长度读取帧负载
                frame_bytes_needed_ = header.length;
                if (frame_bytes_needed_ > 0) {
                    asio::async_read(socket_, 
                        asio::buffer(read_buffer_, frame_bytes_needed_),
                        [this, self, header](const asio::error_code& ec, size_t) {
                            if (!ec) {
                                // 4. 处理帧
                                process_http2_frame(header);
                            }
                        });
                }
            }
        });
}
```

---

### 3. 流管理阶段

#### 3.1 流状态机

HTTP/2 流有严格的状态转换规则：

```
              ┌──────────────────────────────────────────────────────────────┐
              │                        IDLE                                 │
              │              (客户端发送 HEADERS)                           │
              └───────────────────────┬────────────────────────────────────┘
                                      │
                                      ▼
              ┌──────────────────────────────────────────────────────────────┐
              │                        OPEN                                 │
              │  (双向数据传输)                                             │
              └──────────────────┬──────────────────────────┬───────────────┘
                                 │                          │
                    ┌────────────┘                          └────────────┐
                    ▼                                                   ▼
    ┌───────────────────────────┐                    ┌───────────────────────────┐
    │      HALF_CLOSED_LOCAL    │                    │     HALF_CLOSED_REMOTE    │
    │  (服务器发送 END_STREAM)   │                    │  (客户端发送 END_STREAM)   │
    └──────────────┬────────────┘                    └──────────────┬────────────┘
                   │                                              │
                   └──────────────────┬───────────────────────────┘
                                      │
                                      ▼
              ┌──────────────────────────────────────────────────────────────┐
              │                        CLOSED                               │
              │      (流终止，资源释放)                                     │
              └──────────────────────────────────────────────────────────────┘
```

#### 3.2 流创建

```cpp
std::shared_ptr<Http2Stream> Http2StreamManager::create_stream(uint32_t stream_id) {
    // 1. 检查流 ID 是否有效（客户端流必须是奇数）
    if (stream_id % 2 == 0) return nullptr;
    
    // 2. 检查是否超过最大并发流数
    if (streams_.size() >= max_concurrent_streams_) return nullptr;
    
    // 3. 创建新流
    auto stream = std::make_shared<Http2Stream>(stream_id);
    streams_[stream_id] = stream;
    
    return stream;
}
```

#### 3.3 流优先级

HTTP/2 支持流优先级设置：

```cpp
// 优先级帧结构
struct PriorityFrame {
    uint32_t exclusive : 1;    // 是否独占
    uint32_t stream_dependency : 31;  // 依赖的流
    uint8_t weight;            // 权重 (1-256)
};
```

---

### 4. 请求处理阶段

#### 4.1 HEADERS 帧处理

```cpp
void Http2Handler::process_headers_frame(std::unique_ptr<Http2Frame> frame) {
    auto headers_frame = static_cast<HeadersFrame*>(frame.get());
    
    // 1. 获取或创建流
    auto stream = stream_manager_->get_stream(frame->header.stream_id);
    if (!stream) {
        stream = stream_manager_->create_stream(frame->header.stream_id);
    }
    
    // 2. 累积头部块（处理 CONTINUATION 帧）
    if (pending_headers_stream_id_ == frame->header.stream_id) {
        pending_headers_block_.insert(pending_headers_block_.end(),
            headers_frame->header_block.begin(),
            headers_frame->header_block.end());
    } else {
        pending_headers_block_ = headers_frame->header_block;
        pending_headers_stream_id_ = frame->header.stream_id;
    }
    
    // 3. 检查是否是最后一块头部
    if (headers_frame->end_headers()) {
        // 4. 使用 HPACK 解码头部
        std::unordered_map<std::string, std::string> headers;
        hpack_decoder_.decode(pending_headers_block_.data(), 
                            pending_headers_block_.size(), 
                            headers);
        
        // 5. 处理头部
        stream->process_headers(pending_headers_block_, 
                               headers_frame->end_stream(), 
                               hpack_decoder_);
        
        pending_headers_stream_id_ = 0;
        pending_headers_block_.clear();
    }
}
```

#### 4.2 HPACK 解码

HPACK 是 HTTP/2 的头部压缩算法：

```cpp
bool HpackDecoder::decode(const uint8_t* data, size_t length,
    std::unordered_map<std::string, std::string>& headers) {
    
    const uint8_t* ptr = data;
    size_t remaining = length;
    
    while (remaining > 0) {
        // 1. 读取第一个字节判断编码类型
        uint8_t first_byte = *ptr;
        
        if ((first_byte & 0x80) == 0x80) {
            // 索引编码 (Indexed Header Field)
            uint64_t index = read_integer(++ptr, remaining, 7);
            std::string name, value;
            if (get_indexed_field(index, name, value)) {
                headers[name] = value;
            }
        } else if ((first_byte & 0x40) == 0x40) {
            // 字面量编码 + 索引 (Literal Header Field with Indexing)
            // ...
        } else {
            // 字面量编码 (Literal Header Field without Indexing)
            // ...
        }
    }
    
    return true;
}
```

#### 4.3 伪头部处理

HTTP/2 使用伪头部标识请求属性：

```cpp
bool Http2Stream::parse_pseudo_headers(const std::unordered_map<std::string, std::string>& headers) {
    for (const auto& [name, value] : headers) {
        if (name == ":method") {
            request_->method = parse_method(value);
        } else if (name == ":path") {
            request_->path = value;
            // 解析查询参数
            size_t pos = value.find('?');
            if (pos != std::string::npos) {
                parse_query_string(value.substr(pos + 1), request_->query_params);
            }
        } else if (name == ":authority") {
            request_->headers["Host"] = value;
        } else if (name == ":scheme") {
            request_->headers["X-Scheme"] = value;
        }
    }
    return true;
}
```

---

### 5. 响应生成阶段

#### 5.1 响应帧构建

```cpp
std::vector<std::vector<uint8_t>> Http2Stream::get_response_frames(
    HpackEncoder& encoder,
    uint32_t connection_window_size,
    std::shared_ptr<Session> session,
    size_t max_frames) {
    
    std::vector<std::vector<uint8_t>> frames;
    
    // 1. 如果头部未发送，先发送 HEADERS 帧
    if (!headers_sent_) {
        std::unordered_map<std::string, std::string> response_headers;
        response_headers[":status"] = std::to_string((int)response_->status);
        
        // 添加响应头部
        for (const auto& [name, value] : response_->headers) {
            response_headers[name] = value;
        }
        
        // 构建 HEADERS 帧
        auto headers_frame = build_headers_frame(encoder, response_headers, 
                                                response_->skip_body);
        frames.push_back(headers_frame);
        headers_sent_ = true;
    }
    
    // 2. 如果有响应体，生成 DATA 帧
    if (!response_->skip_body && !response_complete_) {
        // 根据窗口大小计算可发送的数据量
        uint32_t window = std::min(window_size_, connection_window_size);
        size_t send_size = std::min(window, response_->body.size() - response_sent_);
        
        if (send_size > 0) {
            auto data_frame = build_data_frame(
                std::vector<uint8_t>(response_->body.begin() + response_sent_,
                                    response_->body.begin() + response_sent_ + send_size),
                (response_sent_ + send_size) == response_->body.size());
            frames.push_back(data_frame);
            response_sent_ += send_size;
            
            // 更新窗口大小
            apply_window_size_delta(-(int32_t)send_size);
        }
    }
    
    return frames;
}
```

#### 5.2 帧序列化

```cpp
std::vector<uint8_t> Http2Stream::build_headers_frame(HpackEncoder& encoder,
    const std::unordered_map<std::string, std::string>& headers,
    bool end_stream) {
    
    // 1. 使用 HPACK 编码头部
    std::vector<uint8_t> header_block = encoder.encode(headers);
    
    // 2. 构建帧头部
    Http2FrameHeader header;
    header.length = header_block.size();
    header.type = static_cast<uint8_t>(Http2FrameType::HEADERS);
    header.flags = end_stream ? static_cast<uint8_t>(Http2FrameFlag::END_STREAM) : 0;
    header.flags |= static_cast<uint8_t>(Http2FrameFlag::END_HEADERS);
    header.stream_id = stream_id_;
    header.reserved = false;
    
    // 3. 序列化帧
    std::vector<uint8_t> frame(9 + header_block.size());
    header.serialize(frame.data());
    std::copy(header_block.begin(), header_block.end(), frame.begin() + 9);
    
    return frame;
}
```

---

### 6. 流量控制阶段

#### 6.1 窗口机制

HTTP/2 使用滑动窗口进行流量控制：

```cpp
void Http2Stream::apply_window_size_delta(int32_t delta) {
    if (delta >= 0) {
        // 增加窗口大小（收到 WINDOW_UPDATE）
        window_size_ += delta;
        // 防止溢出
        if (window_size_ < initial_window_size_) {
            window_size_ = UINT32_MAX;
        }
    } else {
        // 减少窗口大小（发送数据）
        int64_t new_size = static_cast<int64_t>(window_size_) + delta;
        if (new_size < 0) {
            window_size_ = 0;
        } else {
            window_size_ = static_cast<uint32_t>(new_size);
        }
    }
}
```

#### 6.2 WINDOW_UPDATE 帧

```cpp
void Http2Handler::process_window_update_frame(std::unique_ptr<Http2Frame> frame) {
    auto wu_frame = static_cast<WindowUpdateFrame*>(frame.get());
    
    if (wu_frame->header.stream_id == 0) {
        // 连接级窗口更新
        connection_window_size_ += wu_frame->window_size_increment;
    } else {
        // 流级窗口更新
        auto stream = stream_manager_->get_stream(wu_frame->header.stream_id);
        if (stream) {
            stream->update_window_size(wu_frame->window_size_increment);
        }
    }
}
```

---

### 7. 连接关闭阶段

#### 7.1 GOAWAY 帧

```cpp
void Http2Handler::send_goaway(uint32_t error_code, uint32_t last_stream_id,
                               const std::string& debug_data) {
    // 1. 构建 GOAWAY 帧
    GoAwayFrame frame;
    frame.header.type = static_cast<uint8_t>(Http2FrameType::GOAWAY);
    frame.header.stream_id = 0;  // GOAWAY 是连接级帧
    frame.last_stream_id = last_stream_id;
    frame.error_code = error_code;
    frame.debug_data = debug_data;
    
    // 2. 发送帧
    enqueue_control_frame(frame.serialize());
    
    // 3. 设置关闭标志
    is_closing_ = true;
}
```

#### 7.2 连接关闭流程

```
客户端                          服务器
  |                               |
  | -- GOAWAY (error=NO_ERROR) --> |
  |                               |
  | <-- GOAWAY (error=NO_ERROR) -- |
  |                               |
  | ====== 等待所有流完成 ======== |
  |                               |
  | -- FIN ----------------------> |
  |                               |
  | <-- FIN + ACK --------------- |
  |                               |
  | -- ACK ----------------------> |
  |                               |
  | ========== 连接关闭 ========= |
```

---

## 协议状态机

### 帧处理状态

```
                    ┌──────────────────┐
                    │   等待帧头部     │
                    └────────┬─────────┘
                             │ 读取 9 字节
                             ▼
                    ┌──────────────────┐
                    │   解析帧头部     │
                    └────────┬─────────┘
                             │
          ┌──────────────────┼──────────────────┐
          │                  │                  │
          ▼                  ▼                  ▼
    ┌──────────┐      ┌──────────┐      ┌──────────┐
    │ 控制帧    │      │ 头部帧    │      │ 数据帧    │
    │(SETTINGS, │      │(HEADERS, │      │ (DATA)   │
    │ PING, ...)│      │CONTINUATION)│   └────┬─────┘
    └────┬─────┘      └────┬─────┘            │
         │                 │                  │
         ▼                 ▼                  ▼
    ┌──────────┐      ┌──────────┐      ┌──────────┐
    │ 更新状态  │      │ HPACK    │      │ 更新流   │
    │          │      │ 解码      │      │ 数据     │
    └──────────┘      └────┬─────┘      └──────────┘
                          │
                          ▼
                    ┌──────────────────┐
                    │   路由匹配       │
                    └────────┬─────────┘
                             │
                             ▼
                    ┌──────────────────┐
                    │   执行处理器      │
                    └────────┬─────────┘
                             │
                             ▼
                    ┌──────────────────┐
                    │   生成响应帧     │
                    └────────┬─────────┘
                             │
                             ▼
                    ┌──────────────────┐
                    │   发送响应       │
                    └──────────────────┘
```

---

## 关键技术点

### 1. 多路复用

单个 TCP 连接上可以同时存在多个流：

```
连接
 ├─ 流 1: GET /api/users
 ├─ 流 2: POST /api/data
 ├─ 流 3: GET /images/logo.png
 └─ 流 4: WebSocket /ws
```

### 2. 头部压缩

HPACK 使用静态表和动态表减少头部大小：

```
静态表（固定）: {":status": "200"}, {"content-type": "..."}
动态表（运行时）: {"custom-header": "value1"}, {"x-request-id": "abc"}
```

### 3. 优先级调度

服务器根据流优先级决定响应顺序：

```cpp
// 优先级高的流优先发送
std::vector<uint32_t> ready_streams_;  // 按优先级排序
```

---

## 与 HTTP/1.x 的对比

| 特性 | HTTP/1.x | HTTP/2 |
|------|----------|--------|
| 连接复用 | 每请求一个连接（或少量连接） | 单连接多流 |
| 头部大小 | 每次传输完整头部 | HPACK 压缩 |
| 请求顺序 | 阻塞（队头阻塞） | 多路复用 |
| 服务器推送 | 不支持 | 支持 |
| 流量控制 | 不支持 | 精细控制 |

---

## 常见问题

### Q: 为什么需要 SETTINGS ACK？

**原因：** SETTINGS 帧需要确认才能生效，确保双方配置一致。

### Q: 什么是 CONTINUATION 帧？

**原因：** 当头部块太大无法在单个 HEADERS 帧中传输时，使用 CONTINUATION 帧延续。

### Q: 如何处理帧大小超过限制？

**解决方案：** 发送 `FRAME_SIZE_ERROR` 的 RST_STREAM 帧终止流。

---

## 参考文档

1. [RFC 7540 - Hypertext Transfer Protocol Version 2 (HTTP/2)](https://tools.ietf.org/html/rfc7540)
2. [RFC 7541 - HPACK: Header Compression for HTTP/2](https://tools.ietf.org/html/rfc7541)
3. [HTTP/2 规范中文版](https://http2.github.io/http2-spec/)
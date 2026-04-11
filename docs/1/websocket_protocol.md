# WebSocket 协议详细运行过程

## 概述

WebSocket 是一种在单个 TCP 连接上提供全双工通信的协议，允许服务器主动向客户端推送数据。本项目实现了完整的 WebSocket 协议支持，包括握手、帧解析、消息发送和连接管理。

---

## 协议运行流程

### 1. 握手阶段

#### 1.1 HTTP 升级请求

客户端通过 HTTP 请求发起 WebSocket 握手：

```http
GET /ws HTTP/1.1
Host: example.com
Upgrade: websocket
Connection: Upgrade
Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==
Sec-WebSocket-Version: 13
Sec-WebSocket-Protocol: chat, superchat
Sec-WebSocket-Extensions: permessage-deflate; client_max_window_bits
```

**关键头部说明：**

| 头部名称 | 说明 |
|----------|------|
| `Upgrade: websocket` | 标识升级到 WebSocket 协议 |
| `Connection: Upgrade` | 表示连接升级 |
| `Sec-WebSocket-Key` | 客户端生成的随机密钥 |
| `Sec-WebSocket-Version` | 协议版本（必须是 13） |
| `Sec-WebSocket-Protocol` | 子协议列表（可选） |
| `Sec-WebSocket-Extensions` | 扩展列表（可选） |

#### 1.2 服务器响应

服务器验证请求后返回 101 状态码：

```http
HTTP/1.1 101 Switching Protocols
Upgrade: websocket
Connection: Upgrade
Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=
Sec-WebSocket-Protocol: chat
```

**Sec-WebSocket-Accept 计算：**

```cpp
// 将客户端的 Key 与固定字符串拼接
std::string key = req.headers["Sec-WebSocket-Key"];
std::string magic = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
std::string combined = key + magic;

// SHA-1 哈希
unsigned char hash[SHA_DIGEST_LENGTH];
SHA1((const unsigned char*)combined.c_str(), combined.size(), hash);

// Base64 编码
std::string accept = base64_encode(hash, SHA_DIGEST_LENGTH);
```

#### 1.3 握手流程

```
客户端                          服务器
  |                               |
  | -- HTTP GET /ws              --> |
  | -- Upgrade: websocket        --> |
  | -- Sec-WebSocket-Key: xxx    --> |
  |                               |
  | <-- 101 Switching Protocols -- |
  | <-- Sec-WebSocket-Accept: yyy --> |
  |                               |
  | ====== WebSocket 连接建立 ====== |
```

---

### 2. 帧处理阶段

#### 2.1 帧结构

WebSocket 帧格式：

```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-------+-+-------------+-------------------------------+
|F|R|R|R| opcode|M| Payload len |    Extended payload length    |
|I|S|S|S|  (4)  |A|     (7)     |             (16/64)           |
|N|V|V|V|       |S|             |   (if payload len==126/127)   |
| |1|2|3|       |K|             |                               |
+-+-+-+-+-------+-+-------------+ - - - - - - - - - - - - - - - +
|     Extended payload length continued, if payload len == 127  |
+ - - - - - - - - - - - - - - - +-------------------------------+
|                               |Masking-key, if MASK set to 1  |
+-------------------------------+-------------------------------+
| Masking-key (continued)       |          Payload Data         |
+-------------------------------- - - - - - - - - - - - - - - - +
:                     Payload Data continued ...                :
+ - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - +
|                     Payload Data (continued)                  |
+---------------------------------------------------------------+
```

#### 2.2 帧类型（Opcode）

| Opcode | 名称 | 说明 |
|--------|------|------|
| 0x0 | 继续帧 | 延续上一个帧（分片消息） |
| 0x1 | 文本帧 | UTF-8 编码的文本消息 |
| 0x2 | 二进制帧 | 二进制数据 |
| 0x3-0x7 | 保留 | 未使用 |
| 0x8 | 关闭帧 | 关闭连接 |
| 0x9 | Ping 帧 | 心跳检测 |
| 0xA | Pong 帧 | Ping 响应 |
| 0xB-0xF | 保留 | 未使用 |

#### 2.3 帧解析流程

```cpp
void WebSocketHandler::do_read_header() {
    auto self(shared_from_this());
    
    // 读取 2 字节帧头部
    asio::async_read(socket_, asio::buffer(ws_header_, 2),
        [this, self](const asio::error_code& ec, std::size_t) {
            if (!ec) {
                // 解析头部
                bool fin = (ws_header_[0] & 0x80) != 0;
                uint8_t opcode = ws_header_[0] & 0x0F;
                bool masked = (ws_header_[1] & 0x80) != 0;
                uint64_t payload_length = ws_header_[1] & 0x7F;
                
                // 处理不同的 payload 长度
                if (payload_length == 126) {
                    // 读取 2 字节扩展长度
                    asio::async_read(socket_, asio::buffer(tmp_buffer_, 2),
                        [this, self, fin, opcode, masked](const asio::error_code& ec, std::size_t) {
                            if (!ec) {
                                uint16_t len = ntohs(*(uint16_t*)tmp_buffer_);
                                do_read_payload(len, fin, opcode, masked);
                            }
                        });
                } else if (payload_length == 127) {
                    // 读取 8 字节扩展长度
                    asio::async_read(socket_, asio::buffer(tmp_buffer_, 8),
                        [this, self, fin, opcode, masked](const asio::error_code& ec, std::size_t) {
                            if (!ec) {
                                uint64_t len = be64toh(*(uint64_t*)tmp_buffer_);
                                do_read_payload(len, fin, opcode, masked);
                            }
                        });
                } else {
                    do_read_payload(payload_length, fin, opcode, masked);
                }
            }
        });
}
```

#### 2.4 掩码处理

客户端发送的帧必须使用掩码：

```cpp
void WebSocketHandler::do_read_payload(size_t length, bool fin, uint8_t opcode, bool masked) {
    ws_payload_.resize(length);
    
    asio::async_read(socket_, asio::buffer(ws_payload_),
        [this, self, fin, opcode, masked](const asio::error_code& ec, std::size_t) {
            if (!ec) {
                // 读取掩码（如果有）
                std::array<uint8_t, 4> mask;
                if (masked) {
                    asio::read(socket_, asio::buffer(mask));
                }
                
                // 应用掩码解码
                if (masked) {
                    for (size_t i = 0; i < ws_payload_.size(); ++i) {
                        ws_payload_[i] ^= mask[i % 4];
                    }
                }
                
                // 处理帧
                handle_frame(fin, opcode, ws_payload_);
            }
        });
}
```

---

### 3. 消息处理阶段

#### 3.1 消息组装

WebSocket 支持分片消息：

```cpp
void WebSocketHandler::handle_frame(bool fin, uint8_t opcode, const std::string& payload) {
    if (opcode == 0x0) {
        // 继续帧：追加到当前消息
        current_message_ += payload;
    } else {
        // 新消息：开始新的消息
        current_message_ = payload;
        current_opcode_ = opcode;
    }
    
    if (fin) {
        // 消息完成，调用回调
        if (current_opcode_ == 0x1) {
            // 文本消息
            if (ws_rule_ && ws_rule_->on_message) {
                ws_rule_->on_message(current_message_);
            }
        } else if (current_opcode_ == 0x2) {
            // 二进制消息
            if (ws_rule_ && ws_rule_->on_binary) {
                ws_rule_->on_binary(payload);
            }
        } else if (current_opcode_ == 0x8) {
            // 关闭帧
            handle_close();
        } else if (current_opcode_ == 0x9) {
            // Ping 帧：回复 Pong
            send_pong(payload);
        }
        
        current_message_.clear();
    }
}
```

#### 3.2 路由匹配

WebSocket 路由注册和匹配：

```cpp
// 注册 WebSocket 路由
app.ws("/chat", [](websocket::Connection& conn) {
    conn.on_message([&conn](const std::string& msg) {
        // 处理消息
        conn.send_text("Received: " + msg);
    });
    
    conn.on_close([&conn]() {
        // 连接关闭处理
    });
});
```

#### 3.3 消息回调

```cpp
struct WebSocketRule {
    std::function<void(const std::string&)> on_message;  // 文本消息回调
    std::function<void(const std::vector<uint8_t>&)> on_binary;  // 二进制消息回调
    std::function<void()> on_close;  // 关闭回调
    std::function<void(const std::string&)> on_error;  // 错误回调
};
```

---

### 4. 消息发送阶段

#### 4.1 帧构建

```cpp
std::vector<uint8_t> WebSocketHandler::build_frame(uint8_t opcode, 
    const std::string& payload, bool fin) {
    
    std::vector<uint8_t> frame;
    
    // 第一个字节：FIN + RSV + Opcode
    uint8_t first_byte = (fin ? 0x80 : 0x00) | opcode;
    frame.push_back(first_byte);
    
    // 第二个字节：MASK + Payload Length
    if (payload.size() < 126) {
        frame.push_back(static_cast<uint8_t>(payload.size()));
    } else if (payload.size() < 65536) {
        frame.push_back(126);
        uint16_t len = htons(static_cast<uint16_t>(payload.size()));
        frame.insert(frame.end(), reinterpret_cast<uint8_t*>(&len), 
                    reinterpret_cast<uint8_t*>(&len) + 2);
    } else {
        frame.push_back(127);
        uint64_t len = htobe64(payload.size());
        frame.insert(frame.end(), reinterpret_cast<uint8_t*>(&len), 
                    reinterpret_cast<uint8_t*>(&len) + 8);
    }
    
    // 添加 payload
    frame.insert(frame.end(), payload.begin(), payload.end());
    
    return frame;
}
```

#### 4.2 异步发送

```cpp
void WebSocketHandler::send_ws_message(const std::string& message) {
    {
        std::lock_guard<std::mutex> lock(ws_write_mutex_);
        ws_write_queue_.push_back(message);
    }
    
    // 如果没有正在写入，开始发送
    if (!write_in_progress_) {
        do_write_next();
    }
}

void WebSocketHandler::do_write_next() {
    std::string message;
    
    {
        std::lock_guard<std::mutex> lock(ws_write_mutex_);
        if (ws_write_queue_.empty()) {
            write_in_progress_ = false;
            return;
        }
        message = ws_write_queue_.front();
        ws_write_queue_.erase(ws_write_queue_.begin());
    }
    
    write_in_progress_ = true;
    
    // 构建帧
    auto frame = build_frame(0x1, message, true);
    
    // 异步发送
    auto self(shared_from_this());
    asio::async_write(socket_, asio::buffer(frame),
        [this, self](const asio::error_code& ec, std::size_t) {
            if (!ec) {
                do_write_next();  // 继续发送队列中的消息
            } else {
                handle_close();
            }
        });
}
```

---

### 5. 连接管理阶段

#### 5.1 Ping/Pong 心跳

```cpp
void WebSocketHandler::send_ping() {
    // 构建 Ping 帧
    auto frame = build_frame(0x9, "ping", true);
    
    asio::async_write(socket_, asio::buffer(frame),
        [this, self](const asio::error_code& ec, std::size_t) {
            if (!ec) {
                // 设置超时定时器
                ping_timer_.expires_after(std::chrono::seconds(30));
                ping_timer_.async_wait([this, self](const asio::error_code& ec) {
                    if (!ec && !ws_is_closed_) {
                        // 超时未收到 Pong，关闭连接
                        handle_close();
                    }
                });
            }
        });
}

void WebSocketHandler::send_pong(const std::string& payload) {
    // 构建 Pong 帧（payload 与 Ping 相同）
    auto frame = build_frame(0xA, payload, true);
    asio::async_write(socket_, asio::buffer(frame), nullptr);
}
```

#### 5.2 关闭流程

```cpp
void WebSocketHandler::handle_close() {
    if (ws_is_closed_) return;
    
    ws_is_closed_ = true;
    
    // 发送关闭帧
    std::vector<uint8_t> close_frame;
    close_frame.push_back(0x88);  // FIN + CLOSE
    close_frame.push_back(0x00);  // 无 payload
    
    asio::async_write(socket_, asio::buffer(close_frame),
        [this, self](const asio::error_code& ec, std::size_t) {
            // 调用关闭回调
            if (ws_rule_ && ws_rule_->on_close) {
                ws_rule_->on_close();
            }
            
            // 关闭 socket
            socket_.close();
        });
}
```

---

## 协议状态机

### WebSocket 连接状态

```
                       ┌──────────────────┐
                       │   等待握手       │
                       └────────┬─────────┘
                                │ 收到 HTTP 升级请求
                                ▼
                       ┌──────────────────┐
                       │   握手完成       │
                       │  (OPEN)          │
                       └────────┬─────────┘
                                │
           ┌────────────────────┼────────────────────┐
           │                    │                    │
           ▼                    ▼                    ▼
    ┌──────────────┐    ┌──────────────┐    ┌──────────────┐
    │ 发送消息      │    │ 接收消息      │    │ Ping/Pong    │
    │ (SEND)       │    │ (RECEIVE)    │    │ (HEARTBEAT)  │
    └──────────────┘    └──────────────┘    └──────────────┘
           │                    │                    │
           └────────────────────┼────────────────────┘
                                │
                                ▼
                       ┌──────────────────┐
                       │   关闭连接       │
                       │  (CLOSING)       │
                       └────────┬─────────┘
                                │ 发送/收到关闭帧
                                ▼
                       ┌──────────────────┐
                       │   连接关闭       │
                       │  (CLOSED)        │
                       └──────────────────┘
```

---

## 关键技术点

### 1. 全双工通信

WebSocket 允许同时双向传输数据：

```
客户端                    服务器
  |                         |
  | ---- 消息1 ------------> |
  | <--- 消息2 ------------- |
  | ---- 消息3 ------------> |
  | <--- 消息4 ------------- |
```

### 2. 帧分片

大消息可以分成多个帧发送：

```
Frame 1: FIN=0, OPCODE=0x1, Payload="Hello"
Frame 2: FIN=1, OPCODE=0x0, Payload=" World!"

完整消息: "Hello World!"
```

### 3. 线程安全

使用互斥锁保护共享资源：

```cpp
std::mutex ws_write_mutex_;        // 写队列锁
std::vector<std::string> ws_write_queue_;  // 消息队列
```

---

## 与 HTTP 轮询的对比

| 特性 | HTTP 轮询 | WebSocket |
|------|-----------|-----------|
| 连接类型 | 短连接 | 长连接 |
| 数据流向 | 客户端主动请求 | 双向推送 |
| 延迟 | 高（每次请求有延迟） | 低（实时推送） |
| 开销 | 高（每次请求完整 HTTP 头部） | 低（仅帧开销） |
| 服务器负载 | 高（频繁建立连接） | 低（持久连接） |

---

## 常见问题

### Q: 为什么需要掩码？

**原因：** 防止缓存污染攻击，确保客户端发送的数据不会被中间代理缓存。

### Q: 如何处理大消息？

**解决方案：** 使用帧分片（FIN=0）分多次发送。

### Q: 心跳的作用是什么？

**原因：** 检测连接是否存活，防止空闲连接被中间设备断开。

---

## 参考文档

1. [RFC 6455 - The WebSocket Protocol](https://tools.ietf.org/html/rfc6455)
2. [WebSocket 规范中文版](https://github.com/huyinghuan/WebSocket-Specification-Chinese-Version)
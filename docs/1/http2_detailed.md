# HTTP/2 详细说明文档：从服务开启到连接终止

## 概述

本文档详细描述 HTTP/2 协议在本项目中的完整实现流程，从服务启动、连接建立、请求处理到连接终止的全过程。

---

## 一、服务启动阶段

### 1.1 初始化流程

```cpp
int main() {
    // 1. 创建应用实例
    crow::SimpleApp app;
    
    // 2. 配置 SSL（可选，但推荐）
    app.ssl_init("cert.pem", "key.pem");
    
    // 3. 注册路由
    CROW_ROUTE(app, "/")([](const crow::request& req) {
        return "Hello, HTTP/2!";
    });
    
    // 4. 启动服务
    app.port(8443).run();
}
```

### 1.2 核心组件初始化

```
App 启动
  │
  ├─→ Logger::init()           // 初始化日志系统
  │     └─→ spdlog::drop_all()
  │     └─→ spdlog::init_thread_pool()
  │
  ├─→ WorkPool::init(n_threads) // 初始化线程池
  │     └─→ 创建 n 个 worker threads
  │     └─→ 每个线程运行 io_context.run()
  │
  ├─→ SSL 上下文配置
  │     └─→ 加载证书和私钥
  │     └─→ 设置协议版本（TLS 1.2+）
  │     └─→ 配置 ALPN（h2, http/1.1）
  │
  └─→ Acceptor 启动监听
        └─→ asio::ip::tcp::acceptor::listen()
        └─→ async_accept() 等待连接
```

### 1.3 线程池架构

```
┌─────────────────────────────────────────────────────────────────────┐
│                        Main Thread                                 │
│  ┌─────────────────────────────────────────────────────────────┐   │
│  │              Acceptor (监听端口 8443)                       │   │
│  │  async_accept() → 创建 Session → 分发到 Worker Thread       │   │
│  └─────────────────────────────────────────────────────────────┘   │
└────────────────────────────┬──────────────────────────────────────┘
                             │
          ┌──────────────────┼──────────────────┐
          │                  │                  │
          ▼                  ▼                  ▼
┌──────────────────┐ ┌──────────────────┐ ┌──────────────────┐
│   Worker Thread 1│ │   Worker Thread 2│ │   Worker Thread N│
│  ┌─────────────┐ │ │  ┌─────────────┐ │ │  ┌─────────────┐ │
│  │ io_context  │ │ │  │ io_context  │ │ │  │ io_context  │ │
│  │             │ │ │  │             │ │ │  │             │ │
│  │ Session A   │ │ │  │ Session C   │ │ │  │ Session E   │ │
│  │ Session B   │ │ │  │ Session D   │ │ │  │ ...         │ │
│  └─────────────┘ │ │  └─────────────┘ │ │  └─────────────┘ │
└──────────────────┘ └──────────────────┘ └──────────────────┘
```

---

## 二、连接建立阶段

### 2.1 TCP 连接接收

```cpp
void App::accept() {
    acceptor_.async_accept(
        [this](const asio::error_code& ec, asio::ip::tcp::socket socket) {
            if (!ec) {
                // 创建会话并分配到工作线程
                auto session = std::make_shared<Session>(
                    work_pool_->get_io_context(),
                    ssl_ctx_,
                    router_,
                    middlewares_
                );
                
                session->start();
            }
            
            // 继续监听下一个连接
            accept();
        });
}
```

### 2.2 SSL 握手与协议协商

```cpp
void Session::start() {
    // SSL 握手
    ssl_socket_.async_handshake(asio::ssl::stream_base::server,
        [this, self(shared_from_this())](const asio::error_code& ec) {
            if (!ec) {
                // 获取 ALPN 协商结果
                unsigned char alpn[256];
                unsigned int alpn_len = 256;
                SSL_get0_alpn_selected(ssl_socket_.native_handle(), &alpn, &alpn_len);
                
                std::string protocol(reinterpret_cast<char*>(alpn), alpn_len);
                
                if (protocol == "h2") {
                    protocol_handler_ = std::make_unique<Http2Handler>(...);
                } else {
                    protocol_handler_ = std::make_unique<Http1Handler>(...);
                }
                
                protocol_handler_->start();
            }
        });
}
```

### 2.3 HTTP/2 连接前置（Connection Preface）

```cpp
void Http2Handler::start() {
    // 发送服务器端 SETTINGS 帧
    send_settings();
    
    // 开始读取客户端数据
    // 首先验证客户端发送的 Connection Preface
    do_read_frame();
}

// 客户端必须发送的连接前置字符串
const std::string CLIENT_PREFACE = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
```

---

## 三、SETTINGS 交换阶段

### 3.1 SETTINGS 帧结构

```cpp
struct SettingsFrame : public Http2Frame {
    struct Setting {
        uint16_t identifier;  // 设置项标识
        uint32_t value;       // 设置值
    };
    
    std::vector<Setting> settings;
    
    std::vector<uint8_t> serialize() const override {
        // 帧格式：
        // +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
        // | Identifier(2) | Value(4)                        |
        // +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
        // ... (重复)
    }
};
```

### 3.2 常见 SETTINGS 参数

| Identifier | 名称 | 默认值 | 说明 |
|------------|------|--------|------|
| 0x1 | HEADER_TABLE_SIZE | 4096 | HPACK 动态表大小 |
| 0x2 | ENABLE_PUSH | 1 | 是否启用服务器推送 |
| 0x3 | MAX_CONCURRENT_STREAMS | 100 | 最大并发流数 |
| 0x4 | INITIAL_WINDOW_SIZE | 65535 | 初始流窗口大小 |
| 0x5 | MAX_FRAME_SIZE | 16384 | 最大帧大小 |
| 0x6 | MAX_HEADER_LIST_SIZE | 无限 | 最大头部列表大小 |

### 3.3 SETTINGS 处理流程

```cpp
void Http2Handler::process_settings_frame(std::unique_ptr<Http2Frame> frame) {
    auto settings_frame = static_cast<SettingsFrame*>(frame.get());
    
    // 更新本地设置
    for (const auto& setting : settings_frame->settings) {
        switch (setting.identifier) {
            case 0x1:  // HEADER_TABLE_SIZE
                hpack_decoder_.set_dynamic_table_size(setting.value);
                break;
            case 0x3:  // MAX_CONCURRENT_STREAMS
                stream_manager_->set_max_concurrent_streams(setting.value);
                break;
            case 0x4:  // INITIAL_WINDOW_SIZE
                initial_window_size_ = setting.value;
                // 需要向所有流发送 WINDOW_UPDATE
                break;
        }
    }
    
    // 发送 SETTINGS ACK
    send_settings_ack();
}
```

---

## 四、流创建与请求处理

### 4.1 流创建流程

```cpp
std::shared_ptr<Http2Stream> Http2StreamManager::create_stream(uint32_t stream_id) {
    // 验证流 ID（客户端流必须是奇数）
    if (stream_id % 2 == 0) {
        send_rst_stream(stream_id, PROTOCOL_ERROR);
        return nullptr;
    }
    
    // 检查最大并发流数限制
    if (active_streams() >= max_concurrent_streams_) {
        send_rst_stream(stream_id, REFUSED_STREAM);
        return nullptr;
    }
    
    // 创建新流
    auto stream = std::make_shared<Http2Stream>(stream_id, initial_window_size_);
    streams_[stream_id] = stream;
    
    return stream;
}
```

### 4.2 HEADERS 帧处理

```cpp
void Http2Handler::process_headers_frame(std::unique_ptr<Http2Frame> frame) {
    auto stream = stream_manager_->get_or_create_stream(frame->header.stream_id);
    
    // 累积头部块（处理分片头部）
    if (!pending_headers_block_.empty()) {
        pending_headers_block_.insert(pending_headers_block_.end(),
            frame->payload.begin(), frame->payload.end());
    } else {
        pending_headers_block_ = frame->payload;
    }
    
    // 如果是最后一块头部
    if (frame->header.flags & END_HEADERS) {
        // HPACK 解码
        std::unordered_map<std::string, std::string> headers;
        hpack_decoder_.decode(pending_headers_block_.data(),
                            pending_headers_block_.size(),
                            headers);
        
        // 更新流状态
        stream->process_headers(headers, 
                               frame->header.flags & END_STREAM,
                               hpack_decoder_);
        
        pending_headers_block_.clear();
        
        // 如果请求完整，开始处理
        if (stream->is_request_complete()) {
            handle_http2_request(stream);
        }
    }
}
```

### 4.3 请求处理管道

```cpp
void Http2Handler::handle_http2_request(std::shared_ptr<Http2Stream> stream) {
    auto self(shared_from_this());
    
    // 创建请求和响应对象
    auto req = stream->get_request();
    auto res = std::make_shared<Response>();
    
    // 执行中间件链
    execute_middlewares(req, res, 0, [this, self, stream, req, res]() {
        // 路由匹配
        auto handler = router_.match(*req);
        
        if (handler) {
            // 执行用户处理器
            (*handler)(*req, *res);
        } else {
            // 404 Not Found
            res->status = HttpStatus::NOT_FOUND;
            res->body = "Not Found";
        }
        
        // 设置响应到流
        stream->set_response(res);
        
        // 触发响应发送
        do_http2_write_next();
    });
}
```

---

## 五、响应生成与发送

### 5.1 响应帧生成

```cpp
std::vector<std::vector<uint8_t>> Http2Stream::get_response_frames(
    HpackEncoder& encoder,
    uint32_t connection_window_size,
    std::shared_ptr<Session> session,
    size_t max_frames) {
    
    std::vector<std::vector<uint8_t>> frames;
    
    // 1. 生成 HEADERS 帧
    if (!headers_sent_) {
        std::unordered_map<std::string, std::string> headers;
        headers[":status"] = std::to_string((int)response_->status);
        
        // 添加自定义头部
        for (const auto& [name, value] : response_->headers) {
            headers[name] = value;
        }
        
        auto frame = build_headers_frame(encoder, headers, response_->skip_body);
        frames.push_back(frame);
        headers_sent_ = true;
    }
    
    // 2. 生成 DATA 帧
    if (!response_->skip_body && !response_complete_) {
        uint32_t window = std::min(window_size_, connection_window_size);
        size_t send_size = std::min((size_t)window, 
                                   response_->body.size() - response_sent_);
        
        if (send_size > 0) {
            std::vector<uint8_t> data(response_->body.begin() + response_sent_,
                                     response_->body.begin() + response_sent_ + send_size);
            auto frame = build_data_frame(data, 
                                        response_sent_ + send_size == response_->body.size());
            frames.push_back(frame);
            
            response_sent_ += send_size;
            apply_window_size_delta(-(int32_t)send_size);
            
            if (response_sent_ == response_->body.size()) {
                response_complete_ = true;
            }
        }
    }
    
    return frames;
}
```

### 5.2 帧发送机制

```cpp
void Http2Handler::do_http2_write_next() {
    if (write_in_progress_) return;
    
    std::vector<std::vector<uint8_t>> frames_to_send;
    
    // 1. 发送控制帧队列
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        while (!control_queue_.empty()) {
            frames_to_send.push_back(control_queue_.front());
            control_queue_.pop_front();
        }
    }
    
    // 2. 发送数据帧（按优先级）
    for (auto stream_id : get_priority_ordered_streams()) {
        auto stream = stream_manager_->get_stream(stream_id);
        if (stream && stream->is_writable()) {
            auto frames = stream->get_response_frames(
                hpack_encoder_,
                connection_window_size_
            );
            frames_to_send.insert(frames_to_send.end(), frames.begin(), frames.end());
        }
    }
    
    // 3. 合并并发送
    if (!frames_to_send.empty()) {
        write_in_progress_ = true;
        
        // 合并帧
        std::vector<uint8_t> combined;
        for (const auto& frame : frames_to_send) {
            combined.insert(combined.end(), frame.begin(), frame.end());
        }
        
        // 异步发送
        asio::async_write(session_->get_socket(), asio::buffer(combined),
            [this, self(shared_from_this())](const asio::error_code& ec, std::size_t) {
                write_in_progress_ = false;
                
                if (!ec) {
                    do_http2_write_next();  // 继续发送
                } else {
                    handle_error();
                }
            });
    }
}
```

---

## 六、流量控制

### 6.1 窗口管理

```cpp
void Http2Stream::apply_window_size_delta(int32_t delta) {
    if (delta >= 0) {
        // 增加窗口（收到 WINDOW_UPDATE）
        window_size_ += delta;
        
        // 防止溢出
        if (window_size_ < initial_window_size_) {
            window_size_ = UINT32_MAX;
        }
        
        // 如果窗口打开，触发发送
        if (window_size_ > 0 && has_pending_data()) {
            notify_write_ready();
        }
    } else {
        // 减少窗口（发送数据）
        int64_t new_size = static_cast<int64_t>(window_size_) + delta;
        window_size_ = new_size < 0 ? 0 : static_cast<uint32_t>(new_size);
    }
}
```

### 6.2 WINDOW_UPDATE 处理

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
    
    // 触发发送
    do_http2_write_next();
}
```

---

## 七、连接终止阶段

### 7.1 GOAWAY 帧

```cpp
void Http2Handler::send_goaway(uint32_t error_code, uint32_t last_stream_id,
                               const std::string& debug_data) {
    // 构建 GOAWAY 帧
    GoAwayFrame frame;
    frame.header.type = GOAWAY;
    frame.header.stream_id = 0;  // 连接级帧
    frame.last_stream_id = last_stream_id;
    frame.error_code = error_code;
    frame.debug_data = debug_data;
    
    // 发送
    enqueue_control_frame(frame.serialize());
    
    // 设置关闭标志
    is_closing_ = true;
    
    // 等待所有流完成后关闭
    schedule_close();
}
```

### 7.2 关闭流程

```cpp
void Http2Handler::handle_close() {
    // 1. 如果还未发送 GOAWAY，发送一个
    if (!goaway_sent_) {
        send_goaway(NO_ERROR, last_processed_stream_id_);
        goaway_sent_ = true;
    }
    
    // 2. 检查是否还有活跃流
    if (stream_manager_->active_streams() == 0) {
        // 所有流已完成，关闭连接
        session_->close();
    } else {
        // 延迟检查
        std::thread([this]() {
            std::this_thread::sleep_for(std::chrono::seconds(10));
            // 强制关闭
            session_->close();
        }).detach();
    }
}
```

---

## 八、完整流程时序图

```
时间轴 ──────────────────────────────────────────────────────────────────────────────►

客户端                    服务器                      内部组件
  │                         │                           │
  │── SYN ─────────────────►│                           │
  │◄─ SYN+ACK ─────────────│                           │
  │── ACK ─────────────────►│                           │
  │                         │                           │
  │── Client Hello ────────►│                           │
  │                         │── SSL 握手               │
  │◄─ Server Hello ────────│                           │
  │◄─ Certificate ─────────│                           │
  │── Client Key Exchange ►│                           │
  │── Change Cipher Spec ►│                           │
  │── Finished ───────────►│                           │
  │                         │                           │
  │◄─ Change Cipher Spec ──│                           │
  │◄─ Finished ───────────│                           │
  │                         │                           │
  │── Connection Preface ►│                           │
  │── SETTINGS ───────────►│                           │
  │                         │── process_settings_frame │
  │◄─ SETTINGS ───────────│                           │
  │◄─ SETTINGS ACK ───────│                           │
  │── SETTINGS ACK ───────►│                           │
  │                         │                           │
  │── HEADERS (Stream 1) ►│                           │
  │                         │── process_headers_frame │
  │                         │── HPACK 解码             │
  │                         │── 路由匹配               │
  │                         │── 执行处理器             │
  │                         │                           │
  │◄─ HEADERS (Stream 1) ──│                           │
  │◄─ DATA (Stream 1) ─────│                           │
  │                         │                           │
  │── GOAWAY ──────────────►│                           │
  │◄─ GOAWAY ──────────────│                           │
  │                         │                           │
  │── FIN ─────────────────►│                           │
  │◄─ FIN+ACK ─────────────│                           │
  │── ACK ─────────────────►│                           │
  │                         │                           │
```

---

## 九、关键设计模式

### 1. 协议处理器模式

```cpp
// 抽象接口
class ProtocolHandler {
public:
    virtual void start() = 0;
    virtual void handle_request(Request&, Response&) = 0;
    virtual void send_response(Response&) = 0;
    virtual void close() = 0;
};

// 具体实现
class Http1Handler : public ProtocolHandler { ... };
class Http2Handler : public ProtocolHandler { ... };
class WebSocketHandler : public ProtocolHandler { ... };
```

### 2. 状态模式（流状态机）

```cpp
enum class Http2StreamState {
    IDLE, OPEN, HALF_CLOSED_LOCAL, HALF_CLOSED_REMOTE, CLOSED
};

void Http2Stream::transition(Http2StreamState new_state) {
    // 根据当前状态验证转换合法性
    switch (state_) {
        case IDLE:
            if (new_state == OPEN) { /* 允许 */ }
            break;
        case OPEN:
            if (new_state == HALF_CLOSED_LOCAL || 
                new_state == HALF_CLOSED_REMOTE) { /* 允许 */ }
            break;
        // ...
    }
    
    state_ = new_state;
}
```

### 3. 观察者模式（事件回调）

```cpp
class WebSocketRule {
public:
    std::function<void(const std::string&)> on_message;
    std::function<void()> on_close;
};

// 注册回调
app.ws("/chat", [](websocket::Connection& conn) {
    conn.on_message([](const std::string& msg) {
        // 处理消息
    });
});
```

---

## 十、性能优化策略

### 1. 零拷贝发送

```cpp
// 使用 asio::const_buffer 避免数据拷贝
std::vector<asio::const_buffer> buffers;
for (const auto& frame : frames) {
    buffers.push_back(asio::buffer(frame));
}

asio::async_write(socket_, buffers, handler);
```

### 2. 批量帧发送

```cpp
// 合并多个帧一起发送，减少系统调用
std::vector<uint8_t> combined;
for (const auto& frame : frames_to_send) {
    combined.insert(combined.end(), frame.begin(), frame.end());
}

asio::async_write(socket_, asio::buffer(combined), handler);
```

### 3. 连接池复用

```cpp
// 保持空闲连接，避免频繁创建/销毁
std::list<std::shared_ptr<Session>> idle_sessions;

void recycle_session(std::shared_ptr<Session> session) {
    if (idle_sessions.size() < MAX_IDLE) {
        idle_sessions.push_back(session);
    }
}
```

---

## 十一、常见问题与解决方案

### Q1: 为什么 HTTP/2 连接建立失败？

**可能原因：**
1. SSL/TLS 握手失败（证书问题）
2. ALPN 协商失败（客户端不支持 h2）
3. Connection Preface 验证失败

**解决方案：**
- 确保证书有效且配置正确
- 确保客户端支持 TLS 1.2+
- 检查日志中的错误信息

### Q2: 流为什么被拒绝？

**可能原因：**
1. 超过最大并发流数限制
2. 流 ID 无效（偶数）
3. 流状态错误

**解决方案：**
- 调整 `MAX_CONCURRENT_STREAMS` 设置
- 检查客户端实现是否正确
- 检查流状态机实现

### Q3: 为什么响应发送缓慢？

**可能原因：**
1. 流量控制窗口耗尽
2. 发送队列阻塞
3. 磁盘 I/O 瓶颈

**解决方案：**
- 优化窗口大小设置
- 实现高效的帧调度
- 使用异步文件 I/O

---

## 参考文档

1. [RFC 7540 - HTTP/2](https://tools.ietf.org/html/rfc7540)
2. [RFC 7541 - HPACK](https://tools.ietf.org/html/rfc7541)
3. [Boost.Asio Documentation](https://www.boost.org/doc/libs/1_78_0/doc/html/boost_asio.html)
4. [HTTP/2 Explained](https://http2-explained.haxx.se/)
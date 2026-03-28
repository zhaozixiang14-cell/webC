# WebSocket 聊天室完整工作流程

本文档详细描述了基于 ASIO 框架的 WebSocket 聊天室的完整工作流程，涵盖服务器启动、客户端连接、协议升级、消息广播和连接关闭等所有阶段。

## 📋 整体架构组件

| 组件 | 职责 | 关键文件 |
|------|------|----------|
| **App** | 服务器主类，管理监听、SSL、路由注册 | [App.h](include/App.h) |
| **Route** | 路由匹配，维护 `ws_routes_` 映射表 | [Route.h](include/Route.h) |
| **Session** | 每个 TCP 连接一个实例，管理 HTTP/WebSocket 协议转换 | [Session.h](include/Session.h) |
| **workPool** | 线程池，每个工作线程有自己的 `io_context` | WorkPool 相关文件 |
| **全局 `all_users`** | `std::unordered_set<ConnectionPtr>` 存储所有在线连接 | [test6.cpp:7](test/test6.cpp#L7) |

## 🔄 完整工作流程

### 阶段一：服务器启动 (`app.run()`)

1. **创建监听**：绑定 `0.0.0.0:8443`，启动 `acceptor_`。
2. **初始化线程池**：创建指定数量的工作线程，每个线程运行独立的 `io_context` 事件循环。
3. **注册 WebSocket 路由**：`app.ws_route("/chat")` 在 `Route::ws_routes_` 中添加 `WebSocketRule`。
4. **开始接受连接**：调用 `do_accept()` 进入异步等待状态。

**关键代码**：[App.h:144-175](include/App.h#L144-L175)

### 阶段二：客户端连接建立

5. **TCP 连接**：客户端连接 `wss://服务器IP:8443/chat`。
6. **SSL 握手**：`async_accept` 接受连接，创建 `ssl_socket` 并完成 TLS 握手。
7. **分配工作线程**：
   - 从线程池中选择一个工作线程的 `io_context`。
   - 创建 `Session` 对象，传入 `ssl_socket`、`router_` 和 `middlewares_`。
   - 通过 `asio::post` 将 `session->start()` 投递到该工作线程的事件循环。

**关键代码**：[App.h:190-221](include/App.h#L190-L221)

### 阶段三：HTTP → WebSocket 升级

8. **读取 HTTP 请求**：`Session::do_read()` 读取客户端发送的 HTTP 请求。
9. **检测 Upgrade 头部**：发现 `Upgrade: websocket` 和 `Sec-WebSocket-Key` 头部。
10. **路由匹配**：调用 `router_.match_ws("/chat")` 返回对应的 `WebSocketRule`。
11. **发送 101 响应**：
    - 计算 `Sec-WebSocket-Accept`。
    - 发送 HTTP/1.1 101 Switching Protocols 响应。
12. **切换协议模式**：
    - 保存 `ws_rule_` 指针到 Session。
    - 清空 `read_buffer_`。
    - **触发 `on_open` 回调**：将当前 `ConnectionPtr` 插入 `all_users` 集合。
    - 开始 WebSocket 帧读取循环 `do_ws_read_header()`。

**关键代码**：
- HTTP 升级检测：[Session.h:173-203](include/Session.h#L173-L203)
- WebSocket 握手响应：[Session.h:176-200](include/Session.h#L176-L200)

### 阶段四：消息收发与广播

13. **客户端发消息**：
    - `do_ws_read_header()` 读取 2 字节帧头。
    - `do_ws_read_payload()` 读取掩码和 payload，异或解码得到原始消息。
    - **触发 `on_message` 回调**：遍历 `all_users` 集合，对每个连接调用 `send_ws_string()`。

14. **服务器广播消息**：
    - `send_ws_string()` 内部通过 `asio::post` 将消息投递到对应 Session 的执行器。
    - 消息追加到 `ws_write_queue_`。
    - 如果当前队列为空（无正在发送的消息），启动 `do_ws_write_next()` 发送循环。

15. **WebSocket 帧发送**：
    - `do_ws_write_next()` 从队列取出第一条消息，构造 WebSocket 帧（0x81 文本帧）。
    - `async_write` 异步发送。
    - 发送完成回调中移除队首，继续发送下一条，直到队列为空。

**关键代码**：
- 消息广播回调：[test6.cpp:27-33](test/test6.cpp#L27-L33)
- 消息发送队列：[Session.h:43-54](include/Session.h#L43-L54)
- WebSocket 帧发送：[Session.h:420-442](include/Session.h#L420-L442)

### 阶段五：连接关闭

16. **客户端主动关闭**：
    - 收到 opcode=0x8 的关闭帧 → `socket_.lowest_layer().close()`。
    - **触发 `on_close` 回调**：从 `all_users` 中移除该连接。

17. **服务器主动关闭/错误处理**：
    - 任何异步操作出错 → 调用 `handle_ws_close()`。
    - 设置 `ws_is_closed_ = true` 防止重复触发。
    - 同样触发 `on_close` 回调并移除连接。

18. **Session 清理**：
    - `Session` 析构函数调用 `clean` 回调，通知工作线程任务减一。
    - `shared_ptr` 引用计数归零，对象销毁。

**关键代码**：
- WebSocket 关闭处理：[Session.h:357-361](include/Session.h#L357-L361)
- 统一关闭函数：[Session.h:543-552](include/Session.h#L543-L552)
- Session 清理回调：[App.h:204-207](include/App.h#L204-L207)

## 🧵 并发与线程安全

| 场景 | 线程安全机制 | 关键代码 |
|------|-------------|----------|
| **多客户端同时连接** | 每个连接分配不同工作线程，Session 操作在各自线程中执行 | [App.h:192-212](include/App.h#L192-L212) |
| **全局 `all_users` 操作** | `std::mutex` 保护，所有回调中加 `std::lock_guard` | [test6.cpp:7-8](test/test6.cpp#L7-L8) |
| **同一 Session 并发发送** | `asio::post` 序列化到该 Session 的执行器 | [Session.h:46](include/Session.h#L46) |
| **不同 Session 同时发送** | 真正并行，每个 Session 有自己的 socket 和队列 | [Session.h:93](include/Session.h#L93) |

## 📊 数据流向图

```
客户端A → TCP连接 → SessionA → ws_write_queue_ → async_write → 网络
    ↓ (发消息)                                  ↑ (广播)
客户端B ← TCP连接 ← SessionB ← ws_write_queue_ ← async_write ← 网络
    ↓ (收消息)                                  ↑ (广播)
客户端C ← TCP连接 ← SessionC ← ws_write_queue_ ← async_write ← 网络
```

## 🎯 关键代码位置汇总

| 功能 | 主要函数/变量 | 文件位置 |
|------|--------------|----------|
| 服务器启动与监听 | `App::run()` | [App.h:144-175](include/App.h#L144-L175) |
| 接受新连接 | `App::do_accept()` | [App.h:190-221](include/App.h#L190-L221) |
| HTTP 请求读取 | `Session::do_read()` | [Session.h:100-240](include/Session.h#L100-L240) |
| WebSocket 升级检测 | HTTP 头部解析部分 | [Session.h:173-203](include/Session.h#L173-L203) |
| WebSocket 路由匹配 | `Route::match_ws()` | [Route.h:119-123](include/Route.h#L119-L123) |
| 用户连接回调 | `on_open` 回调 | [test6.cpp:17-26](test/test6.cpp#L17-L26) |
| 消息广播回调 | `on_message` 回调 | [test6.cpp:27-33](test/test6.cpp#L27-L33) |
| 用户断开回调 | `on_close` 回调 | [test6.cpp:35-39](test/test6.cpp#L35-L39) |
| 消息发送接口 | `Session::send_ws_string()` | [Session.h:43-54](include/Session.h#L43-L54) |
| WebSocket 帧发送 | `Session::do_ws_write_next()` | [Session.h:420-442](include/Session.h#L420-L442) |
| WebSocket 帧读取 | `Session::do_ws_read_header()` | [Session.h:302-375](include/Session.h#L302-L375) |
| 连接关闭处理 | `Session::handle_ws_close()` | [Session.h:543-552](include/Session.h#L543-L552) |

## 📝 总结

本聊天室实现基于 ASIO 框架，采用多线程工作池模型，具有以下特点：

1. **每个连接独立**：每个 TCP 连接创建一个 `Session` 实例，管理完整的 HTTP/WebSocket 生命周期。
2. **线程安全设计**：通过 `asio::post` 序列化同一 Session 的操作，不同 Session 可真正并行。
3. **消息队列机制**：每个 Session 维护 `ws_write_queue_` 确保消息顺序发送，避免 socket 并发写入冲突。
4. **全局连接管理**：通过 `all_users` 集合和互斥锁实现安全的连接状态管理。
5. **协议完整支持**：从 HTTP 升级到 WebSocket，完整遵循 RFC 6455 协议标准。

该架构支持高并发聊天场景，同时保证了消息的顺序性和连接的可靠性。
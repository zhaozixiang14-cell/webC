# ASIO 高性能 C++ Web 框架

这是一个基于 `asio` 异步 I/O 库实现的轻量级、高性能 C++ Web 框架。项目支持 HTTP/1.1、WebSocket 协议，并且正在积极实现 HTTP/2.0 支持，具备多线程处理、动态路由、中间件、SSL/TLS 加密等核心 Web 框架功能。

## 项目核心大纲

### 1. 核心架构 (Core Architecture)
- **`App` ([include/App.h](include/App.h))**:
    - 框架的总入口。
    - 负责端口监听、事件循环启动。
    - 管理路由注册、中间件注册。
    - 配置 SSL/TLS 上下文及 ALPN（应用层协议协商）。
- **`Session` ([include/Session.h](include/Session.h))**:
    - 核心会话层，代表一个 TCP 连接。
    - 自动识别并分发协议：HTTP/1.1、WebSocket 或 HTTP/2.0。
    - 处理 SSL 握手及 ALPN 协商结果。
- **`WorkPool` ([include/WorkPool.h](include/WorkPool.h))**:
    - 多线程工作池。
    - 采用每个线程一个 `io_context` 的设计，减少竞争。
    - 根据负载自动调度连接到最闲的工作线程。

### 2. 路由与请求处理 (Routing & Request Handling)
- **`Route` ([include/Route.h](include/Route.h))**:
    - 基于 **Trie (字典树)** 实现的高效路由引擎。
    - 支持静态路径与动态路径参数（如 `/user/<int:id>`）。
    - 支持贪婪匹配（如 `/static/<path:filepath>`）。
- **`Blueprint` ([include/Blueprint.h](include/Blueprint.h))**:
    - 蓝图功能，支持路由分组和前缀管理，方便模块化开发。
- **`Parse` ([include/Parse.h](include/Parse.h))**:
    - 高性能 HTTP 请求解析器，支持请求行、头部及 Body 解析。
    - 包含对 `multipart/form-data` 的解析，支持文件上传。

### 3. 协议支持 (Protocols)
- **HTTP/1.1**:
    - 支持 Keep-Alive 长连接。
    - 异步大文件传输优化。
- **WebSocket**:
    - 完整的握手协议实现。
    - 帧解析（Opcode、Mask 解码）。
    - 多线程安全的消息发送队列。
- **HTTP/2.0**:
    - **帧模型 ([include/Http2Frame.h](include/Http2Frame.h))**: 实现了 HEADERS, DATA, SETTINGS, WINDOW_UPDATE, PING, GOAWAY, RST_STREAM, CONTINUATION 等核心帧。
    - **多路复用 ([include/Session.h](include/Session.h))**: 核心调度系统，实现了帧级交织发送（Frame Interleaving）与 Round-Robin 流调度，彻底解决队头阻塞。
    - **流量控制 (Flow Control)**: 完整支持流级（Stream-level）与连接级（Connection-level）窗口管理，基于 `WINDOW_UPDATE` 帧动态调整发送速率。
    - **头部压缩 ([include/Hpack.h](include/Hpack.h))**: 完整实现 HPACK 算法，包括静态表、动态表管理及哈夫曼编码/解码，并保证多线程环境下的动态表一致性。

### 4. 功能扩展 (Extensions)
- **中间件系统 ([include/Middleware.h](include/Middleware.h))**:
    - 提供 `before_handle` 和 `after_handle` 钩子。
    - 示例实现：`LoggerMiddleware` (日志)、`AuthMiddleware` (鉴权)。
- **工具库 ([include/util.h](include/util.h))**:
    - 包含 Base64 编码、SHA-1 哈希、MIME 类型推导等常用工具。
- **JSON 支持**: 集成 `nlohmann/json` ([include/json.hpp](include/json.hpp))，支持一键读写 JSON 数据。

### 5. 目录结构
- `include/`: 核心框架头文件。
- `test/`: 示例程序与测试代码。
- `static_file/`: 默认静态资源存放目录。
- `user/`: 用户上传文件目录。

---

## 快速示例 (`test/test6.cpp`)
```cpp
#include "App.h"

int main() {
    crow::App app;

    app.add_get_route("/", [](crow::Request& req, crow::Response& res) {
        res.body = "Hello Crow!";
    });

    app.port(8080).run();
}
```

# HTTP/1.x 协议详细运行过程

## 概述

HTTP/1.x 是当前互联网上最广泛使用的应用层协议之一，包括 HTTP/1.0 和 HTTP/1.1 两个主要版本。本项目实现了完整的 HTTP/1.x 协议处理，支持持久连接、分块传输编码、静态文件服务等核心功能。

***

## 协议运行流程

### 1. 连接建立阶段

#### 1.1 TCP 握手

当客户端发起连接时，首先进行 TCP 三次握手：

```
客户端                          服务器
  |                               |
  | ------ SYN -----------------> |
  |                               |
  | <----- SYN + ACK ------------ |
  |                               |
  | ------ ACK -----------------> |
  |                               |
  |========= 连接建立 =========== |
```

#### 1.2 SSL/TLS 握手（HTTPS）

如果配置了 HTTPS，在 TCP 连接建立后进行 TLS 握手：

1. **客户端问候（Client Hello）**：客户端发送支持的协议版本、加密套件列表、随机数等
2. **服务器问候（Server Hello）**：服务器选择协议版本和加密套件，发送证书和随机数
3. **密钥交换**：客户端验证证书，生成预主密钥并发送给服务器
4. **加密通信**：双方基于预主密钥生成对称密钥，开始加密通信

#### 1.3 协议检测

`Session` 类负责协议检测，通过 ALPN（Application Layer Protocol Negotiation）扩展或协议特征判断使用 HTTP/1.x 还是 HTTP/2：

```cpp
// Session::detect_protocol_and_start()
void Session::detect_protocol_and_start() {
    // 通过 ALPN 协商结果判断协议
    auto alpn = ssl_socket_.next_layer().native_handle();
    if (/* ALPN 返回 h2 */) {
        protocol_handler_ = std::make_unique<Http2Handler>(...);
    } else {
        protocol_handler_ = std::make_unique<Http1Handler>(...);
    }
    protocol_handler_->start();
}
```

***

### 2. 请求接收阶段

#### 2.1 数据读取

`Http1Handler` 使用异步读取从 socket 接收数据：

```cpp
// Http1Handler::do_read()
void Http1Handler::do_read() {
    auto self(shared_from_this());
    asio::async_read_until(socket_, buffer_, "\r\n\r\n",
        [this, self](const asio::error_code& ec, std::size_t bytes_transferred) {
            if (!ec) {
                parse_request(bytes_transferred);
            }
        });
}
```

#### 2.2 请求解析

`Parse::parse_request()` 函数负责解析 HTTP 请求行和头部：

```cpp
// 请求行格式: METHOD PATH VERSION\r\n
// 示例: GET /api/users HTTP/1.1\r\n

// 头部格式: Header-Name: value\r\n
// 示例: Host: example.com\r\n
//       Content-Type: application/json\r\n
```

解析步骤：

1. **解析请求行**：提取 HTTP 方法、请求路径、协议版本
2. **解析头部**：解析键值对，存储到 `HeaderMap`
3. **处理请求体**：根据 `Content-Length` 或分块传输编码读取请求体

#### 2.3 请求对象构建

解析完成后构建 `Request` 对象：

```cpp
struct Request {
    HttpMethod method;                    // 请求方法: GET, POST, PUT, DELETE...
    std::string path;                     // 请求路径: /api/users
    std::string version;                  // 协议版本: HTTP/1.1
    std::unordered_map<std::string, std::string> query_params;  // 查询参数
    HeaderMap headers;                    // 请求头部
    std::string body;                     // 请求体
    std::unordered_map<std::string, std::string> path_params;   // 路径参数
    std::unordered_map<std::string, std::any> context;          // 上下文数据
    std::unordered_map<std::string, MultipartFile> files;       // 上传文件
};
```

***

### 3. 请求处理阶段

#### 3.1 路由匹配

`Route::match()` 使用前缀树（Trie）结构高效匹配路由：

```cpp
// 路由注册示例
app.get("/api/users", [](const Request& req, Response& res) {
    res.write_json({{"users", {{"id", 1}, {"name", "Alice"}}}});
});

// 路由匹配过程
HandlerFunc Route::match(Request& req) {
    // 1. 根据 HTTP 方法选择对应的路由树
    // 2. 遍历路径段进行匹配
    // 3. 提取动态路径参数（如 /users/{id}）
    // 4. 返回匹配的处理器函数
}
```

#### 3.2 中间件链执行

中间件按照注册顺序依次执行：

```
请求 → 中间件1 → 中间件2 → 路由处理器 → 中间件2 → 中间件1 → 响应
```

中间件实现示例：

```cpp
class LoggingMiddleware : public IMiddleware {
    bool before_handle(Request& req, Response& res) override {
        SPDLOG_INFO("Request: {} {}", req.method, req.path);
        return true;  // 继续执行下一个中间件
    }
    
    void after_handle(Request& req, Response& res) override {
        SPDLOG_INFO("Response: {}", (int)res.status);
    }
};
```

#### 3.3 请求体解析

根据 `Content-Type` 解析请求体：

| Content-Type                        | 解析方式                |
| ----------------------------------- | ------------------- |
| `application/json`                  | 使用 nlohmann/json 解析 |
| `application/x-www-form-urlencoded` | 解析为键值对              |
| `multipart/form-data`               | 解析为表单字段和文件          |
| `text/plain`                        | 直接读取为字符串            |

***

### 4. 响应生成阶段

#### 4.1 响应对象构建

```cpp
struct Response {
    std::string version = "HTTP/1.1 ";   // 协议版本
    HttpStatus status = HttpStatus::OK;  // 状态码
    HeaderMap headers;                   // 响应头部
    bool skip_body = false;              // 是否跳过响应体
    std::string body;                    // 响应体内容
    std::string file_path;               // 静态文件路径
};
```

#### 4.2 响应头部设置

常用响应头部：

| 头部名称                | 说明    | 示例值                               |
| ------------------- | ----- | --------------------------------- |
| `Content-Type`      | 响应体类型 | `application/json; charset=utf-8` |
| `Content-Length`    | 响应体长度 | `1234`                            |
| `Transfer-Encoding` | 传输编码  | `chunked`                         |
| `Connection`        | 连接管理  | `Keep-Alive`, `Close`             |
| `Cache-Control`     | 缓存控制  | `max-age=3600`                    |

#### 4.3 JSON 响应

```cpp
void Response::write_json(const json& j) {
    body = j.dump();
    headers["Content-Type"] = "application/json; charset=utf-8";
    headers["Content-Length"] = std::to_string(body.size());
}
```

***

### 5. 响应发送阶段

#### 5.1 响应格式

HTTP/1.x 响应格式：

```
HTTP/1.1 200 OK\r\n
Content-Type: application/json\r\n
Content-Length: 42\r\n
Connection: Keep-Alive\r\n
\r\n
{"status":"success","data":[...]}
```

#### 5.2 分块传输编码

当响应体大小未知时使用分块传输：

```cpp
// 分块格式
headers["Transfer-Encoding"] = "chunked";

// 分块数据格式
// <十六进制长度>\r\n
// <数据>\r\n
// ...
// 0\r\n\r\n

// 示例
// 5\r\n
// Hello\r\n
// 0\r\n\r\n
```

#### 5.3 静态文件发送

对于静态文件请求，直接读取文件并发送：

```cpp
void Http1Handler::send_file(const std::string& file_path) {
    // 1. 检查文件是否存在
    // 2. 获取文件大小
    // 3. 设置 Content-Type（通过扩展名推断）
    // 4. 异步读取并发送文件内容
}
```

***

### 6. 连接管理阶段

#### 6.1 持久连接（HTTP/1.1）

HTTP/1.1 默认启用持久连接（Keep-Alive）：

```cpp
// 检查是否保持连接
bool keep_alive = (req.headers["Connection"] != "close");

if (keep_alive) {
    res.headers["Connection"] = "Keep-Alive";
    res.headers["Keep-Alive"] = "timeout=5, max=100";
    do_read();  // 继续接收下一个请求
} else {
    close();    // 关闭连接
}
```

#### 6.2 管道化（Pipelining）

HTTP/1.1 支持管道化，但本项目未实现完整的管道化支持：

```
客户端: 请求1 → 请求2 → 请求3
服务器: 响应1 → 响应2 → 响应3

注意：响应必须按请求顺序返回
```

#### 6.3 连接关闭

连接关闭方式：

1. **客户端主动关闭**：发送 `Connection: close` 头部
2. **服务器主动关闭**：超时或错误时关闭
3. **TCP 正常关闭**：双方发送 FIN 包

***

## 协议状态机

### 请求处理状态

```
                    ┌──────────────────┐
                    │   等待连接       │
                    └────────┬─────────┘
                             │ 连接建立
                             ▼
                    ┌──────────────────┐
                    │   读取请求行     │
                    └────────┬─────────┘
                             │ 读取完成
                             ▼
                    ┌──────────────────┐
                    │   读取头部       │
                    └────────┬─────────┘
                             │ 读取完成
                             ▼
              ┌───────────────────────────┐
              │ 是否有请求体？            │
              └───────────┬───────────────┘
                    Yes   │   No
                         │      │
                         ▼      ▼
              ┌─────────────────┐  ┌───────────────┐
              │   读取请求体     │  │ 执行路由匹配   │
              └────────┬────────┘  └───────┬───────┘
                       │                   │
                       └─────────┬─────────┘
                                 ▼
                    ┌──────────────────┐
                    │   执行中间件链    │
                    └────────┬─────────┘
                             │
                             ▼
                    ┌──────────────────┐
                    │   执行处理器      │
                    └────────┬─────────┘
                             │
                             ▼
                    ┌──────────────────┐
                    │   发送响应        │
                    └────────┬─────────┘
                             │
                    ┌────────┴────────┐
                    │Keep-Alive?      │
                    └───────┬─────────┘
                    Yes     │     No
                    │       │       │
                    ▼       │       ▼
            ┌───────────────┘  ┌──────────────┐
            │   等待下一个请求  │   关闭连接   │
            └──────────────────┘──────────────┘
```

***

## 关键技术点

### 1. 异步 I/O

使用 Asio 异步模型实现高并发：

```cpp
// 异步读取
asio::async_read_until(socket_, buffer_, "\r\n\r\n", handler);

// 异步写入
asio::async_write(socket_, response_buffer, handler);
```

### 2. 内存管理

使用智能指针管理生命周期：

```cpp
std::shared_ptr<Session>  // 会话共享指针
std::unique_ptr<ProtocolHandler>  // 协议处理器独占指针
```

### 3. 线程安全

使用互斥锁保护共享资源：

```cpp
std::mutex ws_write_mutex_;  // WebSocket 写锁
std::mutex hpack_encode_mutex_;  // HPACK 编码锁
```

***

## 与 HTTP/2 的对比

| 特性    | HTTP/1.x | HTTP/2    |
| ----- | -------- | --------- |
| 多路复用  | 不支持      | 支持（单连接多流） |
| 头部压缩  | 不支持      | HPACK     |
| 服务器推送 | 不支持      | 支持        |
| 优先级   | 不支持      | 支持        |
| 流量控制  | 不支持      | 支持        |

***

## 常见问题

### Q: 为什么请求体为空？

**可能原因：**

1. `Content-Length` 头部缺失或不正确
2. 使用分块传输但未正确标记结束
3. 网络传输中断

### Q: 为什么连接被立即关闭？

**可能原因：**

1. 客户端发送了 `Connection: close`
2. 服务器超时配置过短
3. 发生协议错误

### Q: 如何支持大文件传输？

**解决方案：**

1. 使用分块传输编码（`Transfer-Encoding: chunked`）
2. 异步读取文件，避免内存溢出
3. 设置合理的缓冲区大小

***

## 参考文档

1. [RFC 7230 - HTTP/1.1: Message Syntax and Routing](https://tools.ietf.org/html/rfc7230)
2. [RFC 7231 - HTTP/1.1: Semantics and Content](https://tools.ietf.org/html/rfc7231)
3. [Boost.Asio Documentation](https://www.boost.org/doc/libs/1_78_0/doc/html/boost_asio.html)


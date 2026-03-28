# WebSocket 协议升级流程详解

## 概述

本文档详细讲解本框架中 WebSocket 协议升级的完整流程，包括从 HTTP 请求升级到 WebSocket 帧通信的每一个步骤。

---

## 1. 客户端发起升级请求

当浏览器想要建立 WebSocket 连接时，会先发送一个特殊的 HTTP 请求：

```http
GET /ws HTTP/1.1
Host: localhost:8080
Upgrade: websocket
Connection: Upgrade
Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==
Sec-WebSocket-Version: 13
```

**关键请求头说明：**

| 请求头 | 作用 |
|--------|------|
| `Upgrade: websocket` | 告诉服务器想要升级协议 |
| `Connection: Upgrade` | 表示这是一个升级请求 |
| `Sec-WebSocket-Key` | 客户端生成的随机 Base64 字符串（用于握手验证） |
| `Sec-WebSocket-Version: 13` | WebSocket 协议版本（RFC 6455） |

---

## 2. 服务器拦截升级请求

在 `Session.h:149-176` 中，框架在处理完 HTTP 请求后、发送响应前，会检查是否是 WebSocket 升级请求：

```cpp
// 新增拦截 WebSocket 升级请求
auto upgrade_it = req.headers.find("upgrade");
if (upgrade_it != req.headers.end() && isequal(upgrade_it->second, "websocket")) {
    auto key_it = req.headers.find("sec-websocket-key");
    if (key_it != req.headers.end()) {
        std::string client_key = key_it->second;
        // 计算响应密钥
        std::string accept_key = ws_util::calculate_accept_key(client_key);
        // 构造 101 升级响应
        std::string res_str =
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Accept: " + accept_key + "\r\n\r\n";
        // 异步发送
        asio::async_write(socket_, asio::buffer(*res_ptr), ...);
        return; // 直接结束原来的 HTTP 流
    }
}
```

---

## 3. 服务器计算 Accept-Key

在 `util.h:119-124` 中，框架按照 RFC 6455 规范计算响应密钥：

```cpp
inline std::string calculate_accept_key(const std::string& client_key) {
    // 魔法字符串，RFC6455 官方规定，绝不能改！
    std::string magic = client_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    return base64_encode(sha1(magic));
}
```

**原理解释：**
1. 将客户端的 Key 加上一个固定的"魔法字符串"（WebSocket 指南 UUID）
2. 对拼接后的字符串做 SHA-1 哈希（20 字节）
3. 将结果做 Base64 编码

**为什么需要这个设计？**
- 防止不支持 WebSocket 的代理服务器错误缓存响应
- 确保服务器确实理解了 WebSocket 协议（而不是简单地 echo 客户端的 Key）

---

## 4. 返回 101 响应，完成升级

服务器返回的响应示例：

```http
HTTP/1.1 101 Switching Protocols
Upgrade: websocket
Connection: Upgrade
Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=
```

**`101 Switching Protocols`** 表示协议升级成功，之后就不再是 HTTP 协议了，而是纯 WebSocket 帧通信。

---

## 5. 进入 WebSocket 通信循环

升级完成后，调用 `do_ws_read_header()` 进入纯粹的 WebSocket 通信：

```cpp
void do_ws_read_header() {
    auto self = shared_from_this();
    // 读取 WebSocket 帧的前 2 字节
    asio::async_read(socket_, asio::buffer(ws_header_, 2), ...);
}
```

### WebSocket 帧格式（前 2 字节）

```
Byte 0: FIN(1 bit) + RSV(3 bits) + Opcode(4 bits)
Byte 1: MASK(1 bit) + Payload Length(7 bits)
```

**字段详解：**

| 字段 | 位数 | 说明 |
|------|------|------|
| FIN | 1 | 是否为最后一个分片（1 表示结束，0 表示后续还有分片） |
| RSV1-3 | 3 | 保留位，必须为 0 |
| Opcode | 4 | 操作码，定义帧类型（0x1=文本，0x2=二进制，0x8=关闭，0x9=ping，0xA=pong） |
| MASK | 1 | 是否掩码（客户端→服务器必须为 1，服务器→客户端必须为 0） |
| Payload Length | 7 | 有效载荷长度（>125 时需扩展） |

---

## 6. 读取并解码消息

客户端发送的帧必须带掩码（MASK），服务器需要解码：

```cpp
// 提取 4 字节的掩码密钥
uint8_t mask_key[4] = {
    static_cast<uint8_t>(ws_payload_[0]), static_cast<uint8_t>(ws_payload_[1]),
    static_cast<uint8_t>(ws_payload_[2]), static_cast<uint8_t>(ws_payload_[3])
};

// 异或解码
std::string message;
message.resize(length);
for (size_t i = 0; i < length; ++i) {
    message[i] = ws_payload_[i + 4] ^ mask_key[i % 4];
}
```

**为什么客户端必须 MASK？**
- 防止某些老式代理服务器缓存 WebSocket 数据
- 增加数据安全性（避免明文暴露）

---

## 7. 发送 WebSocket 响应

服务器回送的帧不需要掩码：

```cpp
void do_ws_write(const std::string& message) {
    std::vector<uint8_t> frame;
    frame.push_back(0x81); // FIN=1, Opcode=1 (文本帧)
    frame.push_back(static_cast<uint8_t>(message.size())); // 长度 < 126
    frame.insert(frame.end(), message.begin(), message.end()); //  payload
    asio::async_write(socket_, asio::buffer(*fram_ptr), ...);
}
```

---

## 时序图

```
客户端                          服务器
  |                              |
  | --- HTTP Upgrade 请求 -------> |
  |                              | 检查 Upgrade: websocket
  |                              | 检查 Sec-WebSocket-Key
  |                              | 计算 Accept-Key
  | <--- 101 Switching ---------- |
  |       Protocols              |
  |                              | do_ws_read_header()
  |                              | (循环读取帧头)
  | --- WebSocket 帧 (带掩码) ---> | 读取 2 字节帧头
  |                              | 读取 Mask-Key + Payload
  |                              | 异或解码
  |                              | 处理消息
  | <--- WebSocket 帧 (无掩码) --- | Echo 响应
  |                              | do_ws_read_header() (循环)
  |                              |
```

---

## 核心代码文件

| 文件 | 功能 |
|------|------|
| `Session.h:149-176` | WebSocket 升级请求拦截与响应 |
| `Session.h:275-406` | WebSocket 帧读写循环 |
| `util.h:44-125` | Base64 编码、SHA-1 哈希、Accept-Key 计算 |

---

## 关键点总结

| 阶段 | 关键点 |
|------|--------|
| 升级请求 | 检查 `Upgrade: websocket` 和 `Sec-WebSocket-Key` |
| 握手响应 | SHA-1 + Base64 计算 Accept-Key（魔法字符串不可变） |
| 101 响应 | 切换到 WebSocket 协议，脱离 HTTP |
| 数据帧 | 客户端必须 MASK，服务器不能 MASK |
| 循环通信 | `do_ws_read_header()` → `do_ws_read_payload()` → `do_ws_write()` → 循环 |

---

## 扩展阅读

- [RFC 6455 - The WebSocket Protocol](https://datatracker.ietf.org/doc/html/rfc6455)
- [MDN WebSocket API](https://developer.mozilla.org/zh-CN/docs/Web/API/WebSocket)

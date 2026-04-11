# OpenSSL/HTTPS 加密过程讲解

## 概述

HTTPS 是 HTTP 协议的安全版本，通过 SSL/TLS 协议对数据进行加密传输。本项目使用 OpenSSL 库实现 HTTPS 支持，包括证书管理、密钥交换、数据加密等功能。

---

## HTTPS 加密流程

### 1. 加密体系架构

```
┌─────────────────────────────────────────────────────────────────────────────┐
│                              HTTPS 协议栈                                  │
├─────────────────────────────────────────────────────────────────────────────┤
│  Application Layer (HTTP)                                                  │
│  └── 明文请求/响应                                                         │
├─────────────────────────────────────────────────────────────────────────────┤
│  Presentation Layer (TLS)                                                  │
│  ├── 记录协议（Record Protocol）                                           │
│  │   ├── 分片                                                              │
│  │   ├── 压缩（可选）                                                       │
│  │   ├── 加密                                                              │
│  │   └── 消息认证码（MAC）                                                   │
│  └── 握手协议（Handshake Protocol）                                         │
│      ├── 密码套件协商                                                        │
│      ├── 密钥交换                                                          │
│      ├── 证书验证                                                          │
│      └── 会话密钥生成                                                        │
├─────────────────────────────────────────────────────────────────────────────┤
│  Transport Layer (TCP)                                                     │
│  └── 可靠传输                                                              │
└─────────────────────────────────────────────────────────────────────────────┘
```

---

### 2. TLS 握手过程

#### 2.1 完整握手流程

```
客户端                                      服务器
  |                                           |
  | === 1. Client Hello ===                  |
  | -- Version (TLS 1.3)                    --> |
  | -- Random (Client Random)               --> |
  | -- Cipher Suites (支持的加密套件)         --> |
  | -- Compression Methods                  --> |
  | -- Extensions (ALPN, SNI, ...)          --> |
  |                                           |
  | === 2. Server Hello ===                  |
  | <-- Version (TLS 1.3)                   -- |
  | <-- Random (Server Random)              -- |
  | <-- Cipher Suite (选定的加密套件)         -- |
  | <-- Extensions (ALPN, ...)              -- |
  |                                           |
  | === 3. Server Certificate ===            |
  | <-- Certificate Chain                   -- |
  | <-- Server Key Exchange (可选)           -- |
  | <-- Certificate Request (可选)           -- |
  | <-- Server Hello Done                   -- |
  |                                           |
  | === 4. Client Certificate === (可选)     |
  | -- Certificate                         --> |
  | -- Certificate Verify                  --> |
  |                                           |
  | === 5. Client Key Exchange ===           |
  | -- Pre-Master Secret                   --> |
  |                                           |
  | === 6. Change Cipher Spec ===            |
  | -- Change Cipher Spec                  --> |
  | -- Finished                            --> |
  |                                           |
  | === 7. Change Cipher Spec ===            |
  | <-- Change Cipher Spec                 -- |
  | <-- Finished                           -- |
  |                                           |
  | ========== 加密通信开始 ==========        |
  | -- [Encrypted] HTTP Request            --> |
  | <-- [Encrypted] HTTP Response          -- |
```

#### 2.2 Client Hello

客户端发起握手请求：

```cpp
// 客户端发送的随机数（32 字节）
struct {
    uint32_t gmt_unix_time;     // 格林威治时间戳
    uint8_t random_bytes[28];   // 随机字节
} client_random;

// 支持的密码套件列表
const std::vector<uint16_t> cipher_suites = {
    TLS_AES_256_GCM_SHA384,  // TLS 1.3
    TLS_CHACHA20_POLY1305_SHA256,
    TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,  // TLS 1.2
    TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
};

// 扩展列表
struct Extension {
    uint16_t type;
    std::vector<uint8_t> data;
};

// ALPN 扩展（协议协商）
Extension alpn_ext = {
    .type = 0x0010,  // ALPN
    .data = {0x02, 'h', '2', 0x08, 'h', 't', 't', 'p', '/', '1', '.', '1'}
};
```

#### 2.3 Server Hello

服务器响应：

```cpp
// 服务器随机数（32 字节）
struct {
    uint32_t gmt_unix_time;     // 格林威治时间戳
    uint8_t random_bytes[28];   // 随机字节
} server_random;

// 选定的密码套件
uint16_t selected_cipher_suite = TLS_AES_256_GCM_SHA384;

// ALPN 协商结果
std::string selected_protocol = "h2";  // HTTP/2
```

#### 2.4 证书链

服务器发送证书：

```cpp
// X.509 证书结构
struct Certificate {
    uint32_t length;
    std::vector<uint8_t> data;  // DER 编码的证书
};

// 证书链
std::vector<Certificate> certificate_chain;

// 证书包含的信息：
// - 版本号
// - 序列号
// - 签名算法
// - 颁发者
// - 有效期
// - 主体（域名）
// - 公钥
// - 签名
```

#### 2.5 密钥交换（TLS 1.3）

TLS 1.3 使用椭圆曲线 Diffie-Hellman（ECDH）：

```cpp
// 客户端生成临时密钥对
EC_KEY* client_ec_key = EC_KEY_new_by_curve_name(NID_X25519);
EC_KEY_generate_key(client_ec_key);

// 获取客户端公钥
size_t pub_key_len = EC_KEY_get_public_key_affine_coordinates(
    client_ec_key, &x, &y, NULL);

// 发送客户端公钥
send_client_key_exchange(x, y);

// 使用服务器公钥计算共享密钥
EC_POINT* server_pub_key = ...;  // 从服务器证书获取
EC_POINT* shared_secret = EC_POINT_new(EC_KEY_get_group(client_ec_key));
EC_POINT_mul(EC_KEY_get_group(client_ec_key), shared_secret, NULL, 
            server_pub_key, EC_KEY_get_private_key(client_ec_key), NULL);
```

---

### 3. 会话密钥生成

#### 3.1 密钥派生函数（KDF）

TLS 使用 HKDF 派生会话密钥：

```cpp
// TLS 1.3 密钥派生流程
std::vector<uint8_t> master_secret = HKDF(
    secret = shared_secret,           // ECDH 共享密钥
    salt = client_random + server_random,  // 盐值
    info = "tls13 key expansion",     // 上下文信息
    length = 48                       // 输出长度
);

// 派生各密钥
std::vector<uint8_t> client_write_key = master_secret[0:16];
std::vector<uint8_t> server_write_key = master_secret[16:32];
std::vector<uint8_t> client_write_iv = master_secret[32:40];
std::vector<uint8_t> server_write_iv = master_secret[40:48];
```

#### 3.2 密钥用途

| 密钥类型 | 用途 | 长度 |
|----------|------|------|
| Client Write Key | 客户端发送数据加密 | 16/24/32 字节 |
| Server Write Key | 服务器发送数据加密 | 16/24/32 字节 |
| Client Write IV | 客户端初始化向量 | 12 字节（GCM） |
| Server Write IV | 服务器初始化向量 | 12 字节（GCM） |

---

### 4. 记录协议

#### 4.1 加密流程

```cpp
// TLS 记录格式
struct TLSRecord {
    uint8_t content_type;   // 内容类型（Handshake, Application, Alert, ChangeCipherSpec）
    uint16_t version;       // 协议版本
    uint16_t length;        // 负载长度（最大 16384 字节）
    std::vector<uint8_t> encrypted_payload;  // 加密后的负载
};

// 加密过程
std::vector<uint8_t> encrypt_record(const std::vector<uint8_t>& plaintext) {
    // 1. 分片（最大 16384 字节）
    // 2. 添加记录头部
    // 3. 计算 MAC（如果需要）
    // 4. 加密（AES-GCM）
    // 5. 添加认证标签（GCM）
    
    // AES-GCM 加密
    uint8_t iv[12];
    generate_iv(iv);  // IV = counter + sequence number
    
    uint8_t tag[16];  // 认证标签
    aes_gcm_encrypt(key, iv, plaintext, associated_data, ciphertext, tag);
    
    // 输出: ciphertext + tag
}
```

#### 4.2 AES-GCM 模式

```cpp
// AES-GCM 加密
void aes_gcm_encrypt(
    const uint8_t* key,        // 加密密钥
    const uint8_t* iv,         // 初始化向量（12 字节）
    const uint8_t* plaintext,  // 明文
    const uint8_t* ad,         // 关联数据（认证但不加密）
    uint8_t* ciphertext,       // 密文输出
    uint8_t* tag               // 认证标签（16 字节）
) {
    // 1. 认证阶段：处理关联数据
    gcm_aad(ad, ad_len);
    
    // 2. 加密阶段：处理明文
    gcm_encrypt(plaintext, plaintext_len, ciphertext);
    
    // 3. 生成认证标签
    gcm_tag(tag);
}
```

---

### 5. 本项目实现

#### 5.1 SSL 上下文配置

```cpp
void App::init_ssl(const std::string& cert_path, const std::string& key_path) {
    // 创建 SSL 上下文
    ssl_ctx_ = std::make_unique<asio::ssl::context>(asio::ssl::context::tlsv13);
    
    // 加载证书和私钥
    ssl_ctx_->use_certificate_chain_file(cert_path);
    ssl_ctx_->use_private_key_file(key_path, asio::ssl::context::pem);
    
    // 配置密码套件
    ssl_ctx_->set_options(
        asio::ssl::context::default_workarounds |
        asio::ssl::context::no_sslv2 |
        asio::ssl::context::no_sslv3 |
        asio::ssl::context::single_dh_use
    );
    
    // 设置 ALPN 协议列表
    ssl_ctx_->set_alpn_protos({0x02, 'h', '2', 0x08, 'h', 't', 't', 'p', '/', '1', '.', '1'});
}
```

#### 5.2 SSL 握手

```cpp
void Session::start_ssl_handshake() {
    auto self(shared_from_this());
    
    // 异步 SSL 握手
    ssl_socket_.async_handshake(asio::ssl::stream_base::server,
        [this, self](const asio::error_code& ec) {
            if (!ec) {
                // 握手成功，检测协议
                detect_protocol_and_start();
            } else {
                SPDLOG_ERROR("SSL handshake failed: {}", ec.message());
                close();
            }
        });
}
```

#### 5.3 加密数据读写

```cpp
// 异步读取加密数据
void Http1Handler::do_read() {
    auto self(shared_from_this());
    
    asio::async_read_until(ssl_socket_, buffer_, "\r\n\r\n",
        [this, self](const asio::error_code& ec, std::size_t bytes_transferred) {
            if (!ec) {
                // 数据已自动解密
                parse_request(bytes_transferred);
            }
        });
}

// 异步写入加密数据
void Http1Handler::do_write(const std::string& response) {
    auto self(shared_from_this());
    
    asio::async_write(ssl_socket_, asio::buffer(response),
        [this, self](const asio::error_code& ec, std::size_t) {
            if (!ec) {
                // 数据已自动加密发送
            }
        });
}
```

---

### 6. 证书管理

#### 6.1 证书类型

| 类型 | 说明 | 适用场景 |
|------|------|----------|
| 自签名证书 | 自己签发的证书 | 开发、测试 |
| 域名验证证书（DV） | 验证域名所有权 | 个人网站、博客 |
| 组织验证证书（OV） | 验证组织身份 | 企业网站 |
| 扩展验证证书（EV） | 最高级别验证 | 金融、电商网站 |

#### 6.2 证书生成

```bash
# 生成私钥（2048 位）
openssl genrsa -out server.key 2048

# 生成证书签名请求（CSR）
openssl req -new -key server.key -out server.csr \
    -subj "/CN=example.com/O=Example Inc/C=US"

# 自签名证书（有效期 365 天）
openssl x509 -req -days 365 -in server.csr -signkey server.key -out server.crt

# 查看证书信息
openssl x509 -in server.crt -text -noout
```

#### 6.3 证书验证

```cpp
bool verify_certificate(bool preverified, asio::ssl::verify_context& ctx) {
    // 获取证书链
    X509_STORE_CTX* store_ctx = ctx.native_handle();
    STACK_OF(X509)* certs = X509_STORE_CTX_get_chain(store_ctx);
    
    // 获取叶证书
    X509* cert = sk_X509_value(certs, 0);
    
    // 验证域名
    char* subject_name = X509_NAME_oneline(X509_get_subject_name(cert), NULL, 0);
    bool valid = check_domain(subject_name, expected_domain);
    
    OPENSSL_free(subject_name);
    return valid && preverified;
}
```

---

## TLS 版本对比

| 特性 | TLS 1.0 | TLS 1.1 | TLS 1.2 | TLS 1.3 |
|------|---------|---------|---------|---------|
| 发布年份 | 1999 | 2006 | 2008 | 2018 |
| 对称加密 | RC4, DES | 3DES | AES | AES-GCM, ChaCha20 |
| 密钥交换 | RSA, DHE | RSA, DHE | ECDHE, RSA | ECDHE |
| 哈希算法 | MD5, SHA-1 | SHA-1 | SHA-256+ | SHA-256+ |
| 握手次数 | 2-RTT | 2-RTT | 2-RTT | 1-RTT |
| 安全性 | 弱 | 中 | 强 | 最强 |

---

## 常见问题

### Q: 如何生成有效的 SSL 证书？

**解决方案：**
1. 使用 Let's Encrypt 获取免费证书
2. 使用 OpenSSL 生成自签名证书（仅用于开发）
3. 从正规 CA 购买证书

### Q: TLS 握手失败的原因？

**可能原因：**
1. 证书过期或无效
2. 客户端不支持服务器的密码套件
3. 时间不同步（证书有效期检查失败）
4. 证书域名不匹配

### Q: 如何启用 TLS 1.3？

**解决方案：**
1. 确保 OpenSSL 版本 >= 1.1.1
2. 配置 SSL 上下文使用 `tlsv13`
3. 设置支持的密码套件

---

## 性能优化

### 1. 会话复用

```cpp
// 启用会话缓存
ssl_ctx_->set_session_cache_mode(asio::ssl::context::server);
ssl_ctx_->set_session_id_context("crow-server");

// 设置会话超时（300 秒）
ssl_ctx_->set_timeout(300);
```

### 2. 异步 I/O

使用 Asio 的异步模型避免阻塞：

```cpp
// 异步握手
ssl_socket_.async_handshake(...);

// 异步读写
asio::async_read(...);
asio::async_write(...);
```

### 3. 证书链优化

减少证书链长度，提升握手速度：

```cpp
// 使用完整的证书链
ssl_ctx_->use_certificate_chain_file("full_chain.crt");
```

---

## 安全最佳实践

### 1. 禁用弱协议和加密套件

```cpp
ssl_ctx_->set_options(
    asio::ssl::context::no_sslv2 |
    asio::ssl::context::no_sslv3 |
    asio::ssl::context::no_tlsv1 |
    asio::ssl::context::no_tlsv1_1
);
```

### 2. 使用强密码套件

```cpp
// 仅使用 TLS 1.3 的强套件
ssl_ctx_->set_cipher_list("TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256");
```

### 3. 定期更新证书

设置证书过期提醒，及时更新证书。

---

## 参考文档

1. [RFC 8446 - TLS 1.3](https://tools.ietf.org/html/rfc8446)
2. [OpenSSL Documentation](https://www.openssl.org/docs/)
3. [Asio SSL Tutorial](https://www.boost.org/doc/libs/1_78_0/doc/html/boost_asio/example/cpp11/ssl/)
4. [Let's Encrypt](https://letsencrypt.org/)
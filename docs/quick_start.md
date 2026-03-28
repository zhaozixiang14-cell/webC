# 快速入门指南

## 1. 环境要求

- C++17 或更高版本
- CMake 3.14+
- ASIO 库
- OpenSSL (用于 HTTPS)

---

## 2. 最简示例 (5 行代码启动服务器)

```cpp
#include "include/App.h"

int main() {
    crow::App app;
    app.add_get_route("/", [](crow::Request& req, crow::Response& res) {
        res.body = "Hello, World!";
    });
    app.port(8080).run();
    return 0;
}
```

**访问**: `http://localhost:8080/`

---

## 3. 完整示例 (HTTPS + 中间件 + 蓝图 + 文件上传)

```cpp
#include "include/App.h"
#include "include/Middleware/LoggerMiddleWare.h"
#include "UserController.h"  // 自定义控制器

int main() {
    crow::App app;

    // 1. 配置 SSL
    app.ssl_file("server.crt", "server.key");

    // 2. 注册中间件
    app.use_middleware<crow::LoggerMiddleware>();

    // 3. 配置静态文件目录
    app.set_static_dir("/static", "./public");

    // 4. 注册蓝图 (模块化路由)
    crow::Blueprint user_bp = user::get_user_bp();
    app.register_blueprint(user_bp);

    // 5. 注册根路由
    app.add_get_route("/", [](crow::Request& req, crow::Response& res) {
        res.status = crow::HttpStatus::OK;
        res.headers["Content-Type"] = "text/html; charset=utf-8";
        res.body = "<h1>服务器运行正常！</h1><a href='/static/index.html'>进入系统</a>";
    });

    // 6. 文件上传示例
    app.add_post_route("/upload", [](crow::Request& req, crow::Response& res) {
        if (req.files.find("avatar") != req.files.end()) {
            auto& file = req.files["avatar"];
            std::string path = "./uploads/" + file.filename;
            if (file.save_to(path)) {
                res.write_json({{"code", 200}, {"msg", "上传成功"}});
            } else {
                res.write_json({{"code", 500}, {"msg", "保存失败"}});
            }
        } else {
            res.write_json({{"code", 400}, {"msg", "未找到文件"}});
        }
    });

    // 7. 启动服务器
    app.port(8443).run();
}
```

---

## 4. 路由使用

### 4.1 基本路由

```cpp
// GET 请求
app.add_get_route("/hello", [](crow::Request& req, crow::Response& res) {
    res.body = "Hello!";
});

// POST 请求
app.add_post_route("/submit", [](crow::Request& req, crow::Response& res) {
    res.body = "Data received: " + req.body;
});

// HEAD 请求
app.add_head_route("/status", [](crow::Request& req, crow::Response& res) {
    res.status = crow::HttpStatus::OK;
});
```

### 4.2 动态路由参数

```cpp
// 整数参数 <int:name>
app.add_get_route("/user/<int:id>", [](crow::Request& req, crow::Response& res) {
    std::string id = req.path_params["id"];  // 如 /user/123 → id="123"
    res.body = "User ID: " + id;
});

// 字符串参数 <string:name>
app.add_get_route("/post/<string:slug>", [](crow::Request& req, crow::Response& res) {
    std::string slug = req.path_params["slug"];
    res.body = "Post: " + slug;
});

// 贪婪路径 <path:name>
app.add_get_route("/files/<path:filepath>", [](crow::Request& req, crow::Response& res) {
    std::string filepath = req.path_params["filepath"];  // 如 /files/a/b/c.txt → filepath="a/b/c.txt"
    res.body = "File: " + filepath;
});
```

### 4.3 查询参数

```cpp
// URL: /search?keyword=cpp&limit=10
app.add_get_route("/search", [](crow::Request& req, crow::Response& res) {
    std::string keyword = req.query_params["keyword"];
    std::string limit = req.query_params["limit"];
    res.body = "Search: " + keyword + ", Limit: " + limit;
});
```

---

## 5. JSON 处理

### 5.1 接收 JSON

```cpp
app.add_post_route("/api/user", [](crow::Request& req, crow::Response& res) {
    crow::json data = req.get_json();

    std::string name = data["name"];
    int age = data["age"];

    res.write_json({
        {"code", 200},
        {"msg", "success"},
        {"user_id", 12345}
    });
});
```

### 5.2 发送 JSON

```cpp
app.add_get_route("/api/profile", [](crow::Request& req, crow::Response& res) {
    crow::json profile = {
        {"id", 1},
        {"name", "张三"},
        {"email", "zhangsan@example.com"},
        {"skills", {"C++", "Python", "Go"}}
    };
    res.write_json(profile);
});
```

---

## 6. 文件上传

### 6.1 前端表单

```html
<form id="uploadForm">
    <input type="file" name="avatar" accept="image/*">
    <button type="submit">上传</button>
</form>

<script>
document.getElementById('uploadForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    const formData = new FormData(e.target);
    const res = await fetch('/upload', {
        method: 'POST',
        body: formData
    });
    const data = await res.json();
    console.log(data);
});
</script>
```

### 6.2 后端处理

```cpp
app.add_post_route("/upload", [](crow::Request& req, crow::Response& res) {
    // 检查文件是否存在
    if (req.files.find("avatar") == req.files.end()) {
        res.status = crow::HttpStatus::BAD_REQUEST;
        res.write_json({{"code", 400}, {"msg", "未找到文件"}});
        return;
    }

    auto& file = req.files["avatar"];

    // 获取文件信息
    std::string filename = file.filename;
    std::string content_type = file.content_type;
    size_t size = file.data.size();

    // 保存到磁盘
    if (file.save_to("./uploads/" + filename)) {
        res.write_json({
            {"code", 200},
            {"msg", "上传成功"},
            {"filename", filename},
            {"size", size}
        });
    } else {
        res.write_json({{"code", 500}, {"msg", "保存失败"}});
    }
});
```

---

## 7. 中间件

### 7.1 使用内置中间件

```cpp
// 日志中间件
app.use_middleware<crow::LoggerMiddleware>();

// 鉴权中间件
app.use_middleware<crow::AuthMiddleware>();
```

### 7.2 自定义中间件

```cpp
// MyMiddleware.h
class MyMiddleware : public crow::IMiddleware {
public:
    bool before_handle(crow::Request& req, crow::Response& res) override {
        std::cout << "[Before] " << req.path << std::endl;

        // 返回 false 可以阻止后续处理
        if (req.path == "/forbidden") {
            res.status = crow::HttpStatus::FORBIDDEN;
            res.body = "Access Denied";
            return false;
        }

        // 可以在 context 中传递数据
        req.context["request_time"] = std::chrono::system_clock::now();
        return true;
    }

    void after_handle(crow::Request& req, crow::Response& res) override {
        auto time = std::any_cast<std::chrono::system_clock::time_point>(
            req.context["request_time"]
        );
        std::cout << "[After] 处理完成" << std::endl;
    }
};

// 注册
app.use_middleware<MyMiddleware>();
```

---

## 8. 蓝图 (Blueprint)

蓝图用于组织具有公共前缀的路由，实现模块化开发：

```cpp
// UserController.h
#include "include/Blueprint.h"

namespace user {

crow::Blueprint get_user_bp() {
    crow::Blueprint bp("/user");  // 公共前缀

    bp.add_post_route("/login", [](crow::Request& req, crow::Response& res) {
        // 处理 /user/login
        res.write_json({{"msg", "登录成功"}});
    });

    bp.add_get_route("/profile", [](crow::Request& req, crow::Response& res) {
        // 处理 /user/profile
        res.write_json({{"name", "张三"}});
    });

    return bp;
}

}

// main.cpp
#include "UserController.h"

int main() {
    crow::App app;

    // 注册蓝图
    crow::Blueprint user_bp = user::get_user_bp();
    app.register_blueprint(user_bp);

    // 最终路由:
    // /user/login
    // /user/profile

    app.port(8080).run();
}
```

---

## 9. 静态文件服务

```cpp
// 配置静态文件目录
app.set_static_dir("/static", "./public");

// 访问方式:
// https://localhost:8443/static/css/style.css  → 读取 ./public/css/style.css
// https://localhost:8443/static/js/app.js      → 读取 ./public/js/app.js
// https://localhost:8443/static/images/logo.png → 读取 ./public/images/logo.png
```

自动识别的 MIME 类型：
- `.html` → `text/html`
- `.css` → `text/css`
- `.js` → `application/javascript`
- `.json` → `application/json`
- `.png` → `image/png`
- `.jpg/.jpeg` → `image/jpeg`
- `.gif` → `image/gif`

---

## 10. HTTPS 配置

### 10.1 生成自签名证书 (开发用)

```bash
# 生成私钥
openssl genrsa -out server.key 2048

# 生成证书
openssl req -new -x509 -key server.key -out server.crt -days 365

# 按提示填写信息（开发环境可直接回车）
```

### 10.2 加载证书

```cpp
app.ssl_file("server.crt", "server.key");
app.port(8443).run();  // HTTPS 默认端口
```

---

## 11. WebSocket 使用

### 11.1 前端连接

```javascript
const ws = new WebSocket('wss://localhost:8443/ws');

ws.onopen = () => {
    console.log('连接成功');
    ws.send('Hello Server!');
};

ws.onmessage = (event) => {
    console.log('收到消息:', event.data);
};

ws.onclose = () => {
    console.log('连接关闭');
};
```

### 11.2 后端处理

框架自动处理 WebSocket 升级请求，无需额外配置。当检测到 `Upgrade: websocket` 请求时，会自动进入 WebSocket 通信循环。

---

## 12. 调试技巧

### 12.1 查看日志

`LoggerMiddleware` 会输出：
- 请求到达时间
- 请求详细信息
- 响应详细信息
- 处理耗时

### 12.2 常见错误

| 错误 | 原因 | 解决方法 |
|------|------|----------|
| 证书加载失败 | 路径错误或证书损坏 | 检查文件路径，重新生成证书 |
| 端口占用 | 端口已被使用 | 更换端口或关闭占用进程 |
| 路由不匹配 | 路径或方法错误 | 检查路由注册和方法类型 |
| JSON 解析失败 | 请求体不是合法 JSON | 检查 Content-Type 和请求体格式 |

---

## 13. 下一步

- 阅读 [`architecture.md`](architecture.md) 了解整体架构
- 阅读 [`websocket_upgrade.md`](websocket_upgrade.md) 了解 WebSocket 原理
- 参考 `test/` 目录下的示例代码
- 尝试编写自己的 Controller 和业务逻辑

#include "../include/App.h"
#include "../include/util.h"
#include <sstream>

namespace crow {

/**
 * @brief 构造函数，初始化应用
 * 
 * @param num 工作线程数量（默认5个）
 */
App::App(int num) : acceptor_(io),
    workPool_(std::make_unique<workPool>(num)),
    ssl_context_(asio::ssl::context::tlsv12_server) {}

/**
 * @brief 设置监听端口
 * 
 * @param port 端口号
 * @return App 引用，支持链式调用
 */
App& App::port(uint32_t port) {
    port_ = port;
    return *this;
}

/**
 * @brief 注册 GET 路由
 * 
 * @param path 路由路径
 * @param func 处理函数
 * @return App 引用，支持链式调用
 */
App& App::add_get_route(const std::string& path, HandlerFunc func) {
    router_.add_route(HttpMethod::GET, path, std::move(func));
    return *this;
}

/**
 * @brief 注册 POST 路由
 * 
 * @param path 路由路径
 * @param func 处理函数
 * @return App 引用，支持链式调用
 */
App& App::add_post_route(const std::string& path, HandlerFunc func) {
    router_.add_route(HttpMethod::POST, path, std::move(func));
    return *this;
}

/**
 * @brief 注册 HEAD 路由
 * 
 * @param path 路由路径
 * @param func 处理函数
 * @return App 引用，支持链式调用
 */
App& App::add_head_route(const std::string& path, HandlerFunc func) {
    router_.add_route(HttpMethod::HEAD, path, std::move(func));
    return *this;
}

/**
 * @brief 注册蓝图
 * 
 * 将蓝图中定义的所有路由注册到主路由器
 * 
 * @param bp 蓝图对象
 * @return App 引用，支持链式调用
 */
App& App::register_blueprint(const Blueprint& bp) {
    for (auto& r : bp.routes()) {
        std::string full_path = bp.get_prefix() + r.path;
        
        size_t pos;
        while ((pos = full_path.find("//")) != std::string::npos) {
            full_path.replace(pos, 2, "/");
        }
        
        router_.add_route(r.method, full_path, r.func);
    }
    return *this;
}

/**
 * @brief 注册 WebSocket 路由
 * 
 * @param path WebSocket 路由路径
 * @return WebSocketRule 引用，可链式设置回调函数
 */
WebSocketRule& App::ws_route(const std::string& path) {
    return router_.ws_route(path);
}

/**
 * @brief 注册静态文件夹
 * 
 * 使得能够访问硬盘上的静态资源，同时根据访问的路径自动获取对应的 MIME 类型
 * 
 * @param route_prefix 路由前缀（如 "/static"）
 * @param local_dir 本地目录（如 "./public"）
 * @return App 引用，支持链式调用
 * 
 * 示例：app.set_static_dir("/static", "./public");
 */
App& App::set_static_dir(const std::string& route_prefix, const std::string& local_dir) {
    std::string route_path = route_prefix + "/<path:filepath>";
    
    add_get_route(route_path, [local_dir](Request& req, Response& res) {
        std::string filepath = req.path_params["filepath"];
        
        // 安全检查：防止路径穿越攻击（如 /static/../../../etc/passwd）
        if (filepath.find("..") != std::string::npos) {
            res.status = HttpStatus::BAD_REQUEST;
            res.body = "Illegal Path!";
            return;
        }
        
        std::string full_path = local_dir + "/" + filepath;
        
        std::ifstream ifs(full_path, std::ios::binary | std::ios::ate);
        if (!ifs) {
            res.status = HttpStatus::NOT_FOUND;
            res.body = "404 NOT FOUND";
            return;
        }
        
        std::size_t size = ifs.tellg();
        ifs.close();
        
        res.headers["Content-Type"] = get_mime_type(full_path);
        res.headers["Content-Length"] = std::to_string(size);
        res.file_path = full_path;
    });
    
    return *this;
}

/**
 * @brief 加载 SSL 证书文件
 * 
 * 配置 TLS 上下文，支持 ALPN 协议协商（HTTP/2 和 HTTP/1.1）
 * 
 * @param crt_file 证书文件路径
 * @param key_file 私钥文件路径
 * @return App 引用，支持链式调用
 */
App& App::ssl_file(const std::string& crt_file, const std::string& key_file) {
    ssl_context_.set_options(
        asio::ssl::context::default_workarounds
        | asio::ssl::context::no_sslv2
        | asio::ssl::context::no_sslv3
    );
    
    ssl_context_.use_certificate_chain_file(crt_file);
    ssl_context_.use_private_key_file(key_file, asio::ssl::context::pem);
    
    // ALPN 协议列表：h2 优先，http/1.1 备选
    // ALPN 格式：每个协议由 "1字节长度 + 协议内容" 组成
    std::vector<unsigned char> alpn_protos;
    alpn_protos.push_back(2);  // "h2" 的长度
    alpn_protos.push_back('h');
    alpn_protos.push_back('2');
    alpn_protos.push_back(8);  // "http/1.1" 的长度
    alpn_protos.push_back('h');
    alpn_protos.push_back('t');
    alpn_protos.push_back('t');
    alpn_protos.push_back('p');
    alpn_protos.push_back('/');
    alpn_protos.push_back('1');
    alpn_protos.push_back('.');
    alpn_protos.push_back('1');
    
    SSL_CTX_set_alpn_protos(
        ssl_context_.native_handle(),
        alpn_protos.data(),
        alpn_protos.size()
    );

#ifdef ENABLE_HTTP2
    // 设置 ALPN 回调，获取协商结果
    SSL_CTX_set_alpn_select_cb(
        ssl_context_.native_handle(),
        [](SSL* ssl,
        const unsigned char** out, unsigned char* outlen,
        const unsigned char* in, unsigned int inlen,
            void* arg) -> int {
                for (unsigned int i = 0; i < inlen; ) {
                    unsigned char len = in[i];
                    if (i + 1 + len > inlen) break;
                    
                    std::string proto(reinterpret_cast<const char*>(&in[i+1]), len);
                    
                    if (proto == "h2") {
                        *out = &in[i+1];
                        *outlen = len;
                        SSL_set_app_data(ssl, (void*)"h2");
                        return SSL_TLSEXT_ERR_OK;
                    } else if (proto == "http/1.1") {
                        *out = &in[i+1];
                        *outlen = len;
                        SSL_set_app_data(ssl, (void*)"http/1.1");
                        return SSL_TLSEXT_ERR_OK;
                    }
                    
                    i += 1 + len;
                }
                return SSL_TLSEXT_ERR_NOACK;
            },
        nullptr
    );
    SPDLOG_INFO("[Config]   HTTP2已启用");
#else
    SPDLOG_INFO("[Config]   仅支持 HTTP/1.1 (HTTP/2 已在编译期禁用)");
#endif
    
    SPDLOG_INFO("[SSL]  证书加载成功（支持ALPN）");
    return *this;
}

/**
 * @brief 启动服务器
 * 
 * 执行流程：
 * 1. 初始化日志系统
 * 2. 创建并配置监听端点（0.0.0.0:port）
 * 3. 打开、绑定、监听 socket
 * 4. 启动工作线程池
 * 5. 开始异步接受连接
 * 6. 启动主事件循环
 */
void App::run() {
    Logger::init("asio_http2", "../logs");
    
    asio::error_code ec;
    asio::ip::address addr = asio::ip::make_address_v4("0.0.0.0");
    asio::ip::tcp::endpoint endpoint(addr, port_);
    
    acceptor_.open(endpoint.protocol(), ec);
    if (ec) {
        std::cerr << "open error: " << ec.message() << std::endl;
        return;
    }
    
    acceptor_.bind(endpoint, ec);
    if (ec) {
        std::cerr << "bind error: " << ec.message() << std::endl;
        return;
    }
    
    acceptor_.listen(asio::socket_base::max_listen_connections, ec);
    if (ec) {
        std::cerr << "listen error: " << ec.message() << std::endl;
        return;
    }
    
    SPDLOG_INFO("[主线程] 开始监听0.0.0.0:{}", port_);
    
    workPool_->init();
    do_accept();
    io.run();
    
    Logger::shutdown();
}

/**
 * @brief 异步接受客户端连接（私有方法）
 * 
 * 流程说明：
 * 1. 从工作线程池获取负载最轻的工作线程
 * 2. 创建新的 Session 对象
 * 3. 异步接受 TCP 连接
 * 4. 连接成功后，将会话交给工作线程处理
 * 5. 递归调用自身，继续接受下一个连接
 */
void App::do_accept() {
    asio::io_context& io_work = workPool_->get_work_thread();
    asio::io_context* io_work_ptr = &io_work;
    
    auto session = std::make_shared<Session>(io_work, ssl_context_, router_, middlewares_);
    SPDLOG_INFO("[主线程] session{} 已创建 ", session->get_session_id());
    
    acceptor_.async_accept(session->get_socket().lowest_layer(),
        [this, session, io_work_ptr](const asio::error_code& ec) {
            if (!ec) {
                try {
                    asio::error_code endpoint_ec;
                    auto remote_ep = (session->get_socket().lowest_layer().remote_endpoint(endpoint_ec));
                    if (!endpoint_ec) {
                        SPDLOG_INFO("[主线程] 客户端：{} 已连接", remote_ep.address().to_string());
                    }
                } catch (...) {
                    SPDLOG_ERROR("[主线程] 获取客户端IP失败");
                }
                
                // 设置会话结束时的回调，减少工作线程任务计数
                session->setClean([this, io_work_ptr]() {
                    workPool_->remove_task(io_work_ptr);
                });
                
                // 将会话投递到工作线程执行（通过 post 避免阻塞主线程）
                asio::post(*io_work_ptr, [io_work_ptr, session, this]() {
                    SPDLOG_INFO("[主线程] session{} 来执行该客户端的会话任务", session->get_session_id());
                    session->start();
                });
            } else {
                workPool_->remove_task(io_work_ptr);
                SPDLOG_ERROR("[主线程] 连接客户端失败");
            }
            // 继续接受下一个连接
            do_accept();
        }
    );
}

} // namespace crow
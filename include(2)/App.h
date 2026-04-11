#pragma once
#include"Session.h"
#include<memory.h>
#include<vector>
#include"Route.h"
#include<thread>
#include<atomic>
#include"WorkPool.h"
#include<fstream>
#include"Middleware.h"
#include"Blueprint.h"
#include <asio/ssl.hpp>
#include "config.h"

namespace crow
{
    class App {
    public:
        //在构造函数中初始化 ssl_context_ (指定 TLS v1.2 或 v1.3)
        App(int num = 5) :acceptor_(io),
            workPool_(std::make_unique<workPool>(num)),
            ssl_context_(asio::ssl::context::tlsv12_server) {}

      
        //注册端口
        App& port(uint32_t port) {
            port_ = port;
            return *this;
        }

        //注册get的路由
        App& add_get_route(const std::string& path,HandlerFunc func){
            router_.add_route(HttpMethod::GET, path, std::move(func));
            return *this;
        }
        //注册post路由
        App& add_post_route(const std::string& path,HandlerFunc func){
            router_.add_route(HttpMethod::POST, path, std::move(func));
            return *this;
        }

        //注册HEAD路由
        App& add_head_route(const std::string& path, HandlerFunc func) {
            router_.add_route(HttpMethod::HEAD, path, std::move(func));
            return *this;
        }

        //注册要使用的中间件
        template<typename T, typename... Args>
        App& use_middleware(Args... args) {
            middlewares_.push_back(std::make_shared<T>(std::forward<Args>(args)...));
            return *this;
        }

        //注册蓝图
        App& register_blueprint(const Blueprint& bp) {
            for (auto& r : bp.routes()) {
                //将蓝图中所有的路由拼接成一个完整路由
                // 例如："/api/user" + "/login" = "/api/user/login"
                std::string full_path = bp.get_prefix() + r.path;

                // 去除有可能的//
                size_t pos;
                while ((pos = full_path.find("//")) != std::string::npos) {
                    full_path.replace(pos, 2, "/");
                }
                //将拼接好的路由正式注册到Tire树中

                router_.add_route(r.method, full_path, r.func);
            }
            return *this;
        }

        // 🌟 暴露给用户的 WebSocket 路由接口
        WebSocketRule& ws_route(const std::string& path) {
            return router_.ws_route(path);
        }

        //注册静态文件夹，使得能够访问硬平平盘上的静态资源，同时根据访问的路径获取响应的类型
        // 例如：app.set_static_dir("/static", "./public");
        App& set_static_dir(const std::string& route_prefix, const std::string& local_dir) {
            
            //构建路由规则,route_path="/static/<path:filename>" ,解析来添加到路由规则
            std::string route_path = route_prefix + "/<path:filepath>";

            //local_dir是为了将绝对地址拼接到文件地址上面
            add_get_route(route_path, [local_dir](Request& req, Response& res) {
                //获得文件地址（此时是相对地址）
                std::string filepath = req.path_params["filepath"];
                
                // 【安全检查】：防止路径穿越攻击（比如黑客请求 /static/../../../etc/passwd）
                if (filepath.find("..") != std::string::npos) {
                    res.status = HttpStatus::BAD_REQUEST;
                    res.body = "Illegal Path!";
                    return;
                }

                //拼接本地真实文件路径
                std::string full_path = local_dir + "/" + filepath;

                //打开文件，二进制模式读取,使用ate模式，瞬间拿到文件大小
                std::ifstream ifs(full_path, std::ios::binary|std::ios::ate);
                if (!ifs) {
                    //打开失败的情况
                    res.status = HttpStatus::NOT_FOUND;
                    res.body = "404 NOT FOUND";
                    return;
                }

                // //将文件中的数据读取到响应体中
                // std::ostringstream oss;
                // oss << ifs.rdbuf();
                // res.body = oss.str();

                //拿到文件的大小
                std::size_t size = ifs.tellg();
                ifs.close();//不直接读取资源了，让session异步慢慢去读

                //自动配置正确的响应头
                res.headers["Content-Type"] = get_mime_type(full_path);
                res.headers["Content-Length"] = std::to_string(size);

                //将大文件标识上去,接下来交给session
                res.file_path = full_path;
                }
            );
            return *this;
        }

        //提供记载证书的接口
       App& ssl_file(const std::string& crt_file, const std::string& key_file) {
            ssl_context_.set_options(
                asio::ssl::context::default_workarounds
                | asio::ssl::context::no_sslv2
                | asio::ssl::context::no_sslv3
            );
            
            // 加载证书和私钥
            ssl_context_.use_certificate_chain_file(crt_file);
            ssl_context_.use_private_key_file(key_file, asio::ssl::context::pem);
            //ALPN 是 Application-Layer Protocol Negotiation（应用层协议协商）的缩写。
            // 🌟 新增：设置 ALPN 协议列表 (h2 优先，http/1.1 备选)
            //简单说，它是 TLS 握手过程中的一个 “小插曲”，让客户端和服务器在建立加密连接的同时，
            //就商量好 “接下来用什么协议说话”（比如是 HTTP / 1.1 还是 HTTP / 2）。

            //ALPN 的协议列表格式非常严格：每个协议由 “1 字节长度 + 协议内容” 组成，然后首尾相接。
            std::vector<unsigned char> alpn_protos;
            // "h2" 的 ALPN 标识符长度 + 内容
            alpn_protos.push_back(2);  // 长度
            alpn_protos.push_back('h');
            alpn_protos.push_back('2');
            // "http/1.1" 的 ALPN 标识符
            alpn_protos.push_back(8);  // 长度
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
            // 🌟 新增：设置 ALPN 回调，获取协商结果
            SSL_CTX_set_alpn_select_cb(
                ssl_context_.native_handle(),
                [](SSL* ssl,
                const unsigned char** out, unsigned char* outlen,
                const unsigned char* in, unsigned int inlen,
                    void* arg) -> int {
                        /*
                            // 这里的 arg 就是你传入的自定义数据（比如你的 alpn_protos 数据）
                              因为这里已经写死了，只能是h2或则http1.1,如果我们在外面定义了一个协议，
                              就需要将最后的nullptr转化为我们要传入的协议，也就是alpn_protos.data()
                            // in 是客户端发来的 ALPN 列表
                            // 我们要从 in 里选一个我们也支持的，通过 out 和 outlen 返回
                        */
                        // 默认选择第一个匹配的协议
                    for (unsigned int i = 0; i < inlen; ) {
                        unsigned char len = in[i];
                        if (i + 1 + len > inlen) break;
                        
                        std::string proto(reinterpret_cast<const char*>(&in[i+1]), len);
                        
                        // 优先选择 h2
                        if (proto == "h2") {
                            *out = &in[i+1];
                            *outlen = len;
                            // 将协商结果保存到 SSL 应用数据中
                            SSL_set_app_data(ssl, (void*)"h2");
                            return SSL_TLSEXT_ERR_OK;
                        }
                        // 备选 http/1.1
                        else if (proto == "http/1.1") {
                            *out = &in[i+1];
                            *outlen = len;
                            SSL_set_app_data(ssl, (void*)"http/1.1");
                            return SSL_TLSEXT_ERR_OK;
                        }
                        
                        i += 1 + len;
                    }
                    // 没有匹配的协议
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


        //启动服务器
       void run() {
            // 初始化日志系统（优先使用环境变量LOG_LEVEL）
            Logger::init("asio_http2", "./logs");
    
           
           asio::error_code ec;
            //配置ip
            asio::ip::address addr = asio::ip::make_address_v4("0.0.0.0");
            //配置端口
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

            // 原有启动代码...
            SPDLOG_INFO("[主线程] 开始监听0.0.0.0:{}", port_);

            //启动工作线程
            workPool_->init();

            do_accept();

            io.run();

            // 程序退出前
            Logger::shutdown();
        }

    private:
        asio::io_context io;  //全局io_context对象
        asio::ip::tcp::acceptor acceptor_; //异步监听对象
        uint16_t port_; //端口号
        Route router_; //路由对象，管理路由规则

        std::unique_ptr<workPool> workPool_;//工作线程池对象

        std::vector<std::shared_ptr<IMiddleware>> middlewares_;  //增加中间件

        asio::ssl::context ssl_context_; //增加管理SSL的上下文


        void do_accept() {
            //获得工作线程的io_context
            asio::io_context& io_work = workPool_->get_work_thread();
            asio::io_context* io_work_ptr = &io_work;
            //定义连接socket,并加入工作线程的事件循环,(带ssl的socket)
            auto sock = std::make_shared<ssl_socket>(io_work, ssl_context_);
            //接受socket时，放到底层的TCP socket中sock->lowest_layer()
            acceptor_.async_accept(sock->lowest_layer(),
                [this,sock,io_work_ptr](const asio::error_code& ec) {
                    if (!ec) {
                        try {
                            asio::error_code endpoint_ec;
                            auto remote_ep = (sock->lowest_layer()).remote_endpoint(endpoint_ec);
                            if (!endpoint_ec) {
                                SPDLOG_INFO("[主线程] 客户端：{} 已连接", remote_ep.address().to_string());
                            }
                        } catch (...) {
                            SPDLOG_ERROR("[主线程] 获取客户端IP失败");
                        }
                        //构造会话
                        auto session = std::make_shared<Session>(std::move(*sock), router_, middlewares_);
                        SPDLOG_DEBUG("[主线程] session{} 已创建 ", session->get_session_id());
                        //当会话结束时执行的回调函数
                        session->setClean([this, io_work_ptr]() {
                            workPool_->remove_task(io_work_ptr); //将工作线程中的任务-1
                            }
                        );
                        //将会话交给某一个事件循环（工作线程）
                        asio::post(*io_work_ptr, [io_work_ptr, session, this]() {
                            SPDLOG_INFO("[主线程] session{} 来执行该客户端的会话任务", session->get_session_id());
                            //start里面是异步操作，所以主的连接线程不会卡在start上
                            //这个函数会利马返回，然后去继续do_accept，执行下一个连接
                            session->start();
                            }
                        );
                    } else {
                        workPool_->remove_task(io_work_ptr);
                        SPDLOG_ERROR("[主线程] 连接客户端失败");
                    }
                    do_accept();
                }
            );
        }
};

}
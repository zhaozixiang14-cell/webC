/**
 * @file App.h
 * @brief 应用程序主类
 * 
 * 该文件定义了服务器应用的核心类，负责管理 HTTP 服务器的完整生命周期，
 * 包括端口绑定、路由注册、中间件管理、SSL 配置和请求处理。
 */

#pragma once
#include "Session.h"
#include <memory.h>
#include <vector>
#include "Route.h"
#include <thread>
#include <atomic>
#include "WorkPool.h"
#include <fstream>
#include "Middleware.h"
#include "Blueprint.h"
#include <asio/ssl.hpp>

namespace crow
{
    /**
     * @brief 应用程序主类
     * 
     * 负责管理 HTTP 服务器的核心功能，包括：
     * - 端口绑定和连接监听
     * - 路由注册和匹配
     * - 中间件链管理
     * - SSL/TLS 配置
     * - 工作线程池管理
     */
    class App {
    public:
        /**
         * @brief 构造函数
         * 
         * 初始化 SSL 上下文和工作线程池。
         * @param num 工作线程数（默认 5）
         */
        App(int num = 5);

        /**
         * @brief 设置监听端口
         * @param port 端口号
         * @return 返回自身引用，支持链式调用
         */
        App& port(uint32_t port);

        /**
         * @brief 注册 GET 路由
         * @param path 路由路径
         * @param func 请求处理器函数
         * @return 返回自身引用，支持链式调用
         */
        App& add_get_route(const std::string& path, HandlerFunc func);
        
        /**
         * @brief 注册 POST 路由
         * @param path 路由路径
         * @param func 请求处理器函数
         * @return 返回自身引用，支持链式调用
         */
        App& add_post_route(const std::string& path, HandlerFunc func);

        /**
         * @brief 注册 HEAD 路由
         * @param path 路由路径
         * @param func 请求处理器函数
         * @return 返回自身引用，支持链式调用
         */
        App& add_head_route(const std::string& path, HandlerFunc func);

        /**
         * @brief 注册中间件
         * 
         * 模板方法，支持任意中间件类型和构造参数。
         * @tparam T 中间件类型
         * @tparam Args 构造参数类型
         * @param args 构造参数
         * @return 返回自身引用，支持链式调用
         */
        template<typename T, typename... Args>
        App& use_middleware(Args... args) {
            middlewares_.push_back(std::make_shared<T>(std::forward<Args>(args)...));
            return *this;
        }

        /**
         * @brief 注册蓝图
         * 
         * 将蓝图中定义的路由批量注册到应用中。
         * @param bp 蓝图对象
         * @return 返回自身引用，支持链式调用
         */
        App& register_blueprint(const Blueprint& bp);

        /**
         * @brief 注册 WebSocket 路由
         * @param path WebSocket 路由路径
         * @return WebSocketRule 引用，用于配置回调函数
         */
        WebSocketRule& ws_route(const std::string& path);

        /**
         * @brief 设置静态文件目录
         * 
         * 将指定路径映射到本地目录，用于提供静态文件服务。
         * @param route_prefix URL 路径前缀
         * @param local_dir 本地文件目录
         * @return 返回自身引用，支持链式调用
         */
        App& set_static_dir(const std::string& route_prefix, const std::string& local_dir);

        /**
         * @brief 配置 SSL 证书文件
         * 
         * 加载 HTTPS 所需的证书和密钥文件。
         * @param crt_file 证书文件路径
         * @param key_file 私钥文件路径
         * @return 返回自身引用，支持链式调用
         */
        App& ssl_file(const std::string& crt_file, const std::string& key_file);

        /**
         * @brief 启动服务器
         * 
         * 开始监听端口并处理客户端连接，阻塞直到服务器停止。
         */
        void run();

    private:
        asio::io_context io;                     ///< ASIO IO 上下文
        asio::ip::tcp::acceptor acceptor_;       ///< TCP 连接接收器
        uint16_t port_;                          ///< 监听端口
        Route router_;                           ///< 路由管理器

        std::unique_ptr<workPool> workPool_;     ///< 工作线程池

        std::vector<std::shared_ptr<IMiddleware>> middlewares_;  ///< 中间件列表

        asio::ssl::context ssl_context_;         ///< SSL/TLS 上下文

        /**
         * @brief 异步接受客户端连接
         * 
         * 循环接受新连接，创建 Session 对象处理客户端请求。
         */
        void do_accept();
    };

}
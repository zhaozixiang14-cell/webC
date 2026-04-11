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

namespace crow
{
    class App {
    public:
        //在构造函数中初始化 ssl_context_
        App(int num = 5);

        //注册端口
        App& port(uint32_t port);

        //注册get的路由
        App& add_get_route(const std::string& path, HandlerFunc func);
        
        //注册post路由
        App& add_post_route(const std::string& path, HandlerFunc func);

        //注册HEAD路由
        App& add_head_route(const std::string& path, HandlerFunc func);

        //注册要使用的中间件
        template<typename T, typename... Args>
        App& use_middleware(Args... args) {
            middlewares_.push_back(std::make_shared<T>(std::forward<Args>(args)...));
            return *this;
        }

        //注册蓝图
        App& register_blueprint(const Blueprint& bp);

        // WebSocket 路由接口
        WebSocketRule& ws_route(const std::string& path);

        //注册静态文件夹
        App& set_static_dir(const std::string& route_prefix, const std::string& local_dir);

        //提供加载证书的接口
        App& ssl_file(const std::string& crt_file, const std::string& key_file);

        //启动服务器
        void run();

    private:
        asio::io_context io;
        asio::ip::tcp::acceptor acceptor_;
        uint16_t port_;
        Route router_;

        std::unique_ptr<workPool> workPool_;

        std::vector<std::shared_ptr<IMiddleware>> middlewares_;

        asio::ssl::context ssl_context_;

        void do_accept();
    };

}

/**
 * @file Session.h
 * @brief 客户端会话管理类
 * 
 * 该文件定义了客户端连接会话的核心类，负责管理单个客户端与服务器之间的完整通信生命周期，
 * 包括连接处理、协议检测、请求分发和资源清理。
 */

#pragma once
#include <asio.hpp>
#include "Route.h"
#include "Middleware.h"
#include <asio/ssl.hpp>
#include <memory>
#include <string>
#include <functional>
#include "ProtocolHandler.h"

#define SESSION_CLASS_DEFINED
#include "LogMacros.h"

namespace crow
{
    /**
     * @brief SSL socket 类型别名
     * 
     * 基于 ASIO 的 SSL/TLS 加密流封装的 TCP socket。
     */
    using ssl_socket = asio::ssl::stream<asio::ip::tcp::socket>;

    /**
     * @brief 客户端会话类
     * 
     * 管理单个客户端连接的完整生命周期，负责：
     * - SSL/TLS 握手
     * - 协议检测（HTTP/1.1 或 HTTP/2）
     * - 请求分发到对应协议处理器
     * - 会话标识和日志记录
     * 
     * 使用 std::enable_shared_from_this 确保异步操作期间对象不会被析构。
     */
    class Session : public std::enable_shared_from_this<Session> {
    public:
        /**
         * @brief 构造函数
         * 
         * 创建会话对象，初始化 socket、路由引用和中间件列表。
         * @param io ASIO IO 上下文引用
         * @param ssl_ctx SSL/TLS 上下文引用
         * @param route 路由管理器引用
         * @param middlewares 中间件列表
         */
        Session(asio::io_context& io, asio::ssl::context& ssl_ctx, Route& route, 
                std::vector<std::shared_ptr<IMiddleware>> middlewares);

        /**
         * @brief 获取底层 SSL socket
         * 
         * 用于协议处理器进行异步读写操作。
         * @return SSL socket 引用
         */
        ssl_socket& get_socket();

        /**
         * @brief 更新客户端 IP 地址
         * @param ip 客户端 IP 地址字符串
         */
        void update_client_ip(const std::string& ip);

        // 禁用拷贝构造和拷贝赋值
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        // 默认移动构造和移动赋值
        Session(Session&&) = default;
        Session& operator=(Session&&) = default;

        /**
         * @brief 获取会话唯一标识
         * @return 会话 ID
         */
        uint64_t get_session_id() const;

        /**
         * @brief 获取客户端 IP 地址
         * @return 客户端 IP 字符串
         */
        const std::string& get_client_ip() const;

        /**
         * @brief 获取追踪 ID
         * 
         * 用于分布式追踪，标识单个请求的完整链路。
         * @return 追踪 ID 字符串
         */
        const std::string& get_trace_id() const;

        /**
         * @brief 记录 trace 级别日志
         * @param msg 日志消息
         * @param stream_id HTTP/2 stream ID（默认 0，表示连接级别）
         */
        void log_trace(const std::string& msg, uint32_t stream_id = 0);

        /**
         * @brief 记录 debug 级别日志
         * @param msg 日志消息
         * @param stream_id HTTP/2 stream ID（默认 0）
         */
        void log_debug(const std::string& msg, uint32_t stream_id = 0);

        /**
         * @brief 记录 error 级别日志
         * @param msg 日志消息
         * @param stream_id HTTP/2 stream ID（默认 0）
         */
        void log_error(const std::string& msg, uint32_t stream_id = 0);

        /**
         * @brief 启动会话
         * 
         * 执行 SSL 握手并检测协议类型，然后启动对应的协议处理器。
         */
        void start();

        /**
         * @brief 发送 WebSocket 消息
         * @param message 消息内容
         */
        void send_ws_string(const std::string& message);

        /**
         * @brief 设置资源清理回调
         * 
         * 在会话结束时调用，用于清理关联资源。
         * @param fun 清理函数
         */
        void setClean(std::function<void()> fun);

        /**
         * @brief 切换协议处理器
         * 
         * 用于在运行时切换协议，例如从 HTTP/1.1 升级到 WebSocket。
         * @param handler 新的协议处理器
         */
        void set_protocol_handler(std::unique_ptr<ProtocolHandler> handler);

        /**
         * @brief 获取路由管理器引用
         * @return 路由管理器引用
         */
        Route& get_router();

        /**
         * @brief 获取中间件列表
         * @return 中间件列表引用
         */
        std::vector<std::shared_ptr<IMiddleware>>& get_middlewares();

        /**
         * @brief 析构函数
         * 
         * 清理协议处理器和其他资源。
         */
        ~Session();

    private:
        ssl_socket socket_;                                      ///< SSL 加密 socket
        Route& router_;                                          ///< 路由管理器引用
        std::vector<std::shared_ptr<IMiddleware>> middlewares_;  ///< 中间件列表
        
        std::function<void()> clean_;                            ///< 资源清理回调
        std::unique_ptr<ProtocolHandler> protocol_handler_;      ///< 协议处理器
        
        uint64_t session_id_;                                    ///< 会话唯一标识
        std::string client_ip_;                                  ///< 客户端 IP 地址
        std::string trace_id_;                                   ///< 追踪 ID
        
        /**
         * @brief 检测协议类型并启动处理
         * 
         * 通过 SSL/TLS 握手后的 ALPN 协议协商结果，确定使用 HTTP/1.1 还是 HTTP/2，
         * 并创建对应的协议处理器。
         */
        void detect_protocol_and_start();
    };

    /**
     * @brief 从会话指针获取会话 ID
     * 
     * 安全地从可能为空的会话指针中提取会话 ID。
     * @param session 会话共享指针
     * @return 会话 ID（空指针返回 0）
     */
    inline uint64_t get_session_id_from_ptr(const std::shared_ptr<Session>& session) {
        return session ? session->get_session_id() : 0;
    }
}
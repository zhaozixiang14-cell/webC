/**
 * @file WebSocketHandler.h
 * @brief WebSocket 协议处理器
 * 
 * 该文件定义了 WebSocket 协议的处理器类，负责 WebSocket 握手、消息帧解析、
 * 消息发送和连接管理。实现了 RFC 6455 规范的核心功能。
 */

#pragma once
#include "../ProtocolHandler.h"
#include "../util.h"
#include <asio/ssl.hpp>
#include <deque>
#include <mutex>

namespace crow {

class Session;

namespace websocket {

/**
 * @brief WebSocket 协议处理器类
 * 
 * 实现 WebSocket 协议的完整处理流程，包括：
 * - HTTP 升级握手（101 Switching Protocols）
 * - 帧解析（文本帧、二进制帧、关闭帧等）
 * - 消息发送和队列管理
 * - 连接状态管理
 */
class WebSocketHandler : public ProtocolHandler {
public:
    /**
     * @brief 构造函数
     * @param session 会话对象指针
     * @param router 路由管理器引用
     * @param middlewares 中间件列表
     */
    WebSocketHandler(std::shared_ptr<Session> session, Route& router, 
                     std::vector<std::shared_ptr<IMiddleware>> middlewares);
    
    /**
     * @brief 启动协议处理
     * 
     * 开始异步读取 WebSocket 帧头部。
     */
    void start() override;

    /**
     * @brief 处理 HTTP 请求
     * 
     * 处理 WebSocket 升级请求，验证必要的头部并构建升级响应。
     * @param req HTTP 请求对象
     * @param res HTTP 响应对象
     */
    void handle_request(Request& req, Response& res) override;

    /**
     * @brief 发送 HTTP 响应
     * 
     * 发送 WebSocket 升级响应（101 Switching Protocols）。
     * @param res HTTP 响应对象
     */
    void send_response(Response& res) override;

    /**
     * @brief 关闭连接
     * 
     * 发送关闭帧并关闭底层 socket。
     */
    void close() override;
    
    /**
     * @brief 检查是否支持 WebSocket
     * @return 返回 true（WebSocket 处理器支持 WebSocket）
     */
    bool supports_websocket() const override { return true; }

    /**
     * @brief 发送 WebSocket 消息
     * 
     * 将消息加入发送队列，线程安全。
     * @param message 消息内容
     */
    void send_ws_message(const std::string& message) override;

    /**
     * @brief 设置 WebSocket 路由规则
     * @param rule 路由规则指针
     */
    void set_ws_rule(WebSocketRule* rule) { ws_rule_ = rule; }

private:
    /**
     * @brief 异步读取 WebSocket 帧头部
     * 
     * 读取 2 字节的帧头部，解析 opcode 和 payload 长度。
     */
    void do_read_header();

    /**
     * @brief 异步读取帧负载
     * 
     * 根据帧头部解析的长度读取完整的负载数据。
     * @param length 负载长度
     */
    void do_read_payload(size_t length);

    /**
     * @brief 处理发送队列中的下一条消息
     * 
     * 异步发送队列中的消息帧。
     */
    void do_write_next();

    /**
     * @brief 处理关闭帧
     * 
     * 收到关闭帧后清理资源并关闭连接。
     */
    void handle_close();
    
    std::shared_ptr<Session> session_;                        ///< 会话对象
    Route& router_;                                           ///< 路由管理器
    std::vector<std::shared_ptr<IMiddleware>> middlewares_;   ///< 中间件列表
    
    char ws_header_[2];                                       ///< WebSocket 帧头部缓冲区
    std::string ws_payload_;                                  ///< 当前帧的负载数据
    WebSocketRule* ws_rule_ = nullptr;                        ///< WebSocket 路由规则
    std::vector<std::string> ws_write_queue_;                 ///< 消息发送队列
    bool ws_is_closed_ = false;                               ///< 连接是否已关闭
    std::mutex ws_write_mutex_;                               ///< 写队列互斥锁
};

} // namespace websocket
} // namespace crow
/**
 * @file ProtocolHandler.h
 * @brief 协议处理器接口和工厂类
 * 
 * 该文件定义了协议处理的抽象接口和协议类型枚举，以及用于创建具体协议处理器的工厂类。
 * 通过此接口实现协议无关的请求处理，支持 HTTP/1、HTTP/2 和 WebSocket 协议。
 */

#pragma once
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include "Route.h"
#include "Middleware.h"

namespace crow {

class Session;
class Request;
class Response;

/**
 * @brief 协议处理器接口
 * 
 * 定义了协议处理的通用接口，所有具体协议处理器（HTTP/1、HTTP/2、WebSocket）
 * 都必须实现此接口。通过多态实现协议无关的请求处理。
 */
class ProtocolHandler {
public:
    /**
     * @brief 虚析构函数
     * 
     * 确保派生类的析构函数被正确调用。
     */
    virtual ~ProtocolHandler() = default;
    
    /**
     * @brief 启动协议处理
     * 
     * 开始监听和处理客户端请求，具体实现由各协议处理器决定。
     */
    virtual void start() = 0;

    /**
     * @brief 处理 HTTP 请求
     * 
     * 根据请求内容进行路由匹配和业务处理。
     * @param req HTTP 请求对象
     * @param res HTTP 响应对象（输出参数）
     */
    virtual void handle_request(Request& req, Response& res) = 0;

    /**
     * @brief 发送 HTTP 响应
     * 
     * 将构建好的响应发送给客户端。
     * @param res HTTP 响应对象
     */
    virtual void send_response(Response& res) = 0;

    /**
     * @brief 关闭连接
     * 
     * 释放资源并关闭客户端连接。
     */
    virtual void close() = 0;
    
    /**
     * @brief 检查是否支持 WebSocket
     * 
     * 默认返回 false，WebSocket 处理器应重写此方法返回 true。
     * @return 支持返回 true，否则返回 false
     */
    virtual bool supports_websocket() const { return false; }

    /**
     * @brief 发送 WebSocket 消息
     * 
     * 默认空实现，WebSocket 处理器应重写此方法。
     * @param message 消息内容
     */
    virtual void send_ws_message(const std::string& message) {}
};

/**
 * @brief 协议类型枚举
 * 
 * 定义支持的协议类型，用于协议检测和处理器创建。
 */
enum class ProtocolType {
    HTTP_1_0,    ///< HTTP/1.0 协议
    HTTP_1_1,    ///< HTTP/1.1 协议
    HTTP_2_0,    ///< HTTP/2.0 协议
    WEBSOCKET    ///< WebSocket 协议
};

/**
 * @brief 协议处理器工厂类
 * 
 * 根据协议类型创建对应的协议处理器实例，实现工厂模式。
 */
class ProtocolHandlerFactory {
public:
    /**
     * @brief 创建协议处理器
     * 
     * 根据指定的协议类型创建对应的处理器实例。
     * @param type 协议类型
     * @param session 会话对象指针
     * @param router 路由管理器引用
     * @param middlewares 中间件列表
     * @return 协议处理器唯一指针
     */
    static std::unique_ptr<ProtocolHandler> create_handler(
        ProtocolType type,
        std::shared_ptr<Session> session,
        Route& router,
        std::vector<std::shared_ptr<IMiddleware>> middlewares
    );
};

} // namespace crow
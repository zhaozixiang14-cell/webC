/**
 * @file Http1Handler.h
 * @brief HTTP/1.x 协议处理器
 * 
 * 该文件定义了 HTTP/1.1 协议的处理器类，负责解析 HTTP/1.x 请求、
 * 路由匹配、调用中间件和发送响应。支持持久连接（keep-alive）和静态文件服务。
 */

#pragma once
#include "../ProtocolHandler.h"
#include "../Parse.h"
#include <asio/ssl.hpp>
#include <fstream>
#include <memory>

namespace crow {

class Session;

namespace http1 {

/**
 * @brief HTTP/1.x 协议处理器类
 * 
 * 实现 HTTP/1.1 协议的完整处理流程，包括：
 * - 请求解析（支持分块传输）
 * - 路由匹配
 * - 中间件链执行
 * - 响应构建和发送
 * - 静态文件传输
 */
class Http1Handler : public ProtocolHandler {
public:
    /**
     * @brief 构造函数
     * @param session 会话对象指针
     * @param router 路由管理器引用
     * @param middlewares 中间件列表
     */
    Http1Handler(std::shared_ptr<Session> session, Route& router, 
                 std::vector<std::shared_ptr<IMiddleware>> middlewares);
    
    /**
     * @brief 启动协议处理
     * 
     * 开始异步读取客户端请求数据。
     */
    void start() override;

    /**
     * @brief 处理 HTTP 请求
     * 
     * 执行中间件链、路由匹配和业务处理。
     * @param req HTTP 请求对象
     * @param res HTTP 响应对象
     */
    void handle_request(Request& req, Response& res) override;

    /**
     * @brief 发送 HTTP 响应
     * 
     * 支持普通响应和文件响应两种模式。
     * @param res HTTP 响应对象
     */
    void send_response(Response& res) override;

    /**
     * @brief 关闭连接
     * 
     * 关闭底层 socket 并释放资源。
     */
    void close() override;

private:
    /**
     * @brief 异步读取请求数据
     * 
     * 从 socket 读取数据到缓冲区，触发请求解析。
     */
    void do_read();

    /**
     * @brief 异步发送响应
     * @param req 请求对象（用于日志记录）
     * @param res 响应对象
     */
    void do_write(Request& req, Response& res);

    /**
     * @brief 异步发送文件数据
     * 
     * 分块读取文件并发送，支持大文件传输。
     * @param keep_alive 是否保持连接
     */
    void do_write_file(bool keep_alive);

    /**
     * @brief 解析并处理请求
     * 
     * 解析 HTTP 请求行和头部，完成请求后调用 handle_request。
     */
    void parse_and_handle();
    
    std::shared_ptr<Session> session_;                        ///< 会话对象
    Route& router_;                                           ///< 路由管理器
    std::vector<std::shared_ptr<IMiddleware>> middlewares_;   ///< 中间件列表
    
    enum { max_buffer_length = 4096 };                        ///< 读取缓冲区大小
    char buffer_[max_buffer_length] = { 0 };                  ///< 读取缓冲区
    std::string read_buffer_;                                 ///< 累积的请求数据
    
    std::shared_ptr<std::ifstream> ifs_;                      ///< 文件输入流（用于静态文件服务）
    char file_buffer_[32768];                                 ///< 文件读取缓冲区
};

} // namespace http1
} // namespace crow
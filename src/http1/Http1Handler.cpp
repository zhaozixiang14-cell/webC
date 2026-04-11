#include "../../include/http1/Http1Handler.h"
#include "../../include/Session.h"
#include "../../include/Request.h"
#include "../../include/Response.h"
#include "../../include/util.h"
#include "../../include/websocket/WebSocketHandler.h"
#include <sstream>

namespace crow {
namespace http1 {

Http1Handler::Http1Handler(std::shared_ptr<Session> session, Route& router,
                           std::vector<std::shared_ptr<IMiddleware>> middlewares)
    : session_(session), router_(router), middlewares_(std::move(middlewares)) {}

void Http1Handler::start() {
    do_read();
}

void Http1Handler::do_read() {
    session_->get_socket().async_read_some(asio::buffer(buffer_, max_buffer_length),
        [this, self = session_](const asio::error_code& ec, size_t bytes_transferred) {
            if (!ec) {
                read_buffer_.append(buffer_, bytes_transferred);
                parse_and_handle();
            } else {
                close();
            }
        });
}

// 解析请求并处理（支持粘包处理）
void Http1Handler::parse_and_handle() {
    // 循环处理缓冲区中的所有请求（处理粘包）
    while (!read_buffer_.empty()) {
        // 1. 查找请求头结束位置
        size_t header_end = read_buffer_.find("\r\n\r\n");
        if (header_end == std::string::npos) {
            // 请求头不完整，继续读取
            do_read();
            return;
        }

        // 2. 解析请求头
        std::string header_data = read_buffer_.substr(0, header_end);
        Request req;
        
        if (!parse_request_header(header_data, req)) {
            Response res;
            res.status = HttpStatus::BAD_REQUEST;
            res.body = "Bad Request";
            send_response(res);
            return;
        }

        // 3. 计算请求体长度
        size_t content_length = 0;
        auto it = req.headers.find("content-length");
        if (it != req.headers.end()) {
            try {
                content_length = std::stoull(it->second);
            } catch (...) {
                Response res;
                res.status = HttpStatus::BAD_REQUEST;
                res.body = "Invalid Content-Length";
                send_response(res);
                return;
            }
        }

        // 4. 检查请求体是否完整（从 \r\n\r\n 之后开始计算）
        size_t total_request_size = header_end + 4 + content_length;
        if (read_buffer_.size() < total_request_size) {
            // 请求体不完整，继续读取
            do_read();
            return;
        }

        // 5. 提取请求体并解析
        std::string body_data = read_buffer_.substr(header_end + 4, content_length);
        parse_request_body(req, body_data);

        // 6. 从缓冲区移除已处理的请求（防止粘包）
        read_buffer_ = read_buffer_.substr(total_request_size);

        // 7. 处理当前请求
        Response res;
        handle_request(req, res);
        
        // 注意：handle_request 会调用 send_response，send_response 完成后会根据 keep_alive 决定是否继续
        // 如果是短连接，send_response 后会关闭连接，不会回到这里
        // 如果是长连接，send_response 完成后会调用 start() -> do_read() -> parse_and_handle()
        // 所以这里不需要递归调用，直接返回让 send_response 处理
        return;
    }
    
    // 缓冲区为空，继续读取
    do_read();
}

// 处理请求，根据路由匹配处理函数
// 调用中间件的 before_handle 和 after_handle 方法
// 发送响应
void Http1Handler::handle_request(Request& req, Response& res) {
    // ==============================================
    // 🌟 WebSocket 协议升级检测
    // ==============================================
    auto upgrade_it = req.headers.find("upgrade");
    if (upgrade_it != req.headers.end() && isequal(upgrade_it->second, "websocket")) {
        // 查找 WebSocket 路由
        WebSocketRule* ws_rule = router_.match_ws(req.path);
        if (ws_rule) {
            auto key_it = req.headers.find("sec-websocket-key");
            if (key_it != req.headers.end()) {
                // 计算 Accept 密钥
                std::string accept_key = ws_util::calculate_accept_key(key_it->second);
                
                // 设置 101 响应
                res.status = HttpStatus::SWITCHING_PROTOCOLS;
                res.headers["Upgrade"] = "websocket";
                res.headers["Connection"] = "Upgrade";
                res.headers["Sec-WebSocket-Accept"] = accept_key;
                
                // 发送响应并切换到 WebSocket 协议
                std::string response = res.to_string();
                asio::async_write(session_->get_socket(), asio::buffer(response),
                    [this, self = session_, ws_rule](const asio::error_code& ec, size_t) {
                        if (!ec) {
                            // 创建 WebSocketHandler 并启动
                            auto ws_handler = std::make_unique<websocket::WebSocketHandler>(
                                session_, session_->get_router(), session_->get_middlewares());
                            ws_handler->set_ws_rule(ws_rule);
                            session_->set_protocol_handler(std::move(ws_handler));
                        }
                    });
                return;
            }
        }
    }
    
    // ==============================================
    // 处理普通 HTTP 请求
    // ==============================================
    for (auto& mw : middlewares_) {
        mw->before_handle(req, res);
    }

    auto handler = router_.match(req);
    if (handler) {
        handler(req, res);
    } else {
        res.status = HttpStatus::NOT_FOUND;
        res.body = "404 Not Found";
    }

    for (auto it = middlewares_.rbegin(); it != middlewares_.rend(); ++it) {
        (*it)->after_handle(req, res);
    }

    send_response(res);
}

// 发送响应
// 支持文件响应和字符串响应
void Http1Handler::send_response(Response& res) {
    if (!res.file_path.empty()) {
        std::ifstream ifs(res.file_path, std::ios::binary);
        if (ifs) {
            ifs.seekg(0, std::ios::end);
            size_t size = ifs.tellg();
            ifs.seekg(0, std::ios::beg);
            
            res.headers["Content-Length"] = std::to_string(size);
            res.headers["Content-Type"] = get_mime_type(res.file_path);
            
            std::string response = res.to_string();
            asio::async_write(session_->get_socket(), asio::buffer(response),
                [this, self = session_, file_path = res.file_path](const asio::error_code& ec, size_t) {
                    if (!ec) {
                        ifs_ = std::make_shared<std::ifstream>(file_path, std::ios::binary);
                        do_write_file(false);
                    }
                });
        } else {
            res.status = HttpStatus::INTERNAL_SERVER_ERROR;
            res.body = "Internal Server Error";
            do_write(res);
        }
    } else {
        do_write(res);
    }
}

void Http1Handler::do_write(Response& res) {
    std::string response = res.to_string();
    
    // 检查是否需要保持连接
    bool keep_alive = false;
    auto conn_it = res.headers.find("Connection");
    if (conn_it != res.headers.end()) {
        keep_alive = (conn_it->second == "keep-alive");
    }
    
    asio::async_write(session_->get_socket(), asio::buffer(response),
        [this, self = session_, keep_alive](const asio::error_code& ec, size_t) {
            if (!ec) {
                if (keep_alive) {
                    // 长连接：继续处理缓冲区中的请求（如果有）或等待新请求
                    parse_and_handle();
                } else {
                    close();
                }
            } else {
                close();
            }
        });
}

void Http1Handler::do_write_file(bool keep_alive) {
    //private: char file_buffer_[32768] 大小固定，用于读取文件内容
    // 每次读取32768字节，直到文件结束
    ifs_->read(file_buffer_, sizeof(file_buffer_));
    size_t bytes_read = ifs_->gcount();
    
    asio::async_write(session_->get_socket(), asio::buffer(file_buffer_, bytes_read),
        [this, self = session_, keep_alive](const asio::error_code& ec, size_t) {
            if (!ec && !ifs_->eof()) {
                do_write_file(keep_alive);
            } else {
                ifs_.reset();
                if (keep_alive) {
                    start();
                } else {
                    close();
                }
            }
        });
}

void Http1Handler::close() {
    try {
        asio::error_code ec;
        session_->get_socket().lowest_layer().close(ec);
    } catch (...) {}
}

} // namespace http1
} // namespace crow
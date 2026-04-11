#include "../include/Session.h"
#include "../include/ProtocolHandler.h"
#include "../include/http1/Http1Handler.h"
#include <spdlog/spdlog.h>
#include <random>
#include <sstream>

namespace crow {

static std::atomic<uint64_t> session_id_counter{0};

Session::Session(asio::io_context& io, asio::ssl::context& ssl_ctx, Route& router,
                 std::vector<std::shared_ptr<IMiddleware>> middlewares)
    : socket_(io, ssl_ctx), router_(router), middlewares_(std::move(middlewares)),
      session_id_(++session_id_counter) {
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 15);
    std::stringstream ss;
    for (int i = 0; i < 16; ++i) {
        ss << std::hex << dis(gen);
    }
    trace_id_ = ss.str();
}

ssl_socket& Session::get_socket() {
    return socket_;
}

void Session::update_client_ip(const std::string& ip) {
    client_ip_ = ip;
}

uint64_t Session::get_session_id() const {
    return session_id_;
}

const std::string& Session::get_client_ip() const {
    return client_ip_;
}

const std::string& Session::get_trace_id() const {
    return trace_id_;
}

void Session::log_trace(const std::string& msg, uint32_t stream_id) {
    if (stream_id == 0) {
        SPDLOG_TRACE("[Session {}] {}", session_id_, msg);
    } else {
        SPDLOG_TRACE("[Session {} Stream {}] {}", session_id_, stream_id, msg);
    }
}

void Session::log_debug(const std::string& msg, uint32_t stream_id) {
    if (stream_id == 0) {
        SPDLOG_DEBUG("[Session {}] {}", session_id_, msg);
    } else {
        SPDLOG_DEBUG("[Session {} Stream {}] {}", session_id_, stream_id, msg);
    }
}

void Session::log_error(const std::string& msg, uint32_t stream_id) {
    if (stream_id == 0) {
        SPDLOG_ERROR("[Session {}] {}", session_id_, msg);
    } else {
        SPDLOG_ERROR("[Session {} Stream {}] {}", session_id_, stream_id, msg);
    }
}

void Session::start() {
    detect_protocol_and_start();
}

void Session::detect_protocol_and_start() {
  socket_.async_handshake(
      asio::ssl::stream_base::server,
      [this, self = shared_from_this()](const asio::error_code &ec) {
        if (!ec) {
                // 握手成功并检查协议，创建对应处理器
                const char* proto = static_cast<const char*>(SSL_get_app_data(socket_.native_handle()));
                
                ProtocolType protocol_type;
                
                if (proto && std::string(proto) == "h2") {
                    protocol_type = ProtocolType::HTTP_2_0;
                    SPDLOG_INFO("[Session {}] 使用 HTTP/2 协议", session_id_);
                } else {
                    protocol_type = ProtocolType::HTTP_1_1;
                    SPDLOG_INFO("[Session {}] 使用 HTTP/1.1 协议", session_id_);
                }
                
                protocol_handler_ = ProtocolHandlerFactory::create_handler(
                    protocol_type, shared_from_this(), router_, middlewares_);
                
                if (protocol_handler_) {
                    protocol_handler_->start();
                } else {
                    log_error("无法创建协议处理器");
                    if (clean_) clean_();
                }
            } else {
                log_error("SSL握手失败: " + ec.message());
                if (clean_) clean_();
            }
        });
}

void Session::send_ws_string(const std::string& message) {
    if (protocol_handler_ && protocol_handler_->supports_websocket()) {
        protocol_handler_->send_ws_message(message);
    }
}

void Session::setClean(std::function<void()> fun) {
    clean_ = std::move(fun);
}

void Session::set_protocol_handler(std::unique_ptr<ProtocolHandler> handler) {
    protocol_handler_ = std::move(handler);
}

Route& Session::get_router() {
    return router_;
}

std::vector<std::shared_ptr<IMiddleware>>& Session::get_middlewares() {
    return middlewares_;
}

Session::~Session() {
    if (clean_) clean_();
}

} // namespace crow
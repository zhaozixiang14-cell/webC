#include "../../include/websocket/WebSocketHandler.h"
#include "../../include/Session.h"
#include "../../include/Request.h"
#include "../../include/Response.h"
#include <sstream>
#include <iomanip>
#include <deque>

namespace crow {
namespace websocket {

WebSocketHandler::WebSocketHandler(std::shared_ptr<Session> session, Route& router,
                                   std::vector<std::shared_ptr<IMiddleware>> middlewares)
    : session_(session), router_(router), middlewares_(std::move(middlewares)) {}

void WebSocketHandler::start() {
    do_read_header();
}

void WebSocketHandler::handle_request(Request& req, Response& res) {
    auto it = req.headers.find("upgrade");
    if (it == req.headers.end() || !isequal(it->second, "websocket")) {
        res.status = HttpStatus::BAD_REQUEST;
        res.body = "Expected WebSocket upgrade";
        return;
    }

    it = req.headers.find("sec-websocket-key");
    if (it == req.headers.end()) {
        res.status = HttpStatus::BAD_REQUEST;
        res.body = "Missing WebSocket key";
        return;
    }

    std::string accept_key = ws_util::calculate_accept_key(it->second);
    
    res.status = HttpStatus::SWITCHING_PROTOCOLS;
    res.headers["Upgrade"] = "websocket";
    res.headers["Connection"] = "Upgrade";
    res.headers["Sec-WebSocket-Accept"] = accept_key;
    
    ws_rule_ = router_.match_ws(req.path);
    
    send_response(res);
}

void WebSocketHandler::send_response(Response& res) {
    std::string response = res.to_string();
    asio::async_write(session_->get_socket(), asio::buffer(response),
        [this, self = session_](const asio::error_code& ec, size_t) {
            if (!ec) {
                start();
            } else {
                close();
            }
        });
}

void WebSocketHandler::do_read_header() {
    asio::async_read(session_->get_socket(), asio::buffer(ws_header_, 2),
        [this, self = session_](const asio::error_code& ec, size_t) {
            if (!ec && !ws_is_closed_) {
                uint8_t opcode = ws_header_[0] & 0x0F;
                bool fin = (ws_header_[0] & 0x80) != 0;
                
                if (opcode == 0x8) {
                    handle_close();
                    return;
                }
                
                size_t payload_length = ws_header_[1] & 0x7F;
                
                if (payload_length == 126) {
                    char len_buf[2];
                    asio::async_read(session_->get_socket(), asio::buffer(len_buf, 2),
                        [this, self = session_, opcode, fin, len_buf](const asio::error_code& ec, size_t) mutable {
                            if (!ec) {
                                size_t len = (static_cast<uint16_t>(len_buf[0]) << 8) | len_buf[1];
                                do_read_payload(len);
                            }
                        });
                } else if (payload_length == 127) {
                    char len_buf[8] = {0};
                    asio::async_read(session_->get_socket(), asio::buffer(len_buf, 8),
                        [this, self = session_, opcode, fin, len_buf](const asio::error_code& ec, size_t) mutable {
                            if (!ec) {
                                size_t len = 0;
                                for (int i = 0; i < 8; ++i) {
                                    len = (len << 8) | len_buf[i];
                                }
                                do_read_payload(len);
                            }
                        });
                } else {
                    do_read_payload(payload_length);
                }
            }
        });
}

void WebSocketHandler::do_read_payload(size_t length) {
    ws_payload_.resize(length);
    asio::async_read(session_->get_socket(), asio::buffer(&ws_payload_[0], length),
        [this, self = session_](const asio::error_code& ec, size_t) {
            if (!ec && !ws_is_closed_) {
                if (ws_rule_ && ws_rule_->message_handler) {
                    ws_rule_->message_handler(nullptr, ws_payload_);
                }
                do_read_header();
            }
        });
}

void WebSocketHandler::send_ws_message(const std::string& message) {
    std::lock_guard<std::mutex> lock(ws_write_mutex_);
    
    if (ws_is_closed_) return;
    
    ws_write_queue_.push_back(message);
    
    if (ws_write_queue_.size() == 1) {
        do_write_next();
    }
}

void WebSocketHandler::do_write_next() {
    if (ws_write_queue_.empty() || ws_is_closed_) return;
    
    const std::string& msg = ws_write_queue_[0];
    
    size_t len = msg.size();
    std::vector<uint8_t> frame;
    
    frame.push_back(0x81);
    
    if (len <= 125) {
        frame.push_back(static_cast<uint8_t>(len));
    } else if (len <= 65535) {
        frame.push_back(126);
        frame.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        frame.push_back(static_cast<uint8_t>(len & 0xFF));
    } else {
        frame.push_back(127);
        for (int i = 7; i >= 0; --i) {
            frame.push_back(static_cast<uint8_t>((len >> (i * 8)) & 0xFF));
        }
    }
    
    frame.insert(frame.end(), msg.begin(), msg.end());
    
    asio::async_write(session_->get_socket(), asio::buffer(frame),
        [this, self = session_](const asio::error_code& ec, size_t) {
            std::lock_guard<std::mutex> lock(ws_write_mutex_);
            if (!ec) {
                ws_write_queue_.erase(ws_write_queue_.begin());
                do_write_next();
            } else {
                close();
            }
        });
}

void WebSocketHandler::handle_close() {
    ws_is_closed_ = true;
    if (ws_rule_ && ws_rule_->close_handler) {
        ws_rule_->close_handler(nullptr);
    }
    close();
}

void WebSocketHandler::close() {
    ws_is_closed_ = true;
    try {
        asio::error_code ec;
        session_->get_socket().lowest_layer().close(ec);
    } catch (...) {}
}

} // namespace websocket
} // namespace crow
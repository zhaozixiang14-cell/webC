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

/**
 * WebSocket 帧格式详解：
 * 
 *  0                   1                   2                   3
 *  0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
 * +-+-+-+-+-------+-+-------------+-------------------------------+
 * |F|R|R|R| opcode|M| Payload len |    Extended payload length    |
 * |I|S|S|S|  (4)  |A|     (7)     |             (16/64)           |
 * |N|V|V|V|       |S|             |   (if payload len==126/127)   |
 * | |1|2|3|       |K|             |                               |
 * +-+-+-+-+-------+-+-------------+ - - - - - - - - - - - - - - - +
 * |     Extended payload length continued, if payload len == 127  |
 * + - - - - - - - - - - - - - - - +-------------------------------+
 * |                               |Masking-key, if MASK set to 1  |
 * +-------------------------------+-------------------------------+
 * | Masking-key (continued)       |          Payload Data         |
 * +-------------------------------- - - - - - - - - - - - - - - - +
 * :                     Payload Data continued ...                :
 * + - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - +
 * |                     Payload Data continued ...                |
 * +---------------------------------------------------------------+
 * 
 * 字段详解：
 *   FIN (1 bit)：是否为最后一个分片（1 表示结束，0 表示后续还有分片）
 *   RSV1, RSV2, RSV3 (各 1 bit)：保留位，必须为 0，除非协商了扩展
 *   Opcode (4 bits)：操作码，定义帧类型：
 *       0x0：延续帧（continuation frame）
 *       0x1：文本帧（UTF-8 文本）
 *       0x2：二进制帧
 *       0x8：连接关闭帧（close）
 *       0x9：ping 帧
 *       0xA：pong 帧
 *   MASK (1 bit)：是否掩码（客户端→服务器必须置1，服务器→客户端必须置0）
 *   Payload length (7/16/64 bits)：有效载荷长度
 *       0~125：实际长度
 *       126：后面2字节表示长度
 *       127：后面8字节表示长度
 *   Masking-key (0或4字节)：掩码密钥（仅当MASK=1时存在）
 *   Payload Data：实际数据（如果使用掩码需按位异或解码）
 */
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

/**
 * 读取 WebSocket 帧的载荷数据
 * 
 * WebSocket 协议规定：
 * - 客户端发送给服务器的帧必须设置 MASK=1，包含 4 字节掩码密钥
 * - 服务器发送给客户端的帧必须设置 MASK=0，不包含掩码密钥
 * - 掩码解码方式：payload_data[i] = payload_data[i] XOR mask_key[i % 4]
 * 
 * @param length 载荷数据长度（不含掩码密钥）
 */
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
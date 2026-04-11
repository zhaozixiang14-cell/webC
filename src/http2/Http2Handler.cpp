#include "../../include/http2/Http2Handler.h"
#include "../../include/Session.h"
#include "../../include/Request.h"
#include "../../include/Response.h"

namespace crow {
namespace http2 {

Http2Handler::Http2Handler(std::shared_ptr<Session> session, Route& router,
                           std::vector<std::shared_ptr<IMiddleware>> middlewares)
    : session_(session), router_(router), middlewares_(std::move(middlewares)),
      stream_manager_(std::make_unique<Http2StreamManager>()) {}

void Http2Handler::start() {
    do_handshake();
}

void Http2Handler::do_handshake() {
    const std::string preface = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
    
    asio::async_write(session_->get_socket(), asio::buffer(preface),
        [this, self = session_](const asio::error_code& ec, size_t) {
            if (!ec) {
                send_settings();
                do_read_frame();
            } else {
                handle_error();
            }
        });
}

void Http2Handler::send_settings() {
    SettingsFrame frame;
    SettingsFrame::Setting s1{0x1, 16384};
    SettingsFrame::Setting s2{0x4, 65535};
    frame.settings.push_back(s1);
    frame.settings.push_back(s2);
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    do_http2_write_next();
}

void Http2Handler::send_settings_ack() {
    SettingsFrame frame;
    frame.header.flags |= static_cast<uint8_t>(Http2FrameFlag::ACK);
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    do_http2_write_next();
}

/**
 * HTTP/2 帧解析流程：
 * 
 * frame_bytes_needed_ 状态机说明：
 *   - 初始值 = 0：没有正在解析的帧，接下来要读 9 字节固定帧头
 *   - 读完 9 字节帧头后：解析出帧长度 header.length
 *   - 计算：总需要字节 = 9 + length
 *   - frame_bytes_needed_ = 总字节 - 已读字节
 *   - 继续读负载，每读一点就减少这个值
 *   - 值 = 0：一个完整的帧读取完毕，可以解析处理了
 * 
 * HTTP/2 帧格式：
 * +-----------------------------------------------+
 * | Length (24 bits) | Type (8) | Flags (8)      |
 * +-----------------------------------------------+
 * | Stream ID (31 bits) + Reserved (1 bit)        |
 * +-----------------------------------------------+
 * | Frame Payload (variable length)               |
 * +-----------------------------------------------+
 */
void Http2Handler::do_read_frame() {
    if (frame_bytes_needed_ == 0) {
        frame_bytes_needed_ = 9;
    }
    
    size_t to_read = frame_bytes_needed_ - read_buffer_.size();
    
    asio::async_read(session_->get_socket(), 
        asio::buffer(read_buffer_, read_buffer_.size() + to_read),
        [this, self = session_](const asio::error_code& ec, size_t bytes_transferred) {
            if (!ec) {
                read_buffer_.resize(read_buffer_.size() + bytes_transferred);
                
                if (read_buffer_.size() >= 9 && frame_bytes_needed_ == 9) {
                    Http2FrameHeader header;
                    if (!Http2FrameHeader::parse(read_buffer_.data(), header)) {
                        handle_error();
                        return;
                    }
                    
                    frame_bytes_needed_ = 9 + header.length;
                    
                    if (read_buffer_.size() >= frame_bytes_needed_) {
                        auto frame = Http2Frame::create_frame(header);
                        if (frame && frame->parse(read_buffer_.data() + 9, header.length)) {
                            process_http2_frame(std::move(frame));
                        } else {
                            handle_error();
                            return;
                        }
                        
                        read_buffer_.clear();
                        frame_bytes_needed_ = 0;
                    }
                } else if (read_buffer_.size() >= frame_bytes_needed_) {
                    Http2FrameHeader header;
                    if (!Http2FrameHeader::parse(read_buffer_.data(), header)) {
                        handle_error();
                        return;
                    }
                    
                    auto frame = Http2Frame::create_frame(header);
                    if (frame && frame->parse(read_buffer_.data() + 9, header.length)) {
                        process_http2_frame(std::move(frame));
                    } else {
                        handle_error();
                        return;
                    }
                    
                    read_buffer_.clear();
                    frame_bytes_needed_ = 0;
                }
                
                do_read_frame();
            } else {
                handle_error();
            }
        });
}

void Http2Handler::process_http2_frame(std::unique_ptr<Http2Frame> frame) {
    switch (static_cast<Http2FrameType>(frame->header.type)) {
        case Http2FrameType::SETTINGS:
            process_settings_frame(std::move(frame));
            break;
        case Http2FrameType::HEADERS:
            process_headers_frame(std::move(frame));
            break;
        case Http2FrameType::DATA:
            process_data_frame(std::move(frame));
            break;
        case Http2FrameType::CONTINUATION:
            process_continuation_frame(std::move(frame));
            break;
        case Http2FrameType::RST_STREAM:
            process_rst_stream_frame(std::move(frame));
            break;
        case Http2FrameType::WINDOW_UPDATE:
            process_window_update_frame(std::move(frame));
            break;
        case Http2FrameType::PING:
            process_ping_frame(std::move(frame));
            break;
        case Http2FrameType::GOAWAY:
            process_goaway_frame(std::move(frame));
            break;
    }
}

void Http2Handler::process_settings_frame(std::unique_ptr<Http2Frame> frame) {
    auto settings_frame = static_cast<SettingsFrame*>(frame.get());
    
    if (frame->header.flags & static_cast<uint8_t>(Http2FrameFlag::ACK)) {
        return;
    }
    
    for (const auto& setting : settings_frame->settings) {
        if (setting.identifier == 0x1) {
        } else if (setting.identifier == 0x4) {
            initial_window_size_ = setting.value;
        }
    }
    
    send_settings_ack();
}

void Http2Handler::process_headers_frame(std::unique_ptr<Http2Frame> frame) {
    auto headers_frame = static_cast<HeadersFrame*>(frame.get());
    uint32_t stream_id = frame->header.stream_id;
    
    bool end_headers = headers_frame->end_headers();
    
    if (!end_headers) {
        pending_headers_stream_id_ = stream_id;
        pending_headers_block_.insert(pending_headers_block_.end(),
            headers_frame->header_block.begin(), headers_frame->header_block.end());
        return;
    }
    
    std::vector<uint8_t> header_block = headers_frame->header_block;
    
    std::unordered_map<std::string, std::string> headers;
    if (!hpack_decoder_.decode(header_block.data(), header_block.size(), headers)) {
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::COMPRESSION_ERROR));
        return;
    }
    
    auto stream = stream_manager_->create_stream(stream_id);
    if (!stream) {
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::REFUSED_STREAM));
        return;
    }
    
    bool end_stream = headers_frame->end_stream();
    stream->process_headers(header_block, end_stream, hpack_decoder_);
}

void Http2Handler::process_continuation_frame(std::unique_ptr<Http2Frame> frame) {
    auto cont_frame = static_cast<ContinuationFrame*>(frame.get());
    uint32_t stream_id = frame->header.get_stream_id();
    
    if (stream_id != pending_headers_stream_id_) {
        return;
    }
    
    pending_headers_block_.insert(pending_headers_block_.end(),
        cont_frame->payload.begin(), cont_frame->payload.end());
    
    bool end_headers = cont_frame->end_headers();
    if (end_headers) {
        std::unordered_map<std::string, std::string> headers;
        if (!hpack_decoder_.decode(pending_headers_block_.data(), 
                                   pending_headers_block_.size(), headers)) {
            send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::COMPRESSION_ERROR));
            return;
        }
        
        auto stream = stream_manager_->get_stream(stream_id);
        if (stream) {
            bool end_stream = frame->header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM);
            stream->process_headers(pending_headers_block_, end_stream, hpack_decoder_);
        }
        
        pending_headers_stream_id_ = 0;
        pending_headers_block_.clear();
    }
}

void Http2Handler::process_data_frame(std::unique_ptr<Http2Frame> frame) {
    auto data_frame = static_cast<DataFrame*>(frame.get());
    uint32_t stream_id = frame->header.get_stream_id();
    
    auto stream = stream_manager_->get_stream(stream_id);
    if (!stream) return;
    
    bool end_stream = data_frame->end_stream();
    stream->process_data(data_frame->data, end_stream);
}

void Http2Handler::process_rst_stream_frame(std::unique_ptr<Http2Frame> frame) {
    uint32_t stream_id = frame->header.get_stream_id();
    stream_manager_->remove_stream(stream_id);
}

void Http2Handler::process_window_update_frame(std::unique_ptr<Http2Frame> frame) {
    auto window_frame = static_cast<WindowUpdateFrame*>(frame.get());
    uint32_t stream_id = frame->header.get_stream_id();
    uint32_t increment = window_frame->window_size_increment;
    
    if (stream_id == 0) {
        connection_window_size_ += increment;
    } else {
        auto stream = stream_manager_->get_stream(stream_id);
        if (stream) {
            stream->update_window_size(increment);
        }
    }
    
    do_http2_write_next();
}

void Http2Handler::process_ping_frame(std::unique_ptr<Http2Frame> frame) {
    auto ping_frame = static_cast<PingFrame*>(frame.get());
    
    if (ping_frame->is_ack()) {
        return;
    }
    
    send_ping_ack(ping_frame->payload);
}

void Http2Handler::process_goaway_frame(std::unique_ptr<Http2Frame> frame) {
    handle_error();
}

void Http2Handler::handle_http2_request(std::shared_ptr<Http2Stream> stream) {
    auto req = stream->get_request();
    Response res;
    
    for (auto& mw : middlewares_) {
        mw->before_handle(*req, res);
    }
    
    auto handler = router_.match(*req);
    if (handler) {
        handler(*req, res);
    } else {
        res.status = HttpStatus::NOT_FOUND;
        res.body = "404 Not Found";
    }
    
    for (auto it = middlewares_.rbegin(); it != middlewares_.rend(); ++it) {
        (*it)->after_handle(*req, res);
    }
    
    stream->set_response(std::make_shared<Response>(res));
    
    send_http2_response(stream);
}

void Http2Handler::send_http2_response(std::shared_ptr<Http2Stream> stream) {
    auto frames = stream->get_response_frames(hpack_encoder_, connection_window_size_, session_);
    
    for (auto& frame : frames) {
        enqueue_control_frame(frame);
    }
    
    do_http2_write_next();
}

void Http2Handler::enqueue_control_frame(std::vector<uint8_t> frame) {
    std::lock_guard<std::mutex> lock(hpack_encode_mutex_);
    control_queue_.push_back(std::move(frame));
}

void Http2Handler::do_http2_write_next() {
    if (write_in_progress_ || control_queue_.empty()) return;
    
    write_in_progress_ = true;
    
    std::vector<uint8_t> frame = control_queue_.front();
    control_queue_.pop_front();
    
    asio::async_write(session_->get_socket(), asio::buffer(frame),
        [this, self = session_](const asio::error_code& ec, size_t) {
            write_in_progress_ = false;
            
            if (!ec) {
                do_http2_write_next();
            } else {
                handle_error();
            }
        });
}

void Http2Handler::send_ping_ack(const std::vector<uint8_t>& opaque_data) {
    PingFrame frame;
    frame.payload = opaque_data;
    frame.header.flags |= static_cast<uint8_t>(Http2FrameFlag::ACK);
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    do_http2_write_next();
}

void Http2Handler::send_goaway(uint32_t error_code, uint32_t last_stream_id,
                                const std::string& debug_data) {
    GoAwayFrame frame;
    frame.last_stream_id = last_stream_id;
    frame.error_code = error_code;
    frame.debug_data = debug_data;
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    do_http2_write_next();
}

void Http2Handler::send_rst_stream(uint32_t stream_id, uint32_t error_code) {
    RstStreamFrame frame;
    frame.header.stream_id = stream_id;
    frame.error_code = error_code;
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    do_http2_write_next();
}

void Http2Handler::handle_request(Request& req, Response& res) {
}

void Http2Handler::send_response(Response& res) {
}

void Http2Handler::handle_error(std::shared_ptr<Session> self) {
    is_closing_ = true;
    close();
}

void Http2Handler::close() {
    try {
        asio::error_code ec;
        session_->get_socket().lowest_layer().close(ec);
    } catch (...) {}
}

} // namespace http2
} // namespace crow
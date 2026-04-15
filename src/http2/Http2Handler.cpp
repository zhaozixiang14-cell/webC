#include "../../include/http2/Http2Handler.h"
#include "../../include/Session.h"
#include "../../include/Request.h"
#include "../../include/Response.h"
#include <cstring>
#include <arpa/inet.h>

namespace crow {
namespace http2 {

/**
 * @brief 从序列化的帧数据中提取流 ID
 * @param frame 序列化的帧数据
 * @return 流 ID（0 表示连接级帧）
 */
uint32_t get_stream_id_from_frame(const std::vector<uint8_t>& frame) {
    if (frame.size() < 9) return 0;
    
    uint32_t stream_id_net;
    std::memcpy(&stream_id_net, &frame[5], 4);
    uint32_t stream_id = ntohl(stream_id_net);
    return stream_id & 0x7FFFFFFF;
}


const char* Http2Handler::CLIENT_PREFACE = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";

Http2Handler::Http2Handler(std::shared_ptr<Session> session, Route& router,
                           std::vector<std::shared_ptr<IMiddleware>> middlewares)
    : session_(session), router_(router), middlewares_(std::move(middlewares)),
      stream_manager_(std::make_unique<Http2StreamManager>()) {}

void Http2Handler::start() {
    do_handshake();
}

bool Http2Handler::is_preface(const uint8_t* data, size_t length) {
    if (length < PREFACE_LENGTH) return false;
    return std::memcmp(data, CLIENT_PREFACE, PREFACE_LENGTH) == 0;
}

void Http2Handler::do_handshake() {
    // 服务器首先读取客户端发送的 24 字节 HTTP/2 连接前言
    read_buffer_.resize(PREFACE_LENGTH);
    
    asio::async_read(session_->get_socket(), 
        asio::buffer(read_buffer_, PREFACE_LENGTH),
        [this, self = session_](const asio::error_code& ec, size_t bytes_transferred) {
            if (!ec && bytes_transferred == PREFACE_LENGTH) {
                // 验证客户端前言是否正确
                if (is_preface(read_buffer_.data(), bytes_transferred)) {
                    // 前言验证通过，清空缓冲区，发送服务器 SETTINGS 帧
                    read_buffer_.clear();
                    session_->log_trace("前言验证通过，发送服务器 SETTINGS 帧", 0);
                    send_settings();
                    do_read_frame();
                } else {
                    // 前言验证失败，记录错误日志
                    char str[PREFACE_LENGTH + 1];
                    memcpy(str, read_buffer_.data(), bytes_transferred);
                    str[bytes_transferred] = '\0';
                    session_->log_error("前言不匹配: "+std::string(str), 0);
                    // 前言不匹配，协议错误，关闭连接
                    handle_error();
                }
            } else {
                // 读取失败或长度不足
                session_->log_error("读取失败或长度不足 ", 0);
                handle_error();
            }
        });
}

void Http2Handler::send_settings() {
    SettingsFrame frame;
    // 最大并发流数
    SettingsFrame::Setting s1{0x1, max_concurrent_streams_};
    // 初始窗口大小
    SettingsFrame::Setting s2{0x2, initial_window_size_};
    // 最大帧大小
    SettingsFrame::Setting s3{0x3, max_frame_size_};
    // 最大头部列表大小
    SettingsFrame::Setting s4{0x4, max_header_list_size_};
    frame.settings.push_back(s1);
    frame.settings.push_back(s2);
    frame.settings.push_back(s3);
    frame.settings.push_back(s4);
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    do_http2_write_next();
    session_->log_trace("发送服务器 SETTINGS 帧", 0);
}

void Http2Handler::send_settings_ack() {
    SettingsFrame frame;
    frame.header.flags |= static_cast<uint8_t>(Http2FrameFlag::ACK);
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    session_->log_trace("发送服务器 SETTINGS_ACK 帧", 0);
    do_http2_write_next();
}

/**
 * HTTP/2 帧解析流程：
 * 
 * 使用循环解析缓冲区中的数据，自然处理 TCP 粘包问题：
 * 1. 读取数据到缓冲区
 * 2. 循环解析直到缓冲区数据不足
 * 3. 每解析完一个帧，从缓冲区移除已处理的数据
 * 4. 继续读取更多数据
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
    read_buffer_.resize(8192);
    
    asio::async_read(session_->get_socket(),
        asio::buffer(read_buffer_),
        [this, self = session_](const asio::error_code& ec, size_t bytes_transferred) {
            if (!ec) {
                read_buffer_.resize(bytes_transferred);
                
                while (read_buffer_.size() >= 9) {
                    Http2FrameHeader header;
                    if (!Http2FrameHeader::parse(read_buffer_.data(), header)) {
                        session_->log_error("解析帧头失败 ", 0);
                        handle_error();
                        return;
                    }
                    session_->log_trace("解析帧头成功，帧头: "+header.to_string(), header.get_stream_id());
                    size_t frame_size = 9 + header.length;
                    
                    if (read_buffer_.size() >= frame_size) {
                        auto frame = Http2Frame::create_frame(header);
                        if (frame && frame->parse_payload(read_buffer_.data()+9, header.length)) {
                            frame->header = header;
                            session_->log_trace("解析帧负载成功", header.get_stream_id());
                            process_http2_frame(std::move(frame));
                        } else {
                            session_->log_error("解析帧负载失败 ", header.get_stream_id());
                            // 发送 RST_STREAM 关闭该流，而不是关闭整个连接
                            send_rst_stream(header.get_stream_id(), static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR));
                            // 移除有问题的帧数据，继续处理其他帧
                            read_buffer_.erase(read_buffer_.begin(), read_buffer_.begin() + frame_size);
                        }
                        
                        read_buffer_.erase(read_buffer_.begin(), 
                                          read_buffer_.begin() + frame_size);
                    } else {
                        break;
                    }
                }
                
                do_read_frame();
            } else {
                session_->log_error("读取客户端数据失败 ", 0);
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
        switch (setting.identifier) {
            case 0x1: // SETTINGS_MAX_CONCURRENT_STREAMS
                max_concurrent_streams_ = setting.value;
                session_->log_trace("更新最大并发流数: " + std::to_string(max_concurrent_streams_), 0);
                break;
            case 0x2: // SETTINGS_INITIAL_WINDOW_SIZE
                initial_window_size_ = setting.value;
                session_->log_trace("更新初始窗口大小: " + std::to_string(initial_window_size_), 0);
                break;
            case 0x3: // SETTINGS_MAX_FRAME_SIZE
                max_frame_size_ = setting.value;
                session_->log_trace("更新最大帧大小: " + std::to_string(max_frame_size_), 0);
                break;
            case 0x4: // SETTINGS_MAX_HEADER_LIST_SIZE
                max_header_list_size_ = setting.value;
                session_->log_trace("更新最大头部列表大小: " + std::to_string(max_header_list_size_), 0);
                break;
        }
    }
    
    send_settings_ack();
}

void Http2Handler::process_headers_frame(std::unique_ptr<Http2Frame> frame) {
    auto headers_frame = static_cast<HeadersFrame*>(frame.get());
    uint32_t stream_id = frame->header.stream_id;

    bool end_headers = headers_frame->end_headers();

    //如果当前头帧不是最后一个头帧，将头块添加到流的待处理头块中
    if (!end_headers) {
        auto stream = stream_manager_->create_stream(stream_id);
        if (stream) {
            stream->pending_header_block_.insert(stream->pending_header_block_.end(),
                headers_frame->header_block.begin(), headers_frame->header_block.end());
            stream->has_pending_headers_ = true;
            session_->log_trace("收到非结束 HEADERS 帧 " , stream_id);
        }
        return;
    }
    // 表示这个头帧的大小一个帧就发完了，没必要使用后面的继续帧
    std::vector<uint8_t> header_block = headers_frame->header_block;
    
    // 检查流 ID 合法性
    if (stream_id == 0 || (stream_id % 2) == 0) {
        session_->log_error("无效的流 ID: " + std::to_string(stream_id), 0);
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR));
        return;
    }
    
    // 检查是否超过最大并发流数限制
    if (stream_manager_->active_streams() >= max_concurrent_streams_) {
        session_->log_error("超过最大并发流数限制", stream_id);
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::REFUSED_STREAM));
        return;
    }
    
    auto stream = stream_manager_->create_stream(stream_id);
    if (!stream) {
        session_->log_error("创建流失败", stream_id);
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::REFUSED_STREAM));
        return;
    }
    
    bool end_stream = headers_frame->end_stream();
    stream->process_headers(header_block, end_stream, hpack_decoder_);
    
    // 如果是流的结束，处理请求
    if (end_stream) {
        session_->log_trace("请求头解析完成" , stream_id);
        handle_http2_request(stream);
    }
}

// 处理继续帧
void Http2Handler::process_continuation_frame(std::unique_ptr<Http2Frame> frame) {
    auto cont_frame = static_cast<ContinuationFrame*>(frame.get());
    uint32_t stream_id = frame->header.get_stream_id();
    
    // 查找对应的流
    auto stream = stream_manager_->get_stream(stream_id);
    if (!stream || !stream->has_pending_headers_) {
        session_->log_error("收到无效的 CONTINUATION 帧 " , stream_id);
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR));
        return;
    }
    
    // 将数据追加到流的待处理头部块
    stream->pending_header_block_.insert(stream->pending_header_block_.end(),
        cont_frame->payload.begin(), cont_frame->payload.end());
    
    bool end_headers = cont_frame->end_headers();
    if (end_headers) {
        // 处理完整的头部块
        bool end_stream = frame->header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM);
        stream->process_headers(stream->pending_header_block_, end_stream, hpack_decoder_);
        
        // 如果是流的结束，处理请求
        if (end_stream) {
            handle_http2_request(stream);
        }
        
        // 重置待处理状态
        stream->pending_header_block_.clear();
        stream->has_pending_headers_ = false;
        session_->log_trace("处理完 CONTINUATION 帧 " , stream_id);
    }
}

void Http2Handler::process_data_frame(std::unique_ptr<Http2Frame> frame) {
    auto data_frame = static_cast<DataFrame*>(frame.get());
    uint32_t stream_id = frame->header.get_stream_id();
    
    auto stream = stream_manager_->get_stream(stream_id);
    if (!stream) return;
    
    size_t data_size = data_frame->data.size();
    
    // 检查连接级接收窗口大小
    if (data_size > connection_recv_window_size_) {
        session_->log_error("连接级接收窗口不足, 数据大小={" + std::to_string(data_size) + "}, 窗口大小={" + std::to_string(connection_recv_window_size_) + "}", stream_id);
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::FLOW_CONTROL_ERROR));
        return;
    }
    
    bool end_stream = data_frame->end_stream();
    if (!stream->process_data(data_frame->data, end_stream)) {
        session_->log_error("流状态错误, stream=" + std::to_string(stream_id), stream_id);
        send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::STREAM_CLOSED));
        return;
    }
    
    // 减少连接级接收窗口大小
    connection_recv_window_size_ -= data_size;
    session_->log_trace("连接级接收窗口减少" + std::to_string(data_size) + ", 新窗口: " + std::to_string(connection_recv_window_size_), stream_id);
    
    // 如果是流的结束，处理请求并发送窗口更新
    if (end_stream) {
        session_->log_trace("请求体解析完成, stream=" + std::to_string(stream_id), stream_id);

        // 处理请求
        handle_http2_request(stream);
        //只有等消息真正地处理完毕后才发送更新窗口的指令
        // 处理完请求后，如果还有累积消费，发送窗口更新
        if (stream->get_consumed_since_last_update() > 0) {
            send_window_update(stream_id, stream->get_consumed_since_last_update());  // 流级窗口更新
            send_window_update(0, stream->get_consumed_since_last_update());          // 连接级窗口更新
            stream->reset_consumed_since_last_update();
        }
    } else {
        
        // 如果缓冲区接近满，不发送窗口更新，等待业务处理
        if (stream->get_request_body_size() >= Http2Stream::MAX_REQUEST_BODY_SIZE) {
            session_->log_trace("缓冲区接近满，暂停发送窗口更新, 未消费大小=" + std::to_string(stream->get_request_body_size()), stream_id);
            return;
        }

        // 检查是否达到窗口更新阈值（初始窗口的一半），避免频繁更新
        uint32_t update_threshold = initial_window_size_ / 2;
        if (stream->get_consumed_since_last_update() >= update_threshold) {
            // 发送窗口更新
            send_window_update(stream_id, stream->get_consumed_since_last_update());  // 流级窗口更新
            send_window_update(0, stream->get_consumed_since_last_update());          // 连接级窗口更新
            session_->log_trace("窗口更新，已累积消费: " + std::to_string(stream->get_consumed_since_last_update()), stream_id);
            // 重置累积消费大小
            stream->reset_consumed_since_last_update();
        }
    }
}

void Http2Handler::process_rst_stream_frame(std::unique_ptr<Http2Frame> frame) {
    uint32_t stream_id = frame->header.get_stream_id();
    stream_manager_->remove_stream(stream_id);
}

void Http2Handler::process_window_update_frame(std::unique_ptr<Http2Frame> frame) {
    auto window_frame = static_cast<WindowUpdateFrame*>(frame.get());
    uint32_t stream_id = frame->header.get_stream_id();
    uint32_t increment = window_frame->window_size_increment;
    
    // HTTP/2 规定窗口最大值是 2^31 - 1
    static constexpr uint32_t MAX_WINDOW_SIZE = 0x7FFFFFFF;
    
    if (stream_id == 0) {
        // 连接级窗口更新（对端告诉我"你还可以发送这么多"）
        if (connection_send_window_size_ > MAX_WINDOW_SIZE - increment) {
            // 窗口溢出，发送 GOAWAY 关闭连接
            session_->log_error("连接级发送窗口溢出", 0);
            send_goaway(static_cast<uint32_t>(ErrorCode::FLOW_CONTROL_ERROR), 0, "Connection window overflow");
            return;
        }
        connection_send_window_size_ += increment;
        session_->log_trace("连接级发送窗口更新, 新窗口: " + std::to_string(connection_send_window_size_), 0);
        // 全局发送窗口打开了，把所有有数据待发的流重新加入 ready_streams_
        wakeup_all_pending_streams();
    } else {
        auto stream = stream_manager_->get_stream(stream_id);
        if (stream) {
            uint32_t current_window = stream->get_send_window_size();
            if (current_window > MAX_WINDOW_SIZE - increment) {
                // 窗口溢出，发送 RST_STREAM
                session_->log_error("流级发送窗口溢出" , stream_id);
                send_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::FLOW_CONTROL_ERROR));
                return;
            }
            stream->add_send_window_size(increment);
            session_->log_trace("流级发送窗口更新, 新窗口: " + std::to_string(stream->get_send_window_size()), stream_id);
            // 之前因为流窗口不足被挂起的流，现在窗口变大了，重新加入发送队列
            if (stream->has_data_to_send() && !is_stream_in_queue(stream_id)) {
                ready_streams_.push_back(stream_id);
                streams_in_queue_.insert(stream_id);
            }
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

//解析请求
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
        session_->log_error("未找到匹配的路由, stream=" + std::to_string(stream->get_id()), stream->get_id());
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
    auto frames = stream->get_response_frames(hpack_encoder_, connection_send_window_size_, session_);
    // 发送 DATA 帧后，减少连接级发送窗口
    size_t sent_size = stream->get_last_sent_data_size();
    session_->log_trace("发送 DATA 帧, 大小: " + std::to_string(sent_size), stream->get_id());
    if (sent_size > 0) {
        connection_send_window_size_ -= sent_size;
    }
    
    for (auto& frame : frames) {
        enqueue_control_frame(frame);
    }
    
    do_http2_write_next();
}

/**
 * @brief 判断帧是否为控制帧（高优先级）
 * @param frame 帧数据
 * @return 是控制帧返回 true
 */
static bool is_control_frame(const std::vector<uint8_t>& frame) {
    if (frame.size() < 9) return false;
    uint8_t frame_type = frame[3];  // 帧类型在第4个字节
    switch (frame_type) {
        case 0x4:  // SETTINGS
        case 0x6:  // PING
        case 0x7:  // GOAWAY
        case 0x3:  // RST_STREAM
        case 0x8:  // WINDOW_UPDATE
        case 0x1:  // HEADERS
            return true;
        case 0x0:  // DATA
        default:
            return false;
    }
}

void Http2Handler::enqueue_control_frame(std::vector<uint8_t> frame) {
    if (is_control_frame(frame)) {
        std::lock_guard<std::mutex> lock(control_queue_mutex_);
        control_queue_.push_back(std::move(frame));
    } else {
        std::lock_guard<std::mutex> lock(data_queue_mutex_);
        data_queue_.push_back(std::move(frame));
    }
}

void Http2Handler::do_http2_write_next() {
    if (write_in_progress_) return;

    // 优先检查控制帧队列（高优先级）
    std::vector<uint8_t> frame;
    {
        std::lock_guard<std::mutex> lock(control_queue_mutex_);
        if (!control_queue_.empty()) {
            frame = std::move(control_queue_.front());
            control_queue_.pop_front();
        }
    }
    
    // 控制帧队列为空，检查数据帧队列（低优先级）
    if (frame.empty()) {
        std::lock_guard<std::mutex> lock(data_queue_mutex_);
        if (!data_queue_.empty()) {
            // 数据帧需要检查发送窗口
            if (connection_send_window_size_ == 0) {
                return;  // 窗口为0，等待窗口更新
            }
            frame = std::move(data_queue_.front());
            data_queue_.pop_front();
        }
    }
    
    // 两个队列都为空
    if (frame.empty()) {
        return;
    }

    write_in_progress_ = true;

    uint32_t stream_id = get_stream_id_from_frame(frame);

    asio::async_write(session_->get_socket(), asio::buffer(frame),
        [this, self = session_, frame, stream_id](const asio::error_code& ec, size_t) {
            write_in_progress_ = false;

            if (!ec) {
                session_->log_trace("发送帧成功", stream_id);

                // 继续发送下一帧（控制帧优先）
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
    // 控制帧必须使用流 ID 0
    frame.header.stream_id = 0;
    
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
    // 控制帧必须使用流 ID 0
    frame.header.stream_id = 0;
    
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

void Http2Handler::send_window_update(uint32_t stream_id, uint32_t increment) {
    WindowUpdateFrame frame;
    frame.header.stream_id = stream_id;
    frame.window_size_increment = increment;
    
    auto data = frame.serialize();
    enqueue_control_frame(data);
    do_http2_write_next();
    session_->log_trace("发送 WINDOW_UPDATE 帧 " + std::to_string(increment), stream_id);
}

void Http2Handler::wakeup_all_pending_streams() {
    for (auto& pair : stream_manager_->get_all_streams()) {
        auto stream = pair.second;
        uint32_t stream_id = stream->get_id();
        if (stream->has_data_to_send() && !is_stream_in_queue(stream_id)) {
            ready_streams_.push_back(stream_id);
            streams_in_queue_.insert(stream_id);
        }
    }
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
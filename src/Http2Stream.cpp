#include "../include/Http2Stream.h"
#include "../include/Session.h"

namespace crow {

// Http2Stream 方法实现
bool Http2Stream::process_headers(const std::vector<uint8_t>& header_block, bool end_stream, HpackDecoder& decoder) {
    if (state_ == Http2StreamState::CLOSED) return false;

    if (state_ == Http2StreamState::IDLE) {
        state_ = Http2StreamState::OPEN;
    }

    std::unordered_map<std::string, std::string> headers;
    if (!decoder.decode(header_block.data(), header_block.size(), headers)) {
        SPDLOG_ERROR("HPACK 解码失败, stream={}", stream_id_);
        return false;
    }

    if (!parse_pseudo_headers(headers)) {
        SPDLOG_ERROR("伪头部字段解析失败, stream={}", stream_id_);
        return false;
    }

    convert_headers_to_request(headers);

    if (end_stream) {
        request_complete_ = true;
        if (state_ == Http2StreamState::OPEN) {
            state_ = Http2StreamState::HALF_CLOSED_REMOTE;
        }
    }
    SPDLOG_INFO("请求头解析完成, stream={}", stream_id_);
    return true;
}

bool Http2Stream::process_data(const std::vector<uint8_t>& data, bool end_stream) {
    if (state_ != Http2StreamState::OPEN && state_ != Http2StreamState::HALF_CLOSED_REMOTE) {
        SPDLOG_ERROR("流状态错误，无法处理 DATA 帧，stream={}, state={}", stream_id_, static_cast<int>(state_));
        return false;
    }

    //将数据帧中的负载添加到请求体中
    request_body_.insert(request_body_.end(), data.begin(), data.end());
    // 减少接收窗口大小
    recv_window_size_ -= data.size();
    // 更新未消费的数据大小
    consumed_since_last_update_ += data.size();

    if (recv_window_size_ < 0) {
        SPDLOG_ERROR("超出流量控制窗口，stream={}, 当前窗口={}, 新增大小={}",
                    stream_id_, recv_window_size_, data.size());
        return false;
    }

    // 检查是否会超过物理内存限制（防御性编程）
    if (request_body_.size() > TOTAL_MAX_ALLOWED) {
        SPDLOG_ERROR("请求体超过总内存限制，stream={}, 当前大小={}, 限制={}",
                    stream_id_, request_body_.size(), TOTAL_MAX_ALLOWED);
        return false;
    }

    // 检查缓冲区大小，防止内存溢出
    if (request_body_.size() > MAX_REQUEST_BODY_SIZE) {
        SPDLOG_ERROR("请求体缓冲区超过限制，stream={}, 当前大小={}, 限制={}",
                    stream_id_, request_body_.size(), MAX_REQUEST_BODY_SIZE);
        return false;
    }

    

    if (end_stream) {
        //当后续没有更多数据时，将请求体一次性赋值给请求对象
        request_->body.assign(reinterpret_cast<const char*>(request_body_.data()),
                            request_body_.size());
        request_complete_ = true;

        if (state_ == Http2StreamState::OPEN) {
            state_ = Http2StreamState::HALF_CLOSED_REMOTE;
        }
    }

    return true;
}

std::vector<std::vector<uint8_t>> Http2Stream::get_response_frames(
    HpackEncoder& encoder,
    uint32_t connection_window_size,
    std::shared_ptr<Session> session,
    size_t max_frames) {
    
    std::vector<std::vector<uint8_t>> frames;
    if (!response_ || response_complete_) {
        return frames;
    }

    last_sent_data_size_ = 0;
    size_t frames_generated = 0;// 已生成的 DATA 帧数量
    size_t total_data_sent = 0;// 已发送的总数据量

    // 先发送 HEADERS 帧（如果还没发送）
    if (!headers_sent_) {
        std::unordered_map<std::string, std::string> headers;
        headers[":status"] = std::to_string(static_cast<int>(response_->status));
        
        for (const auto& [name, value] : response_->headers) {
            headers[name] = value;
        }

        bool has_body = !response_->body.empty() || response_file_.is_open();
        auto frame = build_headers_frame(encoder, headers, !has_body);
        frames.push_back(frame);
        headers_sent_ = true;
        frames_generated++;

        if (!has_body) {
            response_complete_ = true;
            state_ = Http2StreamState::CLOSED;
            return frames;
        }
    }

    while (frames_generated < max_frames) {
        size_t max_data_size = std::min({
            static_cast<size_t>(send_window_size_),
            static_cast<size_t>(connection_window_size),
            MAX_HTTP2_FRAME_SIZE
        });

        if (max_data_size == 0) {
            break;
        }

        if (!response_->body.empty()) {
            // 内存响应数据
            size_t remaining = response_->body.size() - response_sent_;
            if (remaining == 0) {
                response_complete_ = true;
                state_ = Http2StreamState::CLOSED;
                break;
            }

            size_t to_send = std::min(remaining, max_data_size);
            std::vector<uint8_t> chunk(response_->body.begin() + response_sent_,
                                    response_->body.begin() + response_sent_ + to_send);
            
            bool end_stream = (response_sent_ + to_send) == response_->body.size();
            auto frame = build_data_frame(chunk, end_stream);
            frames.push_back(frame);
            
            response_sent_ += to_send;
            total_data_sent += to_send;
            frames_generated++;

            if (end_stream) {
                response_complete_ = true;
                state_ = Http2StreamState::CLOSED;
                break;
            }
        } else if (response_file_.is_open()) {
            // 文件流式读取
            std::vector<uint8_t> chunk(max_data_size);
            response_file_.read(reinterpret_cast<char*>(chunk.data()), max_data_size);
            size_t bytes_read = response_file_.gcount();
            
            if (bytes_read == 0) {
                response_complete_ = true;
                state_ = Http2StreamState::CLOSED;
                response_file_.close();
                break;
            }

            chunk.resize(bytes_read);
            bool end_stream = response_file_.eof();
            auto frame = build_data_frame(chunk, end_stream);
            frames.push_back(frame);
            
            response_sent_ += bytes_read;
            total_data_sent += bytes_read;
            frames_generated++;

            if (end_stream) {
                response_complete_ = true;
                state_ = Http2StreamState::CLOSED;
                response_file_.close();
                break;
            }
        } else {
            response_complete_ = true;
            state_ = Http2StreamState::CLOSED;
            break;
        }
    }

    // 发送 DATA 帧后，减少发送窗口大小
    if (total_data_sent > 0) {
        send_window_size_ -= total_data_sent;
        last_sent_data_size_ = total_data_sent;
    }

    return frames;
}

bool Http2Stream::parse_pseudo_headers(const std::unordered_map<std::string, std::string>& headers) {
    bool has_method = false, has_path = false, has_scheme = false;

    for (const auto& [name, value] : headers) {
        if (name == ":method") {
            request_->method = get_method(const_cast<std::string&>(value));
            has_method = true;
        } else if (name == ":path") {
            request_->path = value;
            has_path = true;
        } else if (name == ":scheme") {
            has_scheme = true;
        } else if (name == ":authority") {
            request_->headers["host"] = value;
        } else if (name == ":status") {
            if (request_->method != HttpMethod::UNKNOW) {
                return false;
            }
        }
    }

    if (!has_method || !has_path || !has_scheme) {
        std::cerr << "[HTTP/2] 缺少必需的伪头部字段" << std::endl;
        return false;
    }

    return true;
}

void Http2Stream::convert_headers_to_request(const std::unordered_map<std::string, std::string>& headers) {
    for (const auto& [name, value] : headers) {
        if (name[0] == ':') continue;

        request_->headers[name] = value;
    }

    auto it = request_->headers.find("content-length");
    if (it != request_->headers.end()) {
        try {
            size_t content_length = std::stoul(it->second);
            request_body_.reserve(content_length);
        } catch (...) {
        }
    }
}

std::vector<uint8_t> Http2Stream::build_headers_frame(HpackEncoder& encoder,
    const std::unordered_map<std::string, std::string>& headers,
    bool end_stream) {

    std::vector<uint8_t> header_block;
    for (const auto& [name, value] : headers) {
        if (!name.empty() && name[0] == ':') {
            auto encoded = encoder.encode(name, value);
            header_block.insert(header_block.end(), encoded.begin(), encoded.end());
        }
    }
    for (const auto& [name, value] : headers) {
        if (name.empty() || name[0] != ':') {
            auto encoded = encoder.encode(name, value);
            header_block.insert(header_block.end(), encoded.begin(), encoded.end());
        }
    }

    Http2FrameHeader header;
    header.length = header_block.size();
    header.type = static_cast<uint8_t>(Http2FrameType::HEADERS);
    header.flags = end_stream ? static_cast<uint8_t>(Http2FrameFlag::END_STREAM) : 0;
    header.flags |= static_cast<uint8_t>(Http2FrameFlag::END_HEADERS);
    header.stream_id = stream_id_;
    header.reserved = false;

    std::vector<uint8_t> frame;
    frame.resize(Http2FrameHeader::SIZE + header.length);
    header.serialize(frame.data());
    std::copy(header_block.begin(), header_block.end(), frame.begin() + Http2FrameHeader::SIZE);

    return frame;
}

std::vector<uint8_t> Http2Stream::build_data_frame(const std::vector<uint8_t>& data, bool end_stream) {
    Http2FrameHeader header;
    header.length = data.size();
    header.type = static_cast<uint8_t>(Http2FrameType::DATA);
    header.flags = end_stream ? static_cast<uint8_t>(Http2FrameFlag::END_STREAM) : 0;
    header.stream_id = stream_id_;
    header.reserved = false;

    std::vector<uint8_t> frame;
    frame.resize(Http2FrameHeader::SIZE + header.length);
    header.serialize(frame.data());
    std::copy(data.begin(), data.end(), frame.begin() + Http2FrameHeader::SIZE);

    return frame;
}

// Http2StreamManager 方法实现
std::shared_ptr<Http2Stream> Http2StreamManager::create_stream(uint32_t stream_id) {
    if (stream_id % 2 == 0) {
        return nullptr;
    }

    if (streams_.size() >= max_concurrent_streams_) {
        return nullptr;
    }

    auto stream = std::make_shared<Http2Stream>(stream_id);
    streams_[stream_id] = stream;
    last_stream_id_ = std::max(last_stream_id_, stream_id);

    return stream;
}

std::shared_ptr<Http2Stream> Http2StreamManager::get_stream(uint32_t stream_id) {
    auto it = streams_.find(stream_id);
    if (it != streams_.end()) {
        return it->second;
    }
    SPDLOG_INFO("[Http2StreamManager] 没有这个流，ID为 {}", stream_id);
    return nullptr;
}

void Http2StreamManager::remove_stream(uint32_t stream_id) {
    streams_.erase(stream_id);
}

void Http2StreamManager::cleanup_closed_streams() {
    for (auto it = streams_.begin(); it != streams_.end(); ) {
        if (it->second->get_state() == Http2StreamState::CLOSED) {
            if (it->first > last_processed_stream_id_) {
                last_processed_stream_id_ = it->first;
            }
            it = streams_.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace crow
#include "../include/Http2Stream.h"
#include "../include/Session.h"
#include "../include/spdlog/spdlog.h"
#include "../include/LogMacros.h"


namespace crow {

std::vector<std::vector<uint8_t>> Http2Stream::get_response_frames(
    HpackEncoder& encoder,
    uint32_t connection_window_size,
    std::shared_ptr<Session> session,
    size_t max_frames)
{
    // 函数体将从头文件中复制过来
    std::vector<std::vector<uint8_t>> frames;

    // 1. 无响应 / 响应已发完 → 直接返回空
    if (!response_ || response_complete_) {
        if (session) {
            SPDLOG_INFO("[Stream:{}] 当前流已发送完数据/无响应", stream_id_);
        }
        return frames;
    }

    if (session) {
        SPDLOG_INFO("[Stream:{}] 当前的响应如下：{}",
            stream_id_, response_->to_string());
    }

    // ==============================================
    // 第一步：第一次调用，先发送 HEADERS 帧（只发一次）
    // ==============================================
    if (!headers_sent_) {

        if (session) {
            STREAM_LOG(INFO, session, stream_id_,
                "开始处理响应的头部帧,主要是设置相应的响应行以及响应体");
        }

        std::unordered_map<std::string, std::string> h2_headers;
        // 响应状态伪头部（对应HTTP/1.1状态行）
        h2_headers[":status"] = std::to_string(static_cast<int>(response_->status));
        // 复制普通响应头，转换为小写（HTTP/2 要求头部字段名小写）
        for (const auto& [name, value] : response_->headers) {
            std::string lower_name = name;
            std::transform(lower_name.begin(), lower_name.end(), lower_name.begin(), ::tolower);
            // 跳过伪头部字段（以 ':' 开头），因为伪头部字段由服务器生成
            if (lower_name.empty() || lower_name[0] == ':') continue;

            // 过滤 HTTP/2 禁止的连接特定头部字段（RFC 7540 Section 8.1.2.2）
            static const std::unordered_set<std::string> forbidden_headers = {
                "connection", "keep-alive", "proxy-connection", "upgrade",
                "transfer-encoding", "te"  // TE 只允许值 "trailers"，这里直接过滤
            };
            if (forbidden_headers.find(lower_name) != forbidden_headers.end()) {
                continue;
            }

            h2_headers[lower_name] = value;
        }
        // 自动添加Content-Type（如果没有）
        if (h2_headers.find("content-type") == h2_headers.end() && !response_->file_path.empty()) {
            h2_headers["content-type"] = "application/octet-stream"; // 通用二进制流
        }


        // 判断是否是最后一片（没有 Body 也没有文件）
        bool end_stream = response_->body.empty() && response_->file_path.empty();


        if (session) {
            STREAM_LOG(INFO, session, stream_id_, "开始构建head帧");
        }

        auto headers_frame = build_headers_frame(encoder, h2_headers, end_stream);

        if (session) {
            STREAM_LOG(INFO, session, stream_id_, "构建head帧结束");
        }

        if (session) {
            STREAM_LOG(INFO, session, stream_id_,
                "该响应是否没有body,只用发送Head帧：{}", end_stream);
        }

        frames.push_back(std::move(headers_frame));
        headers_sent_ = true;

        if (end_stream) {
            response_complete_ = true;
            if (state_ == Http2StreamState::OPEN || state_ == Http2StreamState::HALF_CLOSED_REMOTE) {
                state_ = Http2StreamState::HALF_CLOSED_LOCAL;
                // 标记流已成功处理（用于GOAWAY帧）
                if (session) {
                    session->mark_stream_processed(stream_id_);
                }
            }
            return frames;
        }

        // 初始化 Body 数据或文件
        if (!response_->body.empty()) {
            response_data_ = { response_->body.begin(), response_->body.end() };
            if(session){
                STREAM_LOG(INFO, session, stream_id_,
                    "本次响应发送的文件为小文件，大小为 {}", response_data_.size());
            }
        } else if (!response_->file_path.empty()) {
            // 打开文件（只打开一次）
            response_file_.open(response_->file_path, std::ios::binary);
            if (!response_file_) {
                if(session){
                    STREAM_LOG(INFO, session, stream_id_,
                        "本次响应发送的文件为大文件,但打开失败");
                }
                // 文件打开失败，直接关闭流
                response_complete_ = true;
                state_ = Http2StreamState::HALF_CLOSED_LOCAL;
                return frames;
            }
            // 获取文件大小
            response_file_.seekg(0, std::ios::end);
            response_file_size_ = response_file_.tellg();
            response_file_.seekg(0, std::ios::beg);
            if(session){
                STREAM_LOG(INFO, session, stream_id_,
                    "本次响应发送的文件为大文件,大小为 {},文件名为 {}",
                    response_file_size_, response_->file_path);
            }
        }
    }

    // ==============================================
    // 第二步：流式发送内容（优先内存 Body，然后是文件），最多发送 max_frames 个帧
    // ==============================================
    // 注意：如果已经发送了 HEADERS 帧，则 frames.size() 可能为 1
    // 循环发送 DATA 帧，直到达到 max_frames 限制或数据发送完毕或窗口耗尽
    while (frames.size() < max_frames) {

        if (session) {
            STREAM_LOG(INFO, session, stream_id_, "开始处理DATA帧");
        }

        // 计算当前可用的窗口大小（考虑连接级和流级窗口）
        size_t available_window = std::min(static_cast<size_t>(window_size_), static_cast<size_t>(connection_window_size));

        if (session) {
            STREAM_LOG(INFO, session, stream_id_, "当前可用窗口的大小为:{}", available_window);
        }

        size_t send_limit = std::min(available_window, MAX_HTTP2_FRAME_SIZE);
        if (session) {
            STREAM_LOG(INFO, session, stream_id_, "当前能够发送的窗口的大小为:{}", send_limit);
        }

        if (send_limit == 0) {
            if (session) {
                STREAM_LOG(INFO, session, stream_id_, "可用窗口为0,不能发送");
            }
            break; // 窗口耗尽，等待 WINDOW_UPDATE
        }

        std::vector<uint8_t> buffer;
        bool is_last_frame = false;

        if (!response_data_.empty()) {
            size_t remaining = response_data_.size() - response_sent_;
            size_t send_size = std::min(send_limit, remaining);

            if (session) {
                STREAM_LOG(INFO, session, stream_id_,
                    "当前已经发送的数据大小为 {},待发送的数据大小为 {},本次要发送的数据大小为 {}",
                    response_sent_,remaining,send_size);
            }

            if (send_size > 0) {
                buffer.assign(response_data_.begin() + response_sent_, response_data_.begin() + response_sent_ + send_size);
                response_sent_ += send_size;
                is_last_frame = (response_sent_ >= response_data_.size());
                if (session) {
                    STREAM_LOG(INFO, session, stream_id_,
                        "当前是否为本次响应的最后一个数据帧",
                        is_last_frame);
                }
            } else {
                // 没有剩余数据，但 response_data_ 非空？不应该发生，跳出循环
                break;
            }
        } else if (response_file_.is_open()) {
            size_t remaining = response_file_size_ - response_sent_;
            size_t send_size = std::min(send_limit, remaining);
            if (session) {
                STREAM_LOG(INFO, session, stream_id_,
                    "当前已经发送的数据大小为 {},待发送的数据大小为 {},本次要发送的数据大小为 {}",
                    response_sent_,remaining,send_size);
            }
            if (send_size > 0) {
                buffer.resize(send_size);
                response_file_.read(reinterpret_cast<char*>(buffer.data()), send_size);
                size_t bytes_read = response_file_.gcount();
                buffer.resize(bytes_read);
                response_sent_ += bytes_read;
                is_last_frame = (response_sent_ >= response_file_size_);
                if (session) {
                    STREAM_LOG(INFO, session, stream_id_,
                        "当前是否为本次响应的最后一个数据帧",
                        is_last_frame);
                }
            } else {
                // 文件已读完，跳出循环
                break;
            }
        } else {
            // 没有数据可发送（不应该发生，因为如果有数据，前面会初始化）
            break;
        }

        if (buffer.empty()) {
            if (session) {
                STREAM_LOG(INFO, session, stream_id_,"buff为空");
            }
            // 没有读取到数据，跳出循环
            break;
        }
        if (session) {
            STREAM_LOG(INFO, session, stream_id_,"开始构建DATA帧");
        }
        auto data_frame = build_data_frame(buffer, is_last_frame);
        if (session) {
            STREAM_LOG(INFO, session, stream_id_,"构建完成DATA帧");
        }
        frames.push_back(std::move(data_frame));

        if (session) {
            STREAM_LOG(INFO, session, stream_id_,"构建DATA帧完成，待发送大小: {}，当前窗口大小: {}", buffer.size(), window_size_);
        }
        if (is_last_frame) {
            response_complete_ = true;
            if (response_file_.is_open()) response_file_.close();
            if (state_ == Http2StreamState::OPEN || state_ == Http2StreamState::HALF_CLOSED_REMOTE) {
                state_ = Http2StreamState::HALF_CLOSED_LOCAL;
                // 标记流已成功处理（用于GOAWAY帧）
                if (session) {
                    session->mark_stream_processed(stream_id_);
                }
            }
            // 数据已全部发送完毕，跳出循环
            break;
        }
    }
    if (session) {
        STREAM_LOG(INFO, session, stream_id_,"返回响应帧数组");
    }
    return frames;
}

} // namespace crow
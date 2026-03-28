#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "Request.h"
#include "Response.h"
#include "Hpack.h"
#include <sstream>
#include <iostream>
#include <algorithm>
#include"Http2Frame.h"
#include"Parse.h"
#include"spdlog/spdlog.h"
#include"Http.h"

// 注意：LogMacros.h 中的宏需要 Session 的完整定义
// 但由于 Session.h 包含 Http2Stream.h，我们不能在这里包含 Session.h
// 解决方案是在 .cpp 文件中包含 Session.h，在头文件中只使用前向声明
#include"LogMacros.h"

namespace crow
{
    class Session; // 前向声明

// HTTP/2.0 流状态 (RFC 7540 Section 5.1)
enum class Http2StreamState {
    IDLE,           // 空闲：流刚创建，未收发任何数据
    RESERVED_LOCAL, // 本地保留：服务端预留流（主动推送）
    RESERVED_REMOTE,// 远程保留：客户端预留流
    OPEN,           // 打开：流可双向收发数据（正常通信状态）
    HALF_CLOSED_LOCAL,  // 本地半关闭：本方已发完数据，还能收数据
    HALF_CLOSED_REMOTE, // 远程半关闭：对方已发完数据，本方还能发数据
    CLOSED          // 关闭
};

// HTTP/2.0 流类
//作用：管理单个 HTTP/2 流的所有逻辑（状态、请求解析、响应构建、流量控制、帧处理）。
class Http2Stream : public std::enable_shared_from_this<Http2Stream> {
public:
    Http2Stream(uint32_t id, uint32_t initial_window_size = 65535)
    : stream_id_(id), window_size_(initial_window_size), 
      initial_window_size_(initial_window_size) {
        request_ = std::make_shared<Request>();
        request_->version = "HTTP/2.0"; // 标记为 HTTP/2.0 请求
    }
    
    // 获取流状态
    Http2StreamState get_state() const { return state_; }
    uint32_t get_id() const { return stream_id_; }


    /**
     *
     *  流初始状态：IDLE
        收 HEADERS 帧 → 状态变 OPEN
        两种情况：

            带 END_STREAM → request_complete_=true，状态变 HALF_CLOSED_REMOTE
            不带 END_STREAM → 继续收 DATA 帧

        收最后一个 DATA 帧 + END_STREAM → request_complete_=true，状态变 HALF_CLOSED_REMOTE
        此后：客户端再发任何请求帧 → 状态不合法 → 代码直接返回 false，帧被丢弃
     */
    // 处理 HEADERS 帧
    bool process_headers(const std::vector<uint8_t>& header_block, bool end_stream,HpackDecoder& decoder) {
        if (state_ == Http2StreamState::CLOSED) return false;
    
        // 从 IDLE 转换为 OPEN
        if (state_ == Http2StreamState::IDLE) {
            state_ = Http2StreamState::OPEN;
        }
        
        // 解码 HPACK
        std::unordered_map<std::string, std::string> headers;
        if (!decoder.decode(header_block.data(), header_block.size(), headers)) {
            std::cerr << "[HTTP/2] HPACK 解码失败, stream=" << stream_id_ << std::endl;
            return false;
        }
        
        // 解析伪头部字段
        if (!parse_pseudo_headers(headers)) {
            std::cerr << "[HTTP/2] 伪头部字段解析失败, stream=" << stream_id_ << std::endl;
            return false;
        }
        
        // 转换头部为 Request 对象
        convert_headers_to_request(headers);
        
        // 如果 END_STREAM 标志置位，请求体为空
        if (end_stream) {
            request_complete_ = true;
            if (state_ == Http2StreamState::OPEN) {
                state_ = Http2StreamState::HALF_CLOSED_REMOTE;
            }
        }
        
        return true;
    
    }
    
    // 处理 DATA 帧
    bool process_data(const std::vector<uint8_t>& data, bool end_stream) {
        if (state_ != Http2StreamState::OPEN && state_ != Http2StreamState::HALF_CLOSED_REMOTE) {
            return false;
        }
    
        // 检查流量控制
        if (data.size() > window_size_) {
            std::cerr << "[HTTP/2] 流量控制错误, stream=" << stream_id_ 
                    << ", data=" << data.size() << ", window=" << window_size_ << std::endl;
            return false;
        }
        
        // 添加到请求体
        request_body_.insert(request_body_.end(), data.begin(), data.end());
        window_size_ -= data.size(); //移动滑动窗口
        
        // 如果 END_STREAM 标志置位，请求完成
        if (end_stream) {
            request_->body.assign(reinterpret_cast<const char*>(request_body_.data()), 
                                request_body_.size());
            request_complete_ = true;
            
            if (state_ == Http2StreamState::OPEN) {
                state_ = Http2StreamState::HALF_CLOSED_REMOTE;
            }
        }
        
        return true;
    }
    
    // 获取构建的 Request 对象
    std::shared_ptr<Request> get_request() const { return request_; }
    
    // 检查流是否可读（请求已完整接收）
    bool is_request_complete() const { return request_complete_; }

    // CONTINUATION 处理辅助
    void set_pending_end_stream(bool end) { pending_end_stream_ = end; }
    bool get_pending_end_stream() const { return pending_end_stream_; }

    // 检查流是否可以向客户端发送数据（响应可发送）（每次请求消息全部处理完后就会把流设置成HALF_CLOSED_REMOTE）
    bool is_writable() const { return state_ == Http2StreamState::OPEN || 
                                      state_ == Http2StreamState::HALF_CLOSED_REMOTE; }
    
    // 设置响应
    void set_response(std::shared_ptr<Response> response) { 
        response_ = response; 
        response_complete_ = false;
    }
    
    // 获取响应帧（增量发送：每次返回当前可发送的分片，循环调用直到返回空）
   
    std::vector<std::vector<uint8_t>> get_response_frames(
        HpackEncoder& encoder, //encoder：编码器
        uint32_t connection_window_size, //连接级窗口大小
        std::shared_ptr<Session> session = nullptr, //传进来的当前会话指针
        size_t max_frames = 1  // 新增：最大帧数限制（默认1保持兼容）
    );

    // 流量控制
    uint32_t get_window_size() const { return window_size_; }

    void update_window_size(int32_t delta) {
        if (delta > 0) {
            window_size_ += delta;
            // 防止溢出
            if (window_size_ < initial_window_size_) {
                window_size_ = UINT32_MAX;
            }
        }
    }

    // 应用窗口大小差值（用于 SETTINGS_INITIAL_WINDOW_SIZE 更新）
    void apply_window_size_delta(int32_t delta) {
        // 根据 RFC 7540 Section 6.9.2，可以正负调整
        if (delta >= 0) {
            window_size_ += delta;
            // 防止溢出
            if (window_size_ < initial_window_size_) {
                window_size_ = UINT32_MAX;
            }
        } else {
            // 减少窗口大小，但不能小于0
            int64_t new_size = static_cast<int64_t>(window_size_) + delta;
            if (new_size < 0) {
                window_size_ = 0;
            } else {
                window_size_ = static_cast<uint32_t>(new_size);
            }
        }
    }

    // 关闭流
    void close(bool local_initiated) {
         state_ = Http2StreamState::CLOSED;
    }
    
private:
    // 解析伪头部字段 (:method, :path, :scheme, :authority, :status)
    bool parse_pseudo_headers(const std::unordered_map<std::string, std::string>& headers) {
        // 必须包含的伪头部字段
        bool has_method = false, has_path = false, has_scheme = false;
        
        for (const auto& [name, value] : headers) {
            if (name == ":method") {
                request_->method = get_method(const_cast<std::string&>(value));
                has_method = true;
            } else if (name == ":path") {
                request_->path = value;
                has_path = true;
            } else if (name == ":scheme") {
                // scheme 通常为 "http" 或 "https"
                has_scheme = true;
            } else if (name == ":authority") {
                // 对应 HTTP/1.1 的 Host 头部
                request_->headers["host"] = value;
            } else if (name == ":status") {
                // 响应伪头部字段，请求中不应该出现
                if (request_->method != HttpMethod::UNKNOW) {
                    return false;
                }
            }
        }
        
        // 验证必需的伪头部字段
        if (!has_method || !has_path || !has_scheme) {
            std::cerr << "[HTTP/2] 缺少必需的伪头部字段" << std::endl;
            return false;
        }
        
        return true;
    }
    
    // 转换 HTTP/2.0 头部为 HTTP/1.1 格式
    void convert_headers_to_request(const std::unordered_map<std::string, std::string>& headers) {
        for (const auto& [name, value] : headers) {
            // 跳过伪头部字段
            if (name[0] == ':') continue;
            
            request_->headers[name] = value;
        }
        
        // 处理 Content-Length
        auto it = request_->headers.find("content-length");
        if (it != request_->headers.end()) {
            try {
                size_t content_length = std::stoul(it->second);
                request_body_.reserve(content_length);
            }
            catch (...) {
                // 忽略转换错误
            }
        }
    }
    
    // 构建 HEADERS 帧
    std::vector<uint8_t> build_headers_frame(HpackEncoder& encoder,
        const std::unordered_map<std::string, std::string>& headers,
        bool end_stream) {

       

        // 编码头部
        std::vector<uint8_t> header_block;
        // 首先编码伪头部字段（以':'开头），以符合 HTTP/2 规范
        for (const auto& [name, value] : headers) {
            if (!name.empty() && name[0] == ':') {
                auto encoded = encoder.encode(name, value);
                header_block.insert(header_block.end(), encoded.begin(), encoded.end());
            }
        }
        // 然后编码普通头部字段
        for (const auto& [name, value] : headers) {
            if (name.empty() || name[0] != ':') {
                auto encoded = encoder.encode(name, value);
                header_block.insert(header_block.end(), encoded.begin(), encoded.end());
            }
        }
        
        // 构建帧
        Http2FrameHeader header;
        header.length = header_block.size();
        header.type = static_cast<uint8_t>(Http2FrameType::HEADERS);
        //判断是不是这个流都了散结束了（即没有响应体）
        header.flags = end_stream ? static_cast<uint8_t>(Http2FrameFlag::END_STREAM) : 0;
        //将头部结束标志加上
        header.flags |= static_cast<uint8_t>(Http2FrameFlag::END_HEADERS);
        header.stream_id = stream_id_;
        header.reserved = false;

        //这个函数返回的 HTTP/2 HEADERS 帧，
        //等价于 HTTP / 1.1 里的「响应行 + 全部响应头」，是 HTTP / 2 协议中传输响应头的标准格式。
        std::vector<uint8_t> frame; //创建一个头部帧
        frame.resize(Http2FrameHeader::SIZE + header.length);
        header.serialize(frame.data()); //序列化，将头部内容全部序列化到帧中
        //然后再加入编码
        std::copy(header_block.begin(), header_block.end(), frame.begin() + Http2FrameHeader::SIZE);

        
        return frame;

    }
    
    // 构建 DATA 帧
    std::vector<uint8_t> build_data_frame(const std::vector<uint8_t>& data, bool end_stream) {
        Http2FrameHeader header;
        header.length = data.size();
        header.type = static_cast<uint8_t>(Http2FrameType::DATA); //标志
        header.flags = end_stream ? static_cast<uint8_t>(Http2FrameFlag::END_STREAM) : 0;
        header.stream_id = stream_id_;
        header.reserved = false;
        
        std::vector<uint8_t> frame;
        //将数据和帧头塞进帧中返回
        frame.resize(Http2FrameHeader::SIZE + header.length);
        header.serialize(frame.data());
        std::copy(data.begin(), data.end(), frame.begin() + Http2FrameHeader::SIZE);
        
        return frame;
    }

    // 流唯一 ID（HTTP/2 规定：客户端发起流为奇数，服务端为偶数）；
    uint32_t stream_id_;
    //当前流状态（默认 IDLE）；
    Http2StreamState state_ = Http2StreamState::IDLE;

    //HTTP 请求 / 响应对象（兼容 HTTP/1.1 格式）
    std::shared_ptr<Request> request_;
    std::shared_ptr<Response> response_;
    
    // 请求数据
    std::vector<uint8_t> request_body_; //请求体二进制数据；
    //客户端的请求数据（请求头 + 请求体）已经全部发送完毕，不会再发送任何请求数据了
    bool request_complete_ = false;
    bool pending_end_stream_ = false; // 用于 CONTINUATION 序列
    
    // 响应状态
    bool response_complete_ = false; 
    size_t response_sent_ = 0; //已发送的响应大小
    bool headers_sent_ = false;        // 头部帧是否已发送

    // 流量控制
    uint32_t window_size_; //流量控制窗口大小（限制单次数据传输量）；
    uint32_t initial_window_size_;
    
    //内存中小文件
    std::vector<uint8_t> response_data_; // 内存中的响应数据


    // 大文件发送专用
    std::ifstream response_file_;       // 文件句柄（流式读取）
    size_t response_file_size_ = 0;    // 文件总大小


    

    // HTTP/2 标准常量
    static constexpr size_t MAX_HTTP2_FRAME_SIZE = 16384; // 16KB，协议默认最大帧载荷

};

// HTTP/2.0 流管理器
class Http2StreamManager {
public:
    Http2StreamManager(size_t max_concurrent_streams = 100) :
        max_concurrent_streams_(max_concurrent_streams) {}

private:
    std::unordered_map<uint32_t, std::shared_ptr<Http2Stream>> streams_;
    size_t max_concurrent_streams_;
    uint32_t last_stream_id_ = 0; //最后创建的流id
    uint32_t last_processed_stream_id_ = 0; //最后成功处理的流ID（用于GOAWAY帧）

public:

    // 创建新流
    std::shared_ptr<Http2Stream> create_stream(uint32_t stream_id) {
        if (stream_id % 2 == 0) {
            // 客户端发起的流必须是奇数
            return nullptr;
        }

        if (streams_.size() >= max_concurrent_streams_) {
            return nullptr;
        }

        auto stream = std::make_shared<Http2Stream>(stream_id);
        streams_[stream_id] = stream;
        //记录最后创建的流id
        last_stream_id_ = std::max(last_stream_id_, stream_id);

        return stream;
    }

    // 获取流
    std::shared_ptr<Http2Stream> get_stream(uint32_t stream_id) {

        auto it = streams_.find(stream_id);
        if (it != streams_.end()) {
            return it->second;
        }
        SPDLOG_INFO("[Http2StreamManager] 没有这个流，ID为 {}", stream_id);
        return nullptr;
    }

    // 移除流
    void remove_stream(uint32_t stream_id) {
        streams_.erase(stream_id);
    }

    // 检查流是否存在，收到非法流 ID 的帧时，直接丢弃
    bool has_stream(uint32_t stream_id) const {
        return streams_.find(stream_id) != streams_.end();
    }

    // 获取活跃流数量
    size_t active_streams() const { return streams_.size(); }

    // 获取所有活跃流 ID
    std::vector<uint32_t> get_active_stream_ids() const {
        std::vector<uint32_t> ids;
        for (const auto& [id, stream] : streams_) {
            ids.push_back(id);
        }
        return ids;
    }

    // 获取所有流对象的引用（用于批量操作）
    std::unordered_map<uint32_t, std::shared_ptr<Http2Stream>>& get_all_streams() {
        return streams_;
    }

    // 获取最大并发流数
    size_t max_concurrent_streams() const { return max_concurrent_streams_; }

    // 设置最大并发流数
    void set_max_concurrent_streams(size_t max) { max_concurrent_streams_ = max; }


    // 清理关闭的流
    void cleanup_closed_streams() {
        for (auto it = streams_.begin(); it != streams_.end(); ) {
            if (it->second->get_state() == Http2StreamState::CLOSED) {
                // 更新最后处理的流ID（保守估计：关闭的流至少已开始处理）
                if (it->first > last_processed_stream_id_) {
                    last_processed_stream_id_ = it->first;
                }
                it = streams_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // 获取最后处理的流ID（用于GOAWAY帧）
    uint32_t get_last_processed_stream_id() const { return last_processed_stream_id_; }

    // 手动更新最后处理的流ID（当流成功完成响应时调用）
    void update_last_processed_stream_id(uint32_t stream_id) {
        if (stream_id > last_processed_stream_id_) {
            last_processed_stream_id_ = stream_id;
        }
    }
};

} // namespace crow

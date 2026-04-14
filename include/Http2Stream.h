/**
 * @file Http2Stream.h
 * @brief HTTP/2 流管理
 * 
 * 该文件定义了 HTTP/2 流和流管理器类，实现：
 * - 流状态机管理（IDLE、OPEN、HALF_CLOSED、CLOSED 等状态）
 * - 头部解析和请求构建
 * - 响应帧生成
 * - 流量控制窗口管理
 * - 多路复用流的并发管理
 */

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
#include <fstream>
#include "Http2Frame.h"
#include "Parse.h"
#include "Http.h"

namespace crow
{
    class Session;

    /**
     * @brief HTTP/2 流状态枚举
     * 
     * 定义 HTTP/2 流的生命周期状态，符合 HTTP/2 协议规范。
     */
    enum class Http2StreamState {
        IDLE,               ///< 空闲状态：流已创建但未使用
        RESERVED_LOCAL,     ///< 本地预留：服务器已预留流用于推送
        RESERVED_REMOTE,    ///< 远程预留：客户端已预留流
        OPEN,               ///< 打开状态：双向可传输数据
        HALF_CLOSED_LOCAL,  ///< 本地半关闭：服务器已发送 END_STREAM
        HALF_CLOSED_REMOTE, ///< 远程半关闭：客户端已发送 END_STREAM
        CLOSED              ///< 关闭状态：流已终止
    };

    /**
     * @brief HTTP/2 流类
     * 
     * 表示单个 HTTP/2 流，管理流的状态、请求/响应数据、流量控制窗口。
     */
    class Http2Stream : public std::enable_shared_from_this<Http2Stream> {
    public:
      
        // 待处理的头部块（用于处理 HEADERS + CONTINUATION 帧）
        std::vector<uint8_t> pending_header_block_;  ///< 待处理的头部块
        bool has_pending_headers_ = false;           ///< 是否有待处理的头部

        static constexpr size_t MAX_HTTP2_FRAME_SIZE = 16384; ///< 最大帧大小
        static constexpr size_t MAX_REQUEST_BODY_SIZE = 64 * 1024; ///< 最大请求体缓冲区大小（64KB）
        static constexpr size_t TOTAL_MAX_ALLOWED = 1024 * 1024; ///< 总内存限制（1MB）

        
        /**
         * @brief 构造函数
         * @param id 流 ID
         * @param initial_window_size 初始流量控制窗口大小（默认 65535）
         */
        Http2Stream(uint32_t id, uint32_t initial_window_size = 65535)
        : stream_id_(id), recv_window_size_(initial_window_size), 
          send_window_size_(initial_window_size),
          initial_window_size_(initial_window_size) {
            request_ = std::make_shared<Request>();
            request_->version = "HTTP/2.0";
        }

        /**
         * @brief 获取流状态
         * @return 当前流状态
         */
        Http2StreamState get_state() const { return state_; }

        /**
         * @brief 获取流 ID
         * @return 流 ID
         */
        uint32_t get_id() const { return stream_id_; }

        /**
         * @brief 处理头部块
         * 
         * 使用 HPACK 解码器解析头部块，更新请求对象。
         * @param header_block HPACK 编码的头部块
         * @param end_stream 是否是最后一块数据
         * @param decoder HPACK 解码器
         * @return 处理成功返回 true
         */
        bool process_headers(const std::vector<uint8_t>& header_block, bool end_stream, HpackDecoder& decoder);

        /**
         * @brief 处理数据帧
         * 
         * 将数据追加到请求体，处理 END_STREAM 标志。
         * @param data 数据内容
         * @param end_stream 是否是最后一块数据
         * @return 处理成功返回 true
         */
        bool process_data(const std::vector<uint8_t>& data, bool end_stream);

        /**
         * @brief 获取请求对象
         * @return 请求对象指针
         */
        std::shared_ptr<Request> get_request() const { return request_; }

        /**
         * @brief 检查请求是否完整
         * @return 请求完整返回 true
         */
        bool is_request_complete() const { return request_complete_; }

        /**
         * @brief 设置待处理的 END_STREAM 标志
         * @param end 是否结束流
         */
        void set_pending_end_stream(bool end) { pending_end_stream_ = end; }

        /**
         * @brief 获取待处理的 END_STREAM 标志
         * @return 是否有待处理的 END_STREAM
         */
        bool get_pending_end_stream() const { return pending_end_stream_; }

        /**
         * @brief 检查流是否可写
         * @return 可写返回 true
         */
        bool is_writable() const { return state_ == Http2StreamState::OPEN || 
                                          state_ == Http2StreamState::HALF_CLOSED_REMOTE; }

        /**
         * @brief 设置响应对象
         * @param response 响应对象指针
         */
        void set_response(std::shared_ptr<Response> response) { 
            response_ = response; 
            response_complete_ = false; 
        }
        
        /**
         * @brief 获取未消费的数据大小
         * @return 未消费的数据大小
         */
        size_t get_unconsumed_size() const { return unconsumed_data_; }
        
        /**
         * @brief 重置未消费的数据大小
         */
        void reset_unconsumed() { unconsumed_data_ = 0; }
        
        /**
         * @brief 消费数据
         * @param size 消费的数据大小
         */
        void consume(size_t size) {
            if (size <= unconsumed_data_) {
                unconsumed_data_ -= size;
            }
            consumed_since_last_update_ += size;
        }
        
        /**
         * @brief 获取累积消费大小
         * @return 累积消费大小
         */
        uint32_t get_consumed_since_last_update() const { return consumed_since_last_update_; }
        
        /**
         * @brief 重置累积消费大小
         */
        void reset_consumed_since_last_update() { consumed_since_last_update_ = 0; }
        
        
        
        /**
         * @brief 获取接收窗口大小
         * @return 接收窗口大小
         */
        uint32_t get_recv_window_size() const { return recv_window_size_; }

        /**
         * @brief 获取发送窗口大小
         * @return 发送窗口大小
         */
        uint32_t get_send_window_size() const { return send_window_size_; }

        /**
         * @brief 增加接收窗口大小
         * @param delta 增量
         */
        void add_recv_window_size(uint32_t delta) {
            recv_window_size_ += delta;
        }

        /**
         * @brief 增加发送窗口大小
         * @param delta 增量
         */
        void add_send_window_size(uint32_t delta) {
            send_window_size_ += delta;
        }
        
        /**
         * @brief 获取响应帧
         * 
         * 根据响应内容生成 HTTP/2 帧序列。
         * @param encoder HPACK 编码器
         * @param connection_window_size 连接级窗口大小
         * @param session 会话对象（可选）
         * @param max_frames 最大生成帧数
         * @return 帧序列
         */
        std::vector<std::vector<uint8_t>> get_response_frames(
            HpackEncoder& encoder,
            uint32_t connection_window_size,
            std::shared_ptr<Session> session = nullptr,
            size_t max_frames = 1
        );

        /**
         * @brief 获取实际发送的数据字节数（用于减少连接级发送窗口）
         * @return 最后一次调用 get_response_frames 发送的 DATA 字节数
         */
        size_t get_last_sent_data_size() const { return last_sent_data_size_; }

        /**
         * @brief 重置最后发送的数据字节数
         */
        void reset_last_sent_data_size() { last_sent_data_size_ = 0; }
        
        /**
         * @brief 检查是否有数据待发送
         * @return 有数据待发送返回 true
         */
        bool has_data_to_send() const {
            return response_ && !response_complete_ && 
                   (headers_sent_ || !response_->body.empty() || response_file_.is_open());
        }
        
    private:

        /**
         * @brief 关闭流
         * @param local_initiated 是否由本地发起关闭
         */
        void close(bool local_initiated) {
             state_ = Http2StreamState::CLOSED;
        }

    private:
        /**
         * @brief 解析伪头部
         * 
         * 解析 :method, :path, :authority, :scheme 等伪头部字段。
         * @param headers 头部映射
         * @return 解析成功返回 true
         */
        bool parse_pseudo_headers(const std::unordered_map<std::string, std::string>& headers);

        /**
         * @brief 将头部转换为请求对象
         * @param headers 头部映射
         */
        void convert_headers_to_request(const std::unordered_map<std::string, std::string>& headers);

        /**
         * @brief 构建 HEADERS 帧
         * @param encoder HPACK 编码器
         * @param headers 头部映射
         * @param end_stream 是否结束流
         * @return 序列化的帧数据
         */
        std::vector<uint8_t> build_headers_frame(HpackEncoder& encoder,
            const std::unordered_map<std::string, std::string>& headers,
            bool end_stream);

        /**
         * @brief 构建 DATA 帧
         * @param data 数据内容
         * @param end_stream 是否结束流
         * @return 序列化的帧数据
         */
        std::vector<uint8_t> build_data_frame(const std::vector<uint8_t>& data, bool end_stream);

        uint32_t stream_id_;                    ///< 流 ID
        Http2StreamState state_ = Http2StreamState::IDLE;  ///< 流状态

        std::shared_ptr<Request> request_;       ///< 请求对象
        std::shared_ptr<Response> response_;    ///< 响应对象

        std::vector<uint8_t> request_body_;     ///< 请求体数据
        size_t unconsumed_data_ = 0;            ///< 未消费的数据大小
        uint32_t consumed_since_last_update_ = 0; ///< 上次窗口更新后的累积消费大小
        friend class Http2Handler;
        bool request_complete_ = false;         ///< 请求是否完整
        bool pending_end_stream_ = false;       ///< 待处理的 END_STREAM 标志

        bool response_complete_ = false;        ///< 响应是否完整
        size_t response_sent_ = 0;              ///< 已发送的响应字节数
        bool headers_sent_ = false;             ///< 头部是否已发送

        uint32_t recv_window_size_;             ///< 接收窗口大小（本端还能收多少）
        uint32_t send_window_size_;             ///< 发送窗口大小（本端还能发多少）
        uint32_t initial_window_size_;          ///< 初始窗口大小

        std::vector<uint8_t> response_data_;    ///< 响应数据缓冲区

        std::ifstream response_file_;           ///< 响应文件流
        size_t response_file_size_ = 0;         ///< 响应文件大小
        size_t last_sent_data_size_ = 0;       ///< 最后一次发送的 DATA 字节数

    };

    /**
     * @brief HTTP/2 流管理器
     * 
     * 管理所有 HTTP/2 流的生命周期，实现并发控制和流查找。
     */
    class Http2StreamManager {
    public:
        /**
         * @brief 构造函数
         * @param max_concurrent_streams 最大并发流数（默认 100）
         */
        Http2StreamManager(size_t max_concurrent_streams = 100) :
            max_concurrent_streams_(max_concurrent_streams) {}

    private:
        std::unordered_map<uint32_t, std::shared_ptr<Http2Stream>> streams_;  ///< 流映射表
        size_t max_concurrent_streams_;       ///< 最大并发流数
        uint32_t last_stream_id_ = 0;         ///< 最后创建的流 ID
        uint32_t last_processed_stream_id_ = 0;///< 最后处理的流 ID

    public:
        /**
         * @brief 创建新流
         * @param stream_id 流 ID
         * @return 流对象指针（创建失败返回 nullptr）
         */
        std::shared_ptr<Http2Stream> create_stream(uint32_t stream_id);

        /**
         * @brief 获取流
         * @param stream_id 流 ID
         * @return 流对象指针（不存在返回 nullptr）
         */
        std::shared_ptr<Http2Stream> get_stream(uint32_t stream_id);

        /**
         * @brief 移除流
         * @param stream_id 流 ID
         */
        void remove_stream(uint32_t stream_id);

        /**
         * @brief 检查流是否存在
         * @param stream_id 流 ID
         * @return 存在返回 true
         */
        bool has_stream(uint32_t stream_id) const {
            return streams_.find(stream_id) != streams_.end();
        }

        /**
         * @brief 获取活跃流数量
         * @return 活跃流数量
         */
        size_t active_streams() const { return streams_.size(); }

        /**
         * @brief 获取所有活跃流 ID
         * @return 流 ID 列表
         */
        std::vector<uint32_t> get_active_stream_ids() const {
            std::vector<uint32_t> ids;
            for (const auto& [id, stream] : streams_) {
                ids.push_back(id);
            }
            return ids;
        }

        /**
         * @brief 获取所有流
         * @return 流映射表引用
         */
        std::unordered_map<uint32_t, std::shared_ptr<Http2Stream>>& get_all_streams() {
            return streams_;
        }

        /**
         * @brief 获取最大并发流数
         * @return 最大并发流数
         */
        size_t max_concurrent_streams() const { return max_concurrent_streams_; }

        /**
         * @brief 设置最大并发流数
         * @param max 最大并发流数
         */
        void set_max_concurrent_streams(size_t max) { max_concurrent_streams_ = max; }

        /**
         * @brief 清理已关闭的流
         */
        void cleanup_closed_streams();

        /**
         * @brief 获取最后处理的流 ID
         * @return 最后处理的流 ID
         */
        uint32_t get_last_processed_stream_id() const { return last_processed_stream_id_; }

        /**
         * @brief 更新最后处理的流 ID
         * @param stream_id 流 ID
         */
        void update_last_processed_stream_id(uint32_t stream_id) {
            if (stream_id > last_processed_stream_id_) {
                last_processed_stream_id_ = stream_id;
            }
        }
    };

} // namespace crow
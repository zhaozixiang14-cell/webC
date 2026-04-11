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
        /**
         * @brief 构造函数
         * @param id 流 ID
         * @param initial_window_size 初始流量控制窗口大小（默认 65535）
         */
        Http2Stream(uint32_t id, uint32_t initial_window_size = 65535)
        : stream_id_(id), window_size_(initial_window_size), 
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
         * @brief 获取当前窗口大小
         * @return 窗口大小
         */
        uint32_t get_window_size() const { return window_size_; }

        /**
         * @brief 更新窗口大小（增加）
         * @param delta 增量
         */
        void update_window_size(int32_t delta) {
            if (delta > 0) {
                window_size_ += delta;
                if (window_size_ < initial_window_size_) {
                    window_size_ = UINT32_MAX;
                }
            }
        }

        /**
         * @brief 应用窗口大小变化（可增可减）
         * @param delta 变化量（正数增加，负数减少）
         */
        void apply_window_size_delta(int32_t delta) {
            if (delta >= 0) {
                window_size_ += delta;
                if (window_size_ < initial_window_size_) {
                    window_size_ = UINT32_MAX;
                }
            } else {
                int64_t new_size = static_cast<int64_t>(window_size_) + delta;
                if (new_size < 0) {
                    window_size_ = 0;
                } else {
                    window_size_ = static_cast<uint32_t>(new_size);
                }
            }
        }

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
        bool request_complete_ = false;         ///< 请求是否完整
        bool pending_end_stream_ = false;       ///< 待处理的 END_STREAM 标志

        bool response_complete_ = false;        ///< 响应是否完整
        size_t response_sent_ = 0;              ///< 已发送的响应字节数
        bool headers_sent_ = false;             ///< 头部是否已发送

        uint32_t window_size_;                  ///< 当前窗口大小
        uint32_t initial_window_size_;          ///< 初始窗口大小

        std::vector<uint8_t> response_data_;    ///< 响应数据缓冲区

        std::ifstream response_file_;           ///< 响应文件流
        size_t response_file_size_ = 0;         ///< 响应文件大小

        static constexpr size_t MAX_HTTP2_FRAME_SIZE = 16384;  ///< 最大帧大小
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
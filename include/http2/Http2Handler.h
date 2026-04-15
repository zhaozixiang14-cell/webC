/**
 * @file Http2Handler.h
 * @brief HTTP/2 协议处理器
 * 
 * 该文件定义了 HTTP/2 协议的处理器类，实现 HTTP/2 的完整协议栈，包括：
 * - 多路复用流管理
 * - HPACK 头部压缩/解压
 * - 流量控制
 * - 帧解析和处理
 * - 连接和流状态管理
 */

#pragma once
#include "../ProtocolHandler.h"
#include "../Http2Frame.h"
#include "../Http2Stream.h"
#include "../Hpack.h"
#include <asio/ssl.hpp>
#include <deque>
#include <unordered_set>
#include <mutex>
#include <atomic>

namespace crow {

class Session;

namespace http2 {

/**
 * @brief HTTP/2 协议处理器类
 * 
 * 实现 HTTP/2 协议的核心功能，包括：
 * - 连接建立和握手（发送/接收 SETTINGS 帧）
 * - 帧解析和分发
 * - 流的创建和管理
 * - 头部压缩（HPACK）
 * - 流量控制
 * - 错误处理
 */
class Http2Handler : public ProtocolHandler {
public:
    /**
     * @brief 构造函数
     * @param session 会话对象指针
     * @param router 路由管理器引用
     * @param middlewares 中间件列表
     */
    Http2Handler(std::shared_ptr<Session> session, Route& router, 
                 std::vector<std::shared_ptr<IMiddleware>> middlewares);
    
    /**
     * @brief 启动协议处理
     * 
     * 发送 HTTP/2 连接前置帧（SETTINGS）并开始读取客户端帧。
     */
    void start() override;

    /**
     * @brief 处理 HTTP 请求
     * 
     * 注意：HTTP/2 使用基于流的异步处理，此方法在 HTTP/2 上下文中不使用。
     * 实际请求处理通过 handle_http2_request 方法进行。
     * @param req HTTP 请求对象
     * @param res HTTP 响应对象
     */
    void handle_request(Request& req, Response& res) override;

    /**
     * @brief 发送 HTTP 响应
     * 
     * 注意：HTTP/2 使用基于流的异步处理，此方法在 HTTP/2 上下文中不使用。
     * 实际响应发送通过 send_http2_response 方法进行。
     * @param res HTTP 响应对象
     */
    void send_response(Response& res) override;

    /**
     * @brief 关闭连接
     * 
     * 发送 GOAWAY 帧并关闭底层 socket。
     */
    void close() override;

private:
    /**
     * @brief 执行 HTTP/2 握手
     * 
     * 接收并验证客户端发送的 HTTP/2 连接前言（Connection Preface），
     * 验证通过后发送服务器 SETTINGS 帧。
     */
    void do_handshake();
    
    /**
     * @brief 验证 HTTP/2 连接前言
     * 
     * 检查收到的数据是否是有效的 HTTP/2 客户端前言。
     * @param data 数据指针
     * @param length 数据长度
     * @return 是有效前言返回 true
     */
    static bool is_preface(const uint8_t* data, size_t length);
    
    static constexpr size_t PREFACE_LENGTH = 24;  ///< HTTP/2 前言长度
    static const char* CLIENT_PREFACE;            ///< HTTP/2 客户端前言字符串

    /**
     * @brief 异步读取 HTTP/2 帧
     * 
     * 读取帧头部，解析帧长度后读取完整帧内容。
     */
    void do_read_frame();

    /**
     * @brief 处理 HEADERS 帧
     * 
     * 解析头部块，更新流状态，触发请求处理。
     * @param frame HEADERS 帧
     */
    void process_headers_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 处理 DATA 帧
     * 
     * 将数据追加到流的请求体，处理 END_STREAM 标志。
     * @param frame DATA 帧
     */
    void process_data_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 处理 CONTINUATION 帧
     * 
     * 处理跨帧的头部块延续。
     * @param frame CONTINUATION 帧
     */
    void process_continuation_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 处理 RST_STREAM 帧
     * 
     * 处理流重置请求，关闭指定流。
     * @param frame RST_STREAM 帧
     */
    void process_rst_stream_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 处理 HTTP/2 帧
     * 
     * 根据帧类型分发到对应的处理方法。
     * @param frame HTTP/2 帧
     */
    void process_http2_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 发送 SETTINGS 帧
     * 
     * 发送服务器端的连接配置参数。
     */
    void send_settings();

    /**
     * @brief 处理错误
     * 
     * 设置关闭标志并清理资源。
     * @param self 会话自身引用（防止悬空指针）
     */
    void handle_error(std::shared_ptr<Session> self = nullptr);

    /**
     * @brief 处理 SETTINGS 帧
     * 
     * 解析客户端的 SETTINGS 参数，发送 SETTINGS ACK。
     * @param frame SETTINGS 帧
     */
    void process_settings_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 处理 HTTP/2 请求（基于流）
     * 
     * 执行中间件链、路由匹配和业务处理。
     * @param stream HTTP/2 流对象
     */
    void handle_http2_request(std::shared_ptr<Http2Stream> stream);

    /**
     * @brief 发送 HTTP/2 响应
     * 
     * 将响应转换为帧并加入发送队列。
     * @param stream HTTP/2 流对象
     */
    void send_http2_response(std::shared_ptr<Http2Stream> stream);

    /**
     * @brief 处理发送队列中的下一个帧
     * 
     * 异步发送队列中的帧，实现流量控制。
     */
    void do_http2_write_next();

    /**
     * @brief 将帧加入控制队列
     * 
     * 线程安全地将帧添加到发送队列。
     * @param frame 帧数据
     */
    void enqueue_control_frame(std::vector<uint8_t> frame);

    /**
     * @brief 发送 SETTINGS ACK 帧
     * 
     * 确认收到客户端的 SETTINGS 帧。
     */
    void send_settings_ack();
    
    /**
     * @brief 处理 WINDOW_UPDATE 帧
     * 
     * 更新流或连接的窗口大小，实现流量控制。
     * @param frame WINDOW_UPDATE 帧
     */
    void process_window_update_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 处理 PING 帧
     * 
     * 响应 PING 请求，发送 PING ACK。
     * @param frame PING 帧
     */
    void process_ping_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 处理 GOAWAY 帧
     * 
     * 收到 GOAWAY 后关闭连接。
     * @param frame GOAWAY 帧
     */
    void process_goaway_frame(std::unique_ptr<Http2Frame> frame);

    /**
     * @brief 发送 PING ACK 帧
     * @param opaque_data 客户端发送的不透明数据（原样返回）
     */
    void send_ping_ack(const std::vector<uint8_t>& opaque_data);

    /**
     * @brief 发送 GOAWAY 帧
     * 
     * 通知客户端即将关闭连接，拒绝新流。
     * @param error_code 错误码
     * @param last_stream_id 最后处理的流 ID
     * @param debug_data 调试信息
     */
    void send_goaway(uint32_t error_code, uint32_t last_stream_id = 0,
                     const std::string& debug_data = "");

    /**
     * @brief 发送 RST_STREAM 帧
     * 
     * 重置指定的流。
     * @param stream_id 流 ID
     * @param error_code 错误码
     */
    void send_rst_stream(uint32_t stream_id, uint32_t error_code);
    
    /**
     * @brief 发送 WINDOW_UPDATE 帧
     * 
     * 更新流或连接的窗口大小，实现流量控制。
     * @param stream_id 流 ID（0 表示连接级）
     * @param increment 窗口大小增量
     */
    void send_window_update(uint32_t stream_id, uint32_t increment);

    /**
     * @brief 唤醒所有待发送的流
     * 
     * 当连接级窗口更新时，唤醒所有因为窗口不足而被挂起的流。
     */
    void wakeup_all_pending_streams();

    /**
     * @brief 检查流是否已在发送队列中
     * @param stream_id 流 ID
     * @return 已在队列中返回 true
     */
    bool is_stream_in_queue(uint32_t stream_id) const {
        return streams_in_queue_.find(stream_id) != streams_in_queue_.end();
    }

    /**
     * @brief HTTP/2 错误码枚举
     * 
     * 定义 HTTP/2 协议规范中的标准错误码。
     */
    enum class ErrorCode : uint32_t {
        NO_ERROR = 0x0,           ///< 无错误
        PROTOCOL_ERROR = 0x1,     ///< 协议错误
        INTERNAL_ERROR = 0x2,     ///< 内部错误
        FLOW_CONTROL_ERROR = 0x3, ///< 流量控制错误
        SETTINGS_TIMEOUT = 0x4,   ///< 设置超时
        STREAM_CLOSED = 0x5,      ///< 流已关闭
        FRAME_SIZE_ERROR = 0x6,   ///< 帧大小错误
        REFUSED_STREAM = 0x7,     ///< 拒绝流
        CANCEL = 0x8,             ///< 取消
        COMPRESSION_ERROR = 0x9,  ///< 压缩错误
        CONNECT_ERROR = 0xA,      ///< 连接错误
        ENHANCE_YOUR_CALM = 0xB,  ///< 减缓速率
        INADEQUATE_SECURITY = 0xC,///< 安全性不足
        HTTP_1_1_REQUIRED = 0xD   ///< 需要 HTTP/1.1
    };

    std::shared_ptr<Session> session_;                     ///< 会话对象
    Route& router_;                                        ///< 路由管理器
    std::vector<std::shared_ptr<IMiddleware>> middlewares_;///< 中间件列表
    
    std::vector<uint8_t> read_buffer_;                     ///< 读取缓冲区
    std::unique_ptr<Http2Frame> current_frame_;            ///< 当前正在解析的帧
    size_t frame_bytes_needed_ = 0;                        ///< 还需读取的字节数
    
    std::unique_ptr<Http2StreamManager> stream_manager_;   ///< 流管理器
    HpackEncoder hpack_encoder_;                           ///< HPACK 编码器
    HpackDecoder hpack_decoder_;                           ///< HPACK 解码器
    
    std::mutex control_queue_mutex_;                        ///< 控制帧队列互斥锁
    std::deque<std::vector<uint8_t>> control_queue_; ///< 控制帧发送队列
    std::mutex data_queue_mutex_;                        ///< 数据帧队列互斥锁
    std::deque<std::vector<uint8_t>> data_queue_; ///< 数据帧发送队列                       /// 
    std::deque<uint32_t> ready_streams_;                   ///< 准备发送的流队列
    std::unordered_set<uint32_t> streams_in_queue_;        ///< 已在队列中的流
    bool write_in_progress_ = false;                       ///< 是否正在写入
    std::atomic<bool> is_closing_{false};
    
    uint32_t connection_recv_window_size_ = 65535;        ///< 连接级接收窗口大小（本端还能收多少）
    uint32_t connection_send_window_size_ = 65535;         ///< 连接级发送窗口大小（本端还能发多少）
    uint32_t initial_window_size_ = 65535;                 ///< 初始流窗口大小
    uint32_t max_concurrent_streams_ = 100;                ///< 最大并发流数
    uint32_t max_frame_size_ = 16384;                      ///< 最大帧大小
    uint32_t max_header_list_size_ = 8192;                 ///< 最大头部列表大小
};

} // namespace http2
} // namespace crow
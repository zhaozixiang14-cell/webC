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

class Http2Handler : public ProtocolHandler {
public:
    Http2Handler(std::shared_ptr<Session> session, Route& router, 
                 std::vector<std::shared_ptr<IMiddleware>> middlewares);
    
    void start() override;
    void handle_request(Request& req, Response& res) override;
    void send_response(Response& res) override;
    void close() override;

private:
    void do_handshake();
    void do_read_frame();
    void process_headers_frame(std::unique_ptr<Http2Frame> frame);
    void process_data_frame(std::unique_ptr<Http2Frame> frame);
    void process_continuation_frame(std::unique_ptr<Http2Frame> frame);
    void process_rst_stream_frame(std::unique_ptr<Http2Frame> frame);
    void process_http2_frame(std::unique_ptr<Http2Frame> frame);
    void send_settings();
    void handle_error(std::shared_ptr<Session> self = nullptr);
    void process_settings_frame(std::unique_ptr<Http2Frame> frame);
    void handle_http2_request(std::shared_ptr<Http2Stream> stream);
    void send_http2_response(std::shared_ptr<Http2Stream> stream);
    void do_http2_write_next();
    void enqueue_control_frame(std::vector<uint8_t> frame);
    void send_settings_ack();
    
    void process_window_update_frame(std::unique_ptr<Http2Frame> frame);
    void process_ping_frame(std::unique_ptr<Http2Frame> frame);
    void process_goaway_frame(std::unique_ptr<Http2Frame> frame);
    void send_ping_ack(const std::vector<uint8_t>& opaque_data);
    void send_goaway(uint32_t error_code, uint32_t last_stream_id = 0,
                     const std::string& debug_data = "");
    void send_rst_stream(uint32_t stream_id, uint32_t error_code);

    enum class ErrorCode : uint32_t {
        NO_ERROR = 0x0,
        PROTOCOL_ERROR = 0x1,
        INTERNAL_ERROR = 0x2,
        FLOW_CONTROL_ERROR = 0x3,
        SETTINGS_TIMEOUT = 0x4,
        STREAM_CLOSED = 0x5,
        FRAME_SIZE_ERROR = 0x6,
        REFUSED_STREAM = 0x7,
        CANCEL = 0x8,
        COMPRESSION_ERROR = 0x9,
        CONNECT_ERROR = 0xA,
        ENHANCE_YOUR_CALM = 0xB,
        INADEQUATE_SECURITY = 0xC,
        HTTP_1_1_REQUIRED = 0xD
    };

    std::shared_ptr<Session> session_;
    Route& router_;
    std::vector<std::shared_ptr<IMiddleware>> middlewares_;
    
    std::vector<uint8_t> read_buffer_;
    std::unique_ptr<Http2Frame> current_frame_;
    size_t frame_bytes_needed_ = 0;
    
    std::unique_ptr<Http2StreamManager> stream_manager_;
    HpackEncoder hpack_encoder_;
    HpackDecoder hpack_decoder_;
    std::mutex hpack_encode_mutex_;
    
    std::deque<std::vector<uint8_t>> control_queue_;
    std::deque<uint32_t> ready_streams_;
    std::unordered_set<uint32_t> streams_in_queue_;
    bool write_in_progress_ = false;
    std::atomic<bool> is_closing_{false};
    
    uint32_t pending_headers_stream_id_ = 0;
    std::vector<uint8_t> pending_headers_block_;
    
    uint32_t connection_window_size_ = 65535;
    uint32_t initial_window_size_ = 65535;
};

} // namespace http2
} // namespace crow
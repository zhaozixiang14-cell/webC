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

enum class Http2StreamState {
    IDLE,
    RESERVED_LOCAL,
    RESERVED_REMOTE,
    OPEN,
    HALF_CLOSED_LOCAL,
    HALF_CLOSED_REMOTE,
    CLOSED
};

class Http2Stream : public std::enable_shared_from_this<Http2Stream> {
public:
    Http2Stream(uint32_t id, uint32_t initial_window_size = 65535)
    : stream_id_(id), window_size_(initial_window_size), 
      initial_window_size_(initial_window_size) {
        request_ = std::make_shared<Request>();
        request_->version = "HTTP/2.0";
    }

    Http2StreamState get_state() const { return state_; }
    uint32_t get_id() const { return stream_id_; }

    bool process_headers(const std::vector<uint8_t>& header_block, bool end_stream, HpackDecoder& decoder);

    bool process_data(const std::vector<uint8_t>& data, bool end_stream);

    std::shared_ptr<Request> get_request() const { return request_; }

    bool is_request_complete() const { return request_complete_; }

    void set_pending_end_stream(bool end) { pending_end_stream_ = end; }
    bool get_pending_end_stream() const { return pending_end_stream_; }

    bool is_writable() const { return state_ == Http2StreamState::OPEN || 
                                      state_ == Http2StreamState::HALF_CLOSED_REMOTE; }

    void set_response(std::shared_ptr<Response> response) { 
        response_ = response; 
        response_complete_ = false;
    }

    std::vector<std::vector<uint8_t>> get_response_frames(
        HpackEncoder& encoder,
        uint32_t connection_window_size,
        std::shared_ptr<Session> session = nullptr,
        size_t max_frames = 1
    );

    uint32_t get_window_size() const { return window_size_; }

    void update_window_size(int32_t delta) {
        if (delta > 0) {
            window_size_ += delta;
            if (window_size_ < initial_window_size_) {
                window_size_ = UINT32_MAX;
            }
        }
    }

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

    void close(bool local_initiated) {
         state_ = Http2StreamState::CLOSED;
    }

private:
    bool parse_pseudo_headers(const std::unordered_map<std::string, std::string>& headers);

    void convert_headers_to_request(const std::unordered_map<std::string, std::string>& headers);

    std::vector<uint8_t> build_headers_frame(HpackEncoder& encoder,
        const std::unordered_map<std::string, std::string>& headers,
        bool end_stream);

    std::vector<uint8_t> build_data_frame(const std::vector<uint8_t>& data, bool end_stream);

    uint32_t stream_id_;
    Http2StreamState state_ = Http2StreamState::IDLE;

    std::shared_ptr<Request> request_;
    std::shared_ptr<Response> response_;

    std::vector<uint8_t> request_body_;
    bool request_complete_ = false;
    bool pending_end_stream_ = false;

    bool response_complete_ = false;
    size_t response_sent_ = 0;
    bool headers_sent_ = false;

    uint32_t window_size_;
    uint32_t initial_window_size_;

    std::vector<uint8_t> response_data_;

    std::ifstream response_file_;
    size_t response_file_size_ = 0;

    static constexpr size_t MAX_HTTP2_FRAME_SIZE = 16384;
};

class Http2StreamManager {
public:
    Http2StreamManager(size_t max_concurrent_streams = 100) :
        max_concurrent_streams_(max_concurrent_streams) {}

private:
    std::unordered_map<uint32_t, std::shared_ptr<Http2Stream>> streams_;
    size_t max_concurrent_streams_;
    uint32_t last_stream_id_ = 0;
    uint32_t last_processed_stream_id_ = 0;

public:
    std::shared_ptr<Http2Stream> create_stream(uint32_t stream_id);

    std::shared_ptr<Http2Stream> get_stream(uint32_t stream_id);

    void remove_stream(uint32_t stream_id);

    bool has_stream(uint32_t stream_id) const {
        return streams_.find(stream_id) != streams_.end();
    }

    size_t active_streams() const { return streams_.size(); }

    std::vector<uint32_t> get_active_stream_ids() const {
        std::vector<uint32_t> ids;
        for (const auto& [id, stream] : streams_) {
            ids.push_back(id);
        }
        return ids;
    }

    std::unordered_map<uint32_t, std::shared_ptr<Http2Stream>>& get_all_streams() {
        return streams_;
    }

    size_t max_concurrent_streams() const { return max_concurrent_streams_; }

    void set_max_concurrent_streams(size_t max) { max_concurrent_streams_ = max; }

    void cleanup_closed_streams();

    uint32_t get_last_processed_stream_id() const { return last_processed_stream_id_; }

    void update_last_processed_stream_id(uint32_t stream_id) {
        if (stream_id > last_processed_stream_id_) {
            last_processed_stream_id_ = stream_id;
        }
    }
};

} // namespace crow
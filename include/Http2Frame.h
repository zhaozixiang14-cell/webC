#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <memory>
#include <arpa/inet.h>
#include <algorithm>
#include <cstring>
#include <sstream>
namespace crow
{

    class SettingsFrame;
    class DataFrame;
    class HeadersFrame;
    class WindowUpdateFrame;
    class PingFrame;
    class GoAwayFrame;
    class ContinuationFrame;
    class RstStreamFrame;
    class Http2Frame;

    enum class Http2FrameType : uint8_t {
        DATA = 0x0,
        HEADERS = 0x1,
        PRIORITY = 0x2,
        RST_STREAM = 0x3,
        SETTINGS = 0x4,
        PUSH_PROMISE = 0x5,
        PING = 0x6,
        GOAWAY = 0x7,
        WINDOW_UPDATE = 0x8,
        CONTINUATION = 0x9
    };

    inline std::string http2_frame_type_to_string(uint8_t type) {
        if (type == 0x0) return "DATA";
        if (type == 0x1) return "HEADERS";
        if (type == 0x2) return "PRIORITY";
        if (type == 0x3) return "RST_STREAM";
        if (type == 0x4) return "SETTINGS";
        if (type == 0x5) return "PUSH_PROMISE";
        if (type == 0x6) return "PING";
        if (type == 0x7) return "GOAWAY";
        if (type == 0x8) return "WINDOW_UPDATE";
        if (type == 0x9) return "CONTINUATION";
        return "UNKNOWN";
    }

    enum class Http2FrameFlag : uint8_t {
        END_STREAM = 0x1,
        ACK = 0x1,
        END_HEADERS = 0x4,
        PADDED = 0x8,
        PRIORITY = 0x20
    };

    struct Http2FrameHeader {
        uint32_t length : 24;
        uint8_t type;
        uint8_t flags;
        uint32_t stream_id : 31;
        bool reserved : 1;

        static const size_t SIZE = 9;

        static bool parse(const uint8_t* data, Http2FrameHeader& header);

        uint32_t get_stream_id() {
            return static_cast<uint32_t>(stream_id);
        }

        void serialize(uint8_t* data) const;

        std::string to_string() const;
    };

    class Http2Frame {
    public:
        virtual ~Http2Frame() = default;

        Http2FrameHeader header;
        std::vector<uint8_t> payload;

        static std::string type_to_string(uint8_t type) {
            return http2_frame_type_to_string(type);
        }

        virtual bool parse_payload(const uint8_t* data, size_t length) {
            payload.assign(data, data + length);
            return true;
        }

        virtual bool parse(const uint8_t* data, size_t length);

        virtual std::vector<uint8_t> serialize() const;

        static std::unique_ptr<Http2Frame> create_frame(const Http2FrameHeader& header);
    };

    class SettingsFrame : public Http2Frame {
    public:
        struct Setting {
            uint16_t identifier;
            uint32_t value;
        };

        std::vector<Setting> settings;

        bool parse_payload(const uint8_t* data, size_t length) override;

        bool parse(const uint8_t* data, size_t length) override;

        std::vector<uint8_t> serialize() const override;
    };

    class HeadersFrame : public Http2Frame {
    public:
        bool end_stream() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM); }
        bool end_headers() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_HEADERS); }
        bool padded() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PADDED); }
        bool priority() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PRIORITY); }

        std::vector<uint8_t> header_block;

        bool parse_payload(const uint8_t* data, size_t length) override;

        bool parse(const uint8_t* data, size_t length) override;
    };

    class DataFrame : public Http2Frame {
    public:
        bool end_stream() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM); }
        bool padded() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PADDED); }

        std::vector<uint8_t> data;

        bool parse_payload(const uint8_t* data, size_t length) override;

        bool parse(const uint8_t* data, size_t length) override;
    };

    class WindowUpdateFrame : public Http2Frame {
    public:
        uint32_t window_size_increment;
        bool parse_payload(const uint8_t* data, size_t length) override;

        bool parse(const uint8_t* data, size_t length) override;
    };

    class GoAwayFrame : public Http2Frame {
    public:
        uint32_t last_stream_id;
        uint32_t error_code;
        std::string debug_data;
        bool parse_payload(const uint8_t* data, size_t length) override;

        bool parse(const uint8_t* data, size_t length) override;
    };

    class RstStreamFrame : public Http2Frame {
    public:
        uint32_t error_code;
        bool parse_payload(const uint8_t* data, size_t length) override;

        bool parse(const uint8_t* data, size_t length) override;
    };

    class PingFrame : public Http2Frame {
    public:
        bool is_ack() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::ACK); }

        bool parse_payload(const uint8_t* data, size_t length) override;

        bool parse(const uint8_t* data, size_t length) override;
    };

    class ContinuationFrame : public Http2Frame {
    public:
        bool end_headers() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_HEADERS); }
    };

    class Http2ConnectionPreface {
    public:
        inline static const std::string CLIENT_PREFACE = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
        static const size_t PREFACE_LENGTH = 24;

        static bool is_preface(const uint8_t* data, size_t length);
    };

} // namespace crow
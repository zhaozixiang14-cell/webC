#include "../include/Http2Frame.h"

namespace crow {

// Http2FrameHeader 方法实现
bool Http2FrameHeader::parse(const uint8_t* data, Http2FrameHeader& header) {
    header.length = (static_cast<uint32_t>(data[0]) << 16) |
                    (static_cast<uint32_t>(data[1]) << 8)  |
                    static_cast<uint32_t>(data[2]);

    header.type = data[3];
    header.flags = data[4];

    uint32_t raw_stream_net;
    std::memcpy(&raw_stream_net, &data[5], 4);
    uint32_t raw_stream = ntohl(raw_stream_net);

    header.reserved = (raw_stream & 0x80000000) != 0;
    header.stream_id = raw_stream & 0x7FFFFFFF;

    return true;
}

void Http2FrameHeader::serialize(uint8_t* data) const {
    data[0] = (length >> 16) & 0xFF;
    data[1] = (length >> 8) & 0xFF;
    data[2] = length & 0xFF;

    data[3] = type;
    data[4] = flags;

    uint32_t raw_stream = (reserved ? 0x80000000 : 0) | (stream_id & 0x7FFFFFFF);
    uint32_t net_stream = htonl(raw_stream);
    std::memcpy(&data[5], &net_stream, 4);
}

std::string Http2FrameHeader::to_string() const {
    std::ostringstream oss;
    oss << "[FrameHeader] Len=" << length
        << ", Type=" << http2_frame_type_to_string(type)
        << ", Flags=0x" << std::hex << static_cast<int>(flags) << std::dec
        << ", StreamID=" << stream_id;
    return oss.str();
}

// Http2Frame 方法实现
bool Http2Frame::parse(const uint8_t* data, size_t length) {
    if (length < Http2FrameHeader::SIZE) return false;

    if (!Http2FrameHeader::parse(data, header)) return false;

    if (length < Http2FrameHeader::SIZE + header.length) return false;

    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

std::vector<uint8_t> Http2Frame::serialize() const {
    std::vector<uint8_t> result;

    uint8_t header_buf[Http2FrameHeader::SIZE];
    header.serialize(header_buf);

    result.insert(result.end(), header_buf, header_buf + Http2FrameHeader::SIZE);
    result.insert(result.end(), payload.begin(), payload.end());

    return result;
}

std::unique_ptr<Http2Frame> Http2Frame::create_frame(const Http2FrameHeader& header) {
    std::unique_ptr<Http2Frame> frame;

    switch (static_cast<Http2FrameType>(header.type)) {
    case Http2FrameType::SETTINGS:
        frame = std::make_unique<SettingsFrame>();
        break;
    case Http2FrameType::HEADERS:
        frame = std::make_unique<HeadersFrame>();
        break;
    case Http2FrameType::DATA:
        frame = std::make_unique<DataFrame>();
        break;
    case Http2FrameType::WINDOW_UPDATE:
        frame = std::make_unique<WindowUpdateFrame>();
        break;
    case Http2FrameType::PING:
        frame = std::make_unique<PingFrame>();
        break;
    case Http2FrameType::GOAWAY:
        frame = std::make_unique<GoAwayFrame>();
        break;
    case Http2FrameType::RST_STREAM:
        frame = std::make_unique<RstStreamFrame>();
        break;
    case Http2FrameType::CONTINUATION:
        frame = std::make_unique<ContinuationFrame>();
        break;
    default:
        frame = std::make_unique<Http2Frame>();
        break;
    }
    frame->header = header;
    return frame;
}

// SettingsFrame 方法实现
bool SettingsFrame::parse_payload(const uint8_t* data, size_t length) {
    if (length % 6 != 0) return false;
    payload.assign(data, data + length);

    settings.clear();
    for (size_t i = 0; i < length; i += 6) {
        Setting s;
        uint16_t id;
        uint32_t val;
        std::memcpy(&id, data + i, 2);
        std::memcpy(&val, data + i + 2, 4);
        s.identifier = ntohs(id);
        s.value = ntohl(val);
        settings.push_back(s);
    }
    return true;
}

bool SettingsFrame::parse(const uint8_t* data, size_t length) {
    if (!Http2FrameHeader::parse(data, header)) return false;
    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

std::vector<uint8_t> SettingsFrame::serialize() const {
    std::vector<uint8_t> payload_buf;
    payload_buf.reserve(settings.size() * 6);

    for (const auto& s : settings) {
        uint16_t net_id = htons(s.identifier);
        uint32_t net_val = htonl(s.value);

        payload_buf.insert(payload_buf.end(),
            reinterpret_cast<const uint8_t*>(&net_id),
            reinterpret_cast<const uint8_t*>(&net_id) + 2);
        payload_buf.insert(payload_buf.end(),
            reinterpret_cast<const uint8_t*>(&net_val),
            reinterpret_cast<const uint8_t*>(&net_val) + 4);
    }

    std::vector<uint8_t> result;
    Http2FrameHeader final_header = this->header;
    final_header.length = payload_buf.size();
    final_header.type = static_cast<uint8_t>(Http2FrameType::SETTINGS);

    uint8_t header_buf[Http2FrameHeader::SIZE];
    final_header.serialize(header_buf);

    result.insert(result.end(), header_buf, header_buf + Http2FrameHeader::SIZE);
    result.insert(result.end(), payload_buf.begin(), payload_buf.end());

    return result;
}

// HeadersFrame 方法实现
bool HeadersFrame::parse_payload(const uint8_t* data, size_t length) {
    const uint8_t* ptr = data;
    size_t remaining = length;
    size_t pad_len = 0;

    if (padded()) {
        if (remaining < 1) return false;
        pad_len = *ptr;
        ptr++;
        remaining--;
    }

    if (priority()) {
        if (remaining < 5) return false;
        ptr += 5;
        remaining -= 5;
    }

    if (remaining < pad_len) return false;
    header_block.assign(ptr, ptr + remaining - pad_len);
    return true;
}

bool HeadersFrame::parse(const uint8_t* data, size_t length) {
    if (!Http2FrameHeader::parse(data, header)) return false;
    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

// DataFrame 方法实现
bool DataFrame::parse_payload(const uint8_t* data, size_t length) {
    const uint8_t* ptr = data;
    size_t remaining = length;
    size_t pad_len = 0;

    if (padded()) {
        if (remaining < 1) return false;
        pad_len = *ptr;
        ptr++;
        remaining--;
    }

    if (remaining < pad_len) return false;
    this->data.assign(ptr, ptr + remaining - pad_len);
    return true;
}

bool DataFrame::parse(const uint8_t* data, size_t length) {
    if (!Http2FrameHeader::parse(data, header)) return false;
    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

// WindowUpdateFrame 方法实现
bool WindowUpdateFrame::parse_payload(const uint8_t* data, size_t length) {
    if (length < 4) return false;
    uint32_t raw;
    std::memcpy(&raw, data, 4);
    window_size_increment = ntohl(raw) & 0x7FFFFFFF;
    return true;
}

bool WindowUpdateFrame::parse(const uint8_t* data, size_t length) {
    if (!Http2FrameHeader::parse(data, header)) return false;
    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

std::vector<uint8_t> WindowUpdateFrame::serialize() const {
    std::vector<uint8_t> payload_buf;
    payload_buf.reserve(4);

    uint32_t net_inc = htonl(window_size_increment & 0x7FFFFFFF);

    payload_buf.insert(payload_buf.end(),
        reinterpret_cast<const uint8_t*>(&net_inc),
        reinterpret_cast<const uint8_t*>(&net_inc) + 4);

    std::vector<uint8_t> result;
    Http2FrameHeader final_header = this->header;
    final_header.length = payload_buf.size();
    final_header.type = static_cast<uint8_t>(Http2FrameType::WINDOW_UPDATE);

    uint8_t header_buf[Http2FrameHeader::SIZE];
    final_header.serialize(header_buf);

    result.insert(result.end(), header_buf, header_buf + Http2FrameHeader::SIZE);
    result.insert(result.end(), payload_buf.begin(), payload_buf.end());

    return result;
}

// GoAwayFrame 方法实现
bool GoAwayFrame::parse_payload(const uint8_t* data, size_t length) {
    if (length < 8) return false;
    uint32_t raw_stream, raw_err;
    std::memcpy(&raw_stream, data, 4);
    std::memcpy(&raw_err, data + 4, 4);
    last_stream_id = ntohl(raw_stream) & 0x7FFFFFFF;
    error_code = ntohl(raw_err);
    if (length > 8) {
        debug_data.assign(reinterpret_cast<const char*>(data + 8), length - 8);
    }
    return true;
}

bool GoAwayFrame::parse(const uint8_t* data, size_t length) {
    if (!Http2FrameHeader::parse(data, header)) return false;
    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

std::vector<uint8_t> GoAwayFrame::serialize() const {
    std::vector<uint8_t> payload_buf;
    payload_buf.reserve(8 + debug_data.size());

    uint32_t net_stream = htonl(last_stream_id & 0x7FFFFFFF);
    uint32_t net_err = htonl(error_code);

    payload_buf.insert(payload_buf.end(),
        reinterpret_cast<const uint8_t*>(&net_stream),
        reinterpret_cast<const uint8_t*>(&net_stream) + 4);
    payload_buf.insert(payload_buf.end(),
        reinterpret_cast<const uint8_t*>(&net_err),
        reinterpret_cast<const uint8_t*>(&net_err) + 4);

    if (!debug_data.empty()) {
        payload_buf.insert(payload_buf.end(),
            reinterpret_cast<const uint8_t*>(debug_data.data()),
            reinterpret_cast<const uint8_t*>(debug_data.data()) + debug_data.size());
    }

    std::vector<uint8_t> result;
    Http2FrameHeader final_header = this->header;
    final_header.length = payload_buf.size();
    final_header.type = static_cast<uint8_t>(Http2FrameType::GOAWAY);

    uint8_t header_buf[Http2FrameHeader::SIZE];
    final_header.serialize(header_buf);

    result.insert(result.end(), header_buf, header_buf + Http2FrameHeader::SIZE);
    result.insert(result.end(), payload_buf.begin(), payload_buf.end());

    return result;
}

// RstStreamFrame 方法实现
bool RstStreamFrame::parse_payload(const uint8_t* data, size_t length) {
    if (length < 4) return false;
    uint32_t raw_err;
    std::memcpy(&raw_err, data, 4);
    error_code = ntohl(raw_err);
    return true;
}

bool RstStreamFrame::parse(const uint8_t* data, size_t length) {
    if (!Http2FrameHeader::parse(data, header)) return false;
    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

std::vector<uint8_t> RstStreamFrame::serialize() const {
    std::vector<uint8_t> payload_buf;
    payload_buf.reserve(4);

    uint32_t net_err = htonl(error_code);

    payload_buf.insert(payload_buf.end(),
        reinterpret_cast<const uint8_t*>(&net_err),
        reinterpret_cast<const uint8_t*>(&net_err) + 4);

    std::vector<uint8_t> result;
    Http2FrameHeader final_header = this->header;
    final_header.length = payload_buf.size();
    final_header.type = static_cast<uint8_t>(Http2FrameType::RST_STREAM);

    uint8_t header_buf[Http2FrameHeader::SIZE];
    final_header.serialize(header_buf);

    result.insert(result.end(), header_buf, header_buf + Http2FrameHeader::SIZE);
    result.insert(result.end(), payload_buf.begin(), payload_buf.end());

    return result;
}

// PingFrame 方法实现
bool PingFrame::parse_payload(const uint8_t* data, size_t length) {
    if (length != 8) return false;
    payload.assign(data, data + length);
    return true;
}

bool PingFrame::parse(const uint8_t* data, size_t length) {
    if (!Http2FrameHeader::parse(data, header)) return false;
    return parse_payload(data + Http2FrameHeader::SIZE, header.length);
}

// Http2ConnectionPreface 方法实现
bool Http2ConnectionPreface::is_preface(const uint8_t* data, size_t length) {
    if (length < PREFACE_LENGTH) return false;
    return std::memcmp(data, CLIENT_PREFACE.data(), PREFACE_LENGTH) == 0;
}

} // namespace crow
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

    // 提前声明类
    class SettingsFrame;
    class DataFrame;
    class HeadersFrame;
    class WindowUpdateFrame;
    class PingFrame;
    class GoAwayFrame;
    class ContinuationFrame;
    class RstStreamFrame;
    class Http2Frame;

    // HTTP/2 帧类型 (RFC 7540 Section 11.2)
    /*
        对应 RFC 7540 标准，定义了 10 种 HTTP/2 帧，每种帧干不同的事：

        DATA：传实际数据（比如 HTTP 响应体、网页内容）。
        HEADERS：传 HTTP 头部（比如 GET /index.html 这种请求头）。
        SETTINGS：协商连接参数（比如 “最多同时发多少个请求”）。
        PING：测延迟、保活（像 “心跳包”）。
        GOAWAY：优雅关闭连接（像 “我要挂电话了”）。
        其他（PRIORITY、RST_STREAM 等）：处理流优先级、错误等。

    */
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

    // 帧类型转字符串辅助函数（不依赖 Http2Frame 类）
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



    // HTTP/2 帧标志
    /*
        给帧贴 “小标签”，用位（bit）表示，所以可以同时贴多个标签：

        END_STREAM：标记 “这个流结束了”（比如数据传完了）。
        END_HEADERS：标记 “HTTP 头部传完了”。
        ACK：确认帧（比如确认收到 SETTINGS）。
        注意：不同帧类型可能用相同的数值（比如 END_STREAM 和 ACK 都是 0x1），但含义由帧类型决定，不会混淆。

    */
    enum class Http2FrameFlag : uint8_t {
        END_STREAM = 0x1,
        ACK = 0x1,
        END_HEADERS = 0x4,
        PADDED = 0x8,
        PRIORITY = 0x20
    };

    // HTTP/2 帧头 (RFC 7540 Section 4.1)
    /*
        每个 HTTP/2 帧的头部，固定 9 字节，就像快递单，先写清楚 “包裹里是什么、有多大、给谁的”。
        length：24 位，表示后面 “负载数据” 的长度（最大 16MB）。
        type：8 位，对应 Http2FrameType（是什么帧）。
        flags：8 位，对应 Http2FrameFlag（贴了什么标签）。
        stream_id：31 位，这个帧属于哪个 “流”（HTTP/2 靠流实现多路复用）。
        reserved：1 位，保留位（必须为 0）。
    */
    struct Http2FrameHeader {
        uint32_t length : 24;      // 帧负载长度
        uint8_t type;              // 帧类型
        uint8_t flags;             // 帧标志
        uint32_t stream_id : 31;   // 流标识符
        bool reserved : 1;         // 保留位
        
        static const size_t SIZE = 9; // 帧头固定9字节
        
        // 从网络字节序解析
        // 把网络传来的二进制数据解析成这个结构体（网络字节序 → 主机字节序）
        static bool parse(const uint8_t* data, Http2FrameHeader& header) {
            // 1. 解析 Length (24位，大端序)
            header.length = (static_cast<uint32_t>(data[0]) << 16) |
                            (static_cast<uint32_t>(data[1]) << 8)  |
                            static_cast<uint32_t>(data[2]);

            // 2. 解析 Type (8位)
            header.type = data[3];

            // 3. 解析 Flags (8位)
            header.flags = data[4];

            // 4. 解析 Stream ID (31位) 和 Reserved (1位)
            // 使用 memcpy 避免对齐问题和严格别名规则问题
            uint32_t raw_stream_net;
            std::memcpy(&raw_stream_net, &data[5], 4);
            uint32_t raw_stream = ntohl(raw_stream_net);

            // 最高位是 Reserved
            header.reserved = (raw_stream & 0x80000000) != 0;
            // 剩下的31位是 Stream ID
            header.stream_id = raw_stream & 0x7FFFFFFF;

            return true;
        }

        uint32_t get_stream_id() {
            return static_cast<uint32_t>(stream_id);
        }

        // 序列化为网络字节序
        // 把结构体转回二进制数据（主机字节序 → 网络字节序），准备发出去。
        void serialize(uint8_t* data) const {
            // 1. 写入 Length (24位，大端序)
            data[0] = (length >> 16) & 0xFF;
            data[1] = (length >> 8) & 0xFF;
            data[2] = length & 0xFF;

            // 2. 写入 Type
            data[3] = type;

            // 3. 写入 Flags
            data[4] = flags;

            // 4. 组合 Reserved 和 Stream ID
            uint32_t raw_stream = (reserved ? 0x80000000 : 0) | (stream_id & 0x7FFFFFFF);
            // 转为网络字节序并写入
            uint32_t net_stream = htonl(raw_stream);
            std::memcpy(&data[5], &net_stream, 4);
        }

        //转成字符串，方便调试打印。
        std::string to_string() const {
            std::ostringstream oss;
            oss << "[FrameHeader] Len=" << length
                << ", Type=" << http2_frame_type_to_string(type)
                << ", Flags=0x" << std::hex << static_cast<int>(flags) << std::dec
                << ", StreamID=" << stream_id;
            return oss.str();
        }
    };

    // HTTP/2 帧基类，这是一个抽象基类，定义了所有帧的 “通用样子”
    class Http2Frame {
    public:
        virtual ~Http2Frame() = default;

        /*
            header：上面的 Http2FrameHeader（快递单）。
            payload：负载数据（快递包裹里的东西，二进制）。
        */
        Http2FrameHeader header;
        std::vector<uint8_t> payload;

        /*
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
        */

        static std::string type_to_string(uint8_t type){
            return http2_frame_type_to_string(type);
        }

        //parse_payload: 解析具体的负载数据（不包括头部）
        virtual bool parse_payload(const uint8_t* data, size_t length) {
            payload.assign(data, data + length);
            return true;
        }

        // 兼容旧代码，解析全帧（头部+负载）
        virtual bool parse(const uint8_t* data, size_t length) {
            // 1. 至少需要9个字节来解析头部
            if (length < Http2FrameHeader::SIZE) return false;

            // 2. 解析头部
            if (!Http2FrameHeader::parse(data, header)) return false;

            // 3. 检查总长度是否足够容纳负载
            if (length < Http2FrameHeader::SIZE + header.length) return false;

            // 4. 解析负载
            return parse_payload(data + Http2FrameHeader::SIZE, header.length);
        }

        virtual std::vector<uint8_t> serialize() const {
            std::vector<uint8_t> result;

            // 1. 序列化头部
            uint8_t header_buf[Http2FrameHeader::SIZE];
            header.serialize(header_buf);

            // 2. 拼接头部和负载
            result.insert(result.end(), header_buf, header_buf + Http2FrameHeader::SIZE);
            result.insert(result.end(), payload.begin(), payload.end());

            return result;
        }

        // 工厂方法：根据帧头创建具体帧对象
        static std::unique_ptr<Http2Frame> create_frame(const Http2FrameHeader& header);
    };

// 特定帧类型实现
    class SettingsFrame : public Http2Frame {
        /*
            作用：客户端和服务器协商 “连接规则”（比如最大并发流数、初始窗口大小）。
            内部 Setting 结构体：一个 “规则项”（identifier 是规则 ID，value 是规则值）。
            settings：存多个规则项的列表。
        */
    public:
    struct Setting {
        uint16_t identifier;
        uint32_t value;
    };
    
    std::vector<Setting> settings;
    
    bool parse_payload(const uint8_t* data, size_t length) override {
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
            s.value      = ntohl(val);
            settings.push_back(s);
        }
        return true;
    }

    // 兼容旧调用
    bool parse(const uint8_t* data, size_t length) override {
        if (!Http2FrameHeader::parse(data, header)) return false;
        return parse_payload(data + Http2FrameHeader::SIZE, header.length);
    }

    std::vector<uint8_t> serialize() const override {
        // 1. 局部缓冲区，用来构建负载，不修改成员变量
        std::vector<uint8_t> payload_buf;
        payload_buf.reserve(settings.size() * 6);

        // 2. 将每个Setting转为网络字节序，写入局部缓冲区
        for (const auto& s : settings) {
            uint16_t net_id = htons(s.identifier);
            uint32_t net_val = htonl(s.value);

            // 写入2字节的ID
            payload_buf.insert(payload_buf.end(), 
                reinterpret_cast<const uint8_t*>(&net_id), 
                reinterpret_cast<const uint8_t*>(&net_id) + 2);
            // 写入4字节的Value
            payload_buf.insert(payload_buf.end(), 
                reinterpret_cast<const uint8_t*>(&net_val), 
                reinterpret_cast<const uint8_t*>(&net_val) + 4);
        }

        // 3. 构建最终的完整帧：头部 + 负载
        std::vector<uint8_t> result;
        // 构建正确的帧头（不修改原对象的header）
        Http2FrameHeader final_header = this->header;
        final_header.length = payload_buf.size();
        final_header.type = static_cast<uint8_t>(Http2FrameType::SETTINGS);

        // 序列化帧头
        uint8_t header_buf[Http2FrameHeader::SIZE];
        final_header.serialize(header_buf);
        
        // 拼接帧头和负载，返回最终结果
        result.insert(result.end(), header_buf, header_buf + Http2FrameHeader::SIZE);
        result.insert(result.end(), payload_buf.begin(), payload_buf.end());
        
        return result;
    }
};

class HeadersFrame : public Http2Frame {
public:
    /*
        作用：传输 HTTP 头部（比如请求头、响应头）。
        便捷方法：end_stream()、end_headers() 等，直接检查标志位，不用手动位运算。
        header_block：用 HPACK 压缩后的头部数据（HPACK 是 HTTP/2 的头部压缩算法，这里还没实现）
    */
    bool end_stream() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM); }
    bool end_headers() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_HEADERS); }
    bool padded() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PADDED); }
    bool priority() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PRIORITY); }
    
    // HPACK 头块（后续实现）
    std::vector<uint8_t> header_block;

    /**
     *这是 HEADERS 帧负载的完整解剖图。注意：方括号 [] 里的部分是可选的，有没有取决于 Flags。
        plaintext

        +-------------------------------+
        | Pad Length? (1 byte)         | <-- 只有 PADDED 标志置位时才存在
        +-------------------------------+
        | E (1 bit) | Stream Dep (31b) | \
        +-------------------------------+  | <-- 只有 PRIORITY 标志置位时才存在
        | Weight (1 byte)              | /
        +-------------------------------+
        |                               |
        |   Header Block Fragment...    | <-- 真正的 HPACK 压缩数据（核心内容）
        |                               |
        +-------------------------------+
        |           Padding...          | <-- 只有 PADDED 标志置位时才存在
        +-------------------------------+
        1. PADDED (0x8)：填充标志
        作用：在帧的末尾添加一些无意义的填充字节。

            为什么要填充？ 主要是为了安全（比如防止基于包大小的流量分析攻击），虽然在现代实践中用得不多，但协议规定了必须支持。

        如果 PADDED 被置位，负载结构会变成这样：

            第 1 字节：Pad Length（填充长度）。告诉我们末尾有多少个字节是垃圾数据。
            中间部分：真正的数据（可能包含 Priority，也可能不包含）。
            最后 N 字节：Padding（填充内容），全是 0 或者随机数，直接扔掉。

        2. PRIORITY (0x20)：优先级标志
        作用：指定这个流（Stream）的优先级。

            HTTP/2 支持多路复用，同时发很多请求。优先级告诉服务器：“先处理我这个请求，那个可以先放放”。

        如果 PRIORITY 被置位，负载里会紧跟 5 个字节 的优先级数据：这 5 个字节的结构非常紧凑：
        plaintext

        0                   1                   2                   3
        0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
        +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
        |E|                 Stream Dependency (31 bits)                   |
        +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
        |   Weight (8 bits)  |
        +-+-+-+-+-+-+-+-+-+-+

            E (1 bit)：独占位（Exclusive）。表示是否独占依赖资源。
            Stream Dependency (31 bits)：依赖的流 ID。表示 “我依赖这个流，先处理它再处理我”。
            Weight (8 bits)：权重。取值 1-256，数值越大优先级越高。

        END_STREAM (0x1)：结束流。

            含义：这是这个流上的最后一帧。发送完这个，我就 “闭嘴” 了（比如请求体或响应体传完了）。

        END_HEADERS (0x4)：结束头部块。

            含义：HTTP 头部可能很大，一个 HEADERS 帧装不下。
            如果没置这个位，说明后面还有 CONTINUATION 帧继续传头部。置位了，说明头部传完了。


        [0x02] [0x80, 0x00, 0x00, 0x01, 0x10] [0x82, 0x86, 0x84] [0x00, 0x00]
        |      |<-- 这5字节是 Priority -->|   |<-- HPACK数据 -->|   |<-- 填充 -->|
        |      |                             |                     |
        |      |                             |                     |
        Pad Length=2                     Header Block          Padding (2字节)


     *
     */

    bool parse_payload(const uint8_t* data, size_t length) override {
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

    bool parse(const uint8_t* data, size_t length) override {
        if (!Http2FrameHeader::parse(data, header)) return false;
        return parse_payload(data + Http2FrameHeader::SIZE, header.length);
    }
};

class DataFrame : public Http2Frame {
public:
    /*
        DataFrame（数据帧）

        作用：传输实际的 “业务数据”（比如网页 HTML、API 返回的 JSON）。
        data：存实际数据。
    */
    bool end_stream() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM); }
    bool padded() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PADDED); }

    std::vector<uint8_t> data;

    bool parse_payload(const uint8_t* data, size_t length) override {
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

    bool parse(const uint8_t* data, size_t length) override {
        if (!Http2FrameHeader::parse(data, header)) return false;
        return parse_payload(data + Http2FrameHeader::SIZE, header.length);
    }
};

class WindowUpdateFrame : public Http2Frame {
public:
    uint32_t window_size_increment;
    bool parse_payload(const uint8_t* data, size_t length) override {
        if (length < 4) return false;
        uint32_t raw;
        std::memcpy(&raw, data, 4);
        window_size_increment = ntohl(raw) & 0x7FFFFFFF;
        return true;
    }

    bool parse(const uint8_t* data, size_t length) override {
        if (!Http2FrameHeader::parse(data, header)) return false;
        return parse_payload(data + Http2FrameHeader::SIZE, header.length);
    }
};

class GoAwayFrame : public Http2Frame {
public:
    uint32_t last_stream_id;
    uint32_t error_code;
    std::string debug_data;
    bool parse_payload(const uint8_t* data, size_t length) override {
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

    bool parse(const uint8_t* data, size_t length) override {
        if (!Http2FrameHeader::parse(data, header)) return false;
        return parse_payload(data + Http2FrameHeader::SIZE, header.length);
    }
};

class RstStreamFrame : public Http2Frame {
public:
    uint32_t error_code;
    bool parse_payload(const uint8_t* data, size_t length) override {
        if (length < 4) return false;
        uint32_t raw_err;
        std::memcpy(&raw_err, data, 4);
        error_code = ntohl(raw_err);
        return true;
    }

    bool parse(const uint8_t* data, size_t length) override {
        if (!Http2FrameHeader::parse(data, header)) return false;
        return parse_payload(data + Http2FrameHeader::SIZE, header.length);
    }
};

class PingFrame : public Http2Frame {
public:
    bool is_ack() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::ACK); }

    bool parse_payload(const uint8_t* data, size_t length) override {
        if (length != 8) return false;
        payload.assign(data, data + length);
        return true;
    }

    bool parse(const uint8_t* data, size_t length) override {
        if (!Http2FrameHeader::parse(data, header)) return false;
        return parse_payload(data + Http2FrameHeader::SIZE, header.length);
    }
};

class ContinuationFrame : public Http2Frame {
public:
    bool end_headers() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_HEADERS); }
};


        //实现哪个工厂函数
        inline std::unique_ptr<Http2Frame> Http2Frame::create_frame(const Http2FrameHeader& header) {
            std::unique_ptr<Http2Frame> frame;
            // 工厂模式：根据类型创建对应的对象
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
                // 未知类型，返回一个基础帧，只保留二进制数据
                frame = std::make_unique<Http2Frame>();
                break;
            }
            // 复制头部信息进去
            frame->header = header;
            return frame;
        }


// HTTP/2 连接前言
class Http2ConnectionPreface {
public:
    /*
        HTTP/2 连接建立后，客户端必须先发送一个固定字符串，告诉服务器 “我要用 HTTP/2 了”，这个字符串就是 “连接前言”。

        CLIENT_PREFACE：固定字符串 "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"（24 字节）。
        is_preface：检查收到的数据是不是这个前言。
        server_preface：服务器的 “回应前言”（其实是一个 SETTINGS 帧）。

    */
    inline static const std::string CLIENT_PREFACE = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
    static const size_t PREFACE_LENGTH = 24;
    
    static bool is_preface(const uint8_t* data, size_t length) {
        if (length < PREFACE_LENGTH) return false;
        // 内存比较，看开头是否匹配魔法字符串
        return std::memcmp(data, CLIENT_PREFACE.data(), PREFACE_LENGTH) == 0;
    }

    // static std::vector<uint8_t> server_preface() {
    //     // 服务器前言其实就是一个空的 SETTINGS 帧
    //     SettingsFrame frame{};
    //     frame.header.length = 0;
    //     frame.header.type = static_cast<uint8_t>(Http2FrameType::SETTINGS);
    //     frame.header.flags = 0;
    //     frame.header.stream_id = 0; // 控制帧必须在流0上
    //     frame.header.reserved = false;
        
    //     return frame.serialize();
    // }
};

} // namespace crow

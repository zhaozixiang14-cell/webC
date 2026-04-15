/**
 * @file Http2Frame.h
 * @brief HTTP/2 帧定义
 * 
 * 该文件定义了 HTTP/2 协议中所有帧类型的数据结构和解析方法，包括：
 * - 帧头部结构
 * - 各种帧类型（DATA、HEADERS、SETTINGS、WINDOW_UPDATE 等）
 * - 帧的序列化和反序列化方法
 * - 连接前置帧（Connection Preface）
 */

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
    // 前向声明
    class SettingsFrame;
    class DataFrame;
    class HeadersFrame;
    class WindowUpdateFrame;
    class PingFrame;
    class GoAwayFrame;
    class ContinuationFrame;
    class RstStreamFrame;
    class Http2Frame;

    /**
     * @brief HTTP/2 帧类型枚举
     * 
     * 定义 HTTP/2 协议规范中的所有帧类型。
     */
    enum class Http2FrameType : uint8_t {
        DATA = 0x0,           ///< 数据帧：传输请求/响应体
        HEADERS = 0x1,        ///< 头部帧：传输请求/响应头部
        PRIORITY = 0x2,       ///< 优先级帧：指定流优先级
        RST_STREAM = 0x3,     ///< 流重置帧：终止流
        SETTINGS = 0x4,       ///< 设置帧：配置连接参数
        PUSH_PROMISE = 0x5,   ///< 推送承诺帧：服务器推送资源
        PING = 0x6,           ///< Ping帧：测量往返时间
        GOAWAY = 0x7,         ///< Goaway帧：优雅关闭连接
        WINDOW_UPDATE = 0x8,  ///< 窗口更新帧：流量控制
        CONTINUATION = 0x9    ///< 延续帧：延续头部块
    };

    /**
     * @brief 将帧类型转换为字符串
     * @param type 帧类型字节
     * @return 帧类型名称字符串
     */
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

    /**
     * @brief HTTP/2 帧标志位枚举
     * 
     * 定义帧头部中的标志位，不同帧类型使用不同的标志位。
     */
    enum class Http2FrameFlag : uint8_t {
        END_STREAM = 0x1,     ///< 结束流标志（DATA、HEADERS帧）
        ACK = 0x1,            ///< 确认标志（SETTINGS、PING帧）
        END_HEADERS = 0x4,    ///< 结束头部标志（HEADERS、CONTINUATION帧）
        PADDED = 0x8,         ///< 填充标志（DATA、HEADERS帧）
        PRIORITY = 0x20       ///< 优先级标志（HEADERS帧）
    };

    /**
     * @brief HTTP/2 帧头部结构
     * 
     * 所有 HTTP/2 帧都以 9 字节的头部开头，包含帧长度、类型、标志和流 ID。
     */
    struct Http2FrameHeader {
        uint32_t length : 24;   ///< 帧负载长度（最大 16384 字节）
        uint8_t type;           ///< 帧类型
        uint8_t flags;          ///< 标志位
        uint32_t stream_id : 31;///< 流 ID（0 表示连接级帧）
        bool reserved : 1;      ///< 保留位（必须为 0）

        static const size_t SIZE = 9;  ///< 帧头部固定大小

        /**
         * @brief 解析帧头部
         * @param data 原始数据指针
         * @param header 输出的头部结构
         * @return 解析成功返回 true
         */
        static bool parse(const uint8_t* data, Http2FrameHeader& header);

        /**
         * @brief 获取流 ID
         * @return 流 ID
         */
        uint32_t get_stream_id() {
            return static_cast<uint32_t>(stream_id);
        }

        /**
         * @brief 序列化帧头部
         * @param data 输出缓冲区（至少 9 字节）
         */
        void serialize(uint8_t* data) const;

        /**
         * @brief 转换为字符串表示
         * @return 调试用字符串
         */
        std::string to_string() const;
    };

    /**
     * @brief HTTP/2 帧基类
     * 
     * 所有具体帧类型的基类，提供通用的解析和序列化接口。
     */
    class Http2Frame {
    public:
        virtual ~Http2Frame() = default;

        Http2FrameHeader header;   ///< 帧头部
        std::vector<uint8_t> payload;  ///< 帧负载

        /**
         * @brief 将帧类型转换为字符串
         * @param type 帧类型字节
         * @return 帧类型名称
         */
        static std::string type_to_string(uint8_t type) {
            return http2_frame_type_to_string(type);
        }

        /**
         * @brief 解析帧负载（默认实现）
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        virtual bool parse_payload(const uint8_t* data, size_t length) {
            payload.assign(data, data + length);
            return true;
        }

        /**
         * @brief 解析完整帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        virtual bool parse(const uint8_t* data, size_t length);

        /**
         * @brief 序列化帧
         * @return 序列化后的字节数组
         */
        virtual std::vector<uint8_t> serialize() const;

        /**
         * @brief 根据头部创建对应类型的帧对象
         * @param header 帧头部
         * @return 帧对象指针
         */
        static std::unique_ptr<Http2Frame> create_frame(const Http2FrameHeader& header);
    };

    /**
     * @brief SETTINGS 帧
     * 
     * 用于配置 HTTP/2 连接参数，如最大帧大小、初始窗口大小等。
     */
    class SettingsFrame : public Http2Frame {
    public:
        /**
         * @brief 单个设置项
         */
        struct Setting {
            uint16_t identifier;  ///< 设置标识符
            uint32_t value;       ///< 设置值
        };

        std::vector<Setting> settings;  ///< 设置项列表

        /**
         * @brief 解析 SETTINGS 帧负载
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        bool parse_payload(const uint8_t* data, size_t length) override;

        /**
         * @brief 解析完整 SETTINGS 帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        bool parse(const uint8_t* data, size_t length) override;

        /**
         * @brief 序列化 SETTINGS 帧
         * @return 序列化后的字节数组
         */
        std::vector<uint8_t> serialize() const override;
    };

    /**
     * @brief HEADERS 帧
     * 
     * 用于传输 HTTP 请求/响应头部，支持 HPACK 压缩。
     */
    class HeadersFrame : public Http2Frame {
    public:
        /**
         * @brief 检查是否设置 END_STREAM 标志
         * @return 设置返回 true
         */
        bool end_stream() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM); }
        
        /**
         * @brief 检查是否设置 END_HEADERS 标志
         * @return 设置返回 true
         */
        bool end_headers() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_HEADERS); }
        
        /**
         * @brief 检查是否设置 PADDED 标志
         * @return 设置返回 true
         */
        bool padded() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PADDED); }
        
        /**
         * @brief 检查是否设置 PRIORITY 标志
         * @return 设置返回 true
         */
        bool priority() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PRIORITY); }

        std::vector<uint8_t> header_block;  ///< HPACK 压缩的头部块

        /**
         * @brief 解析 HEADERS 帧负载
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        bool parse_payload(const uint8_t* data, size_t length) override;

        /**
         * @brief 解析完整 HEADERS 帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        bool parse(const uint8_t* data, size_t length) override;
    };

    /**
     * @brief DATA 帧
     * 
     * 用于传输 HTTP 请求/响应体数据。
     */
    class DataFrame : public Http2Frame {
    public:
        /**
         * @brief 检查是否设置 END_STREAM 标志
         * @return 设置返回 true
         */
        bool end_stream() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_STREAM); }
        
        /**
         * @brief 检查是否设置 PADDED 标志
         * @return 设置返回 true
         */
        bool padded() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::PADDED); }

        std::vector<uint8_t> data;  ///< 数据内容

        /**
         * @brief 解析 DATA 帧负载
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        bool parse_payload(const uint8_t* data, size_t length) override;

        /**
         * @brief 解析完整 DATA 帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        bool parse(const uint8_t* data, size_t length) override;
    };

    /**
     * @brief WINDOW_UPDATE 帧
     * 
     * 用于实现 HTTP/2 流量控制，更新接收窗口大小。
     */
    class WindowUpdateFrame : public Http2Frame {
    public:
        uint32_t window_size_increment;  ///< 窗口大小增量

        /**
         * @brief 解析 WINDOW_UPDATE 帧负载
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        bool parse_payload(const uint8_t* data, size_t length) override;

        /**
         * @brief 解析完整 WINDOW_UPDATE 帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        bool parse(const uint8_t* data, size_t length) override;

        /**
         * @brief 序列化 WINDOW_UPDATE 帧
         * @return 序列化后的字节数组
         */
        std::vector<uint8_t> serialize() const override;
    };

    /**
     * @brief GOAWAY 帧
     * 
     * 用于优雅关闭连接，通知客户端停止创建新流。
     */
    class GoAwayFrame : public Http2Frame {
    public:
        uint32_t last_stream_id;  ///< 最后处理的流 ID
        uint32_t error_code;      ///< 错误码
        std::string debug_data;   ///< 调试数据

        /**
         * @brief 解析 GOAWAY 帧负载
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        bool parse_payload(const uint8_t* data, size_t length) override;

        /**
         * @brief 解析完整 GOAWAY 帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        bool parse(const uint8_t* data, size_t length) override;

        /**
         * @brief 序列化 GOAWAY 帧
         * @return 序列化后的字节数组
         */
        std::vector<uint8_t> serialize() const override;
    };

    /**
     * @brief RST_STREAM 帧
     * 
     * 用于立即终止一个流。
     */
    class RstStreamFrame : public Http2Frame {
    public:
        uint32_t error_code;  ///< 错误码

        /**
         * @brief 解析 RST_STREAM 帧负载
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        bool parse_payload(const uint8_t* data, size_t length) override;

        /**
         * @brief 解析完整 RST_STREAM 帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        bool parse(const uint8_t* data, size_t length) override;

        /**
         * @brief 序列化 RST_STREAM 帧
         * @return 序列化后的字节数组
         */
        std::vector<uint8_t> serialize() const override;
    };

    /**
     * @brief PING 帧
     * 
     * 用于测量连接的往返时间和验证连接是否存活。
     */
    class PingFrame : public Http2Frame {
    public:
        /**
         * @brief 检查是否是 PING 响应
         * @return 是响应返回 true
         */
        bool is_ack() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::ACK); }

        /**
         * @brief 解析 PING 帧负载
         * @param data 负载数据指针
         * @param length 负载长度
         * @return 解析成功返回 true
         */
        bool parse_payload(const uint8_t* data, size_t length) override;

        /**
         * @brief 解析完整 PING 帧
         * @param data 帧数据指针
         * @param length 帧长度
         * @return 解析成功返回 true
         */
        bool parse(const uint8_t* data, size_t length) override;
    };

    /**
     * @brief CONTINUATION 帧
     * 
     * 用于延续 HEADERS 帧的头部块（当头部块太大无法在单个帧中传输时）。
     */
    class ContinuationFrame : public Http2Frame {
    public:
        /**
         * @brief 检查是否设置 END_HEADERS 标志
         * @return 设置返回 true
         */
        bool end_headers() const { return header.flags & static_cast<uint8_t>(Http2FrameFlag::END_HEADERS); }
    };

    /**
     * @brief HTTP/2 连接前置帧
     * 
     * HTTP/2 客户端必须首先发送的特殊字符串，用于标识 HTTP/2 连接。
     */
    class Http2ConnectionPreface {
    public:
        inline static const std::string CLIENT_PREFACE = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";  ///< 客户端前置字符串
        static const size_t PREFACE_LENGTH = 24;  ///< 前置字符串长度

        /**
         * @brief 检查数据是否是 HTTP/2 前置帧
         * @param data 数据指针
         * @param length 数据长度
         * @return 是前置帧返回 true
         */
        static bool is_preface(const uint8_t* data, size_t length);
    };

} // namespace crow
#pragma once
#include<asio.hpp>
#include "Route.h"
#include "Parse.h"
#include "Middleware.h"
#include <fstream>
#include <asio/ssl.hpp>
#include"util.h"
#include "config.h"
#include "Http2Frame.h"
#include"Http2Stream.h"
#include"Hpack.h"
#include <arpa/inet.h> // 用于 ntohl/htonl
#include <cstring>     // 用于 std::memcpy
#define SESSION_CLASS_DEFINED
#include "LogMacros.h"
#include <deque>
#include <unordered_set>
#include <algorithm>
#include <spdlog/spdlog.h>

namespace crow
{
    // 1. 先把这个函数声明在上面（可以只写声明，实现放后面）
    void do_http2_preface_read();

    //给SSL加密流起一个别名
    using ssl_socket = asio::ssl::stream<asio::ip::tcp::socket>;

    //会话类，处理客户端连接
    class Session :public std::enable_shared_from_this<Session> {
    public:
        //接受ssl_socket,替换元老普通的asio::ip::tcp::socket连接
           // 在构造函数中初始化
        Session(ssl_socket socket, Route& route, std::vector<std::shared_ptr<IMiddleware>> middlewares) :
            socket_(std::move(socket)), route_(route), middlewares_(middlewares),
            strand_(asio::make_strand(socket_.get_executor())) {
            stream_manager_ = std::make_unique<Http2StreamManager>();

            //记录日志
            session_id_ = generate_session_id();
            trace_id_ = generate_trace_id();
            
            try {
                client_ip_ = socket_.lowest_layer().remote_endpoint().address().to_string();
            } catch (...) {
                client_ip_ = "unknown";
            }
            
            SPDLOG_INFO("[Session:{}] New connection from {}, trace_id={}", 
                        session_id_, client_ip_, trace_id_);
        }

        // 禁用拷贝，允许移动
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;
        Session(Session&&) = default;
        Session& operator=(Session&&) = default;

        //获取信息
        uint64_t get_session_id() const { return session_id_; }
        const std::string& get_client_ip() const { return client_ip_; }
        const std::string& get_trace_id() const { return trace_id_; }
        
        // 便捷日志方法
        void log_trace(const std::string& msg, uint32_t stream_id = 0) {
            STREAM_LOG(TRACE, shared_from_this(), stream_id, "{}", msg);
        }
        
        void log_debug(const std::string& msg, uint32_t stream_id = 0) {
            STREAM_LOG(INFO, shared_from_this(), stream_id, "{}", msg);
        }
        
        void log_error(const std::string& msg, uint32_t stream_id = 0) {
            STREAM_LOG(ERROR, shared_from_this(), stream_id, "{}", msg);
        }

        // 标记流已成功处理（用于GOAWAY帧的last_stream_id）
        void mark_stream_processed(uint32_t stream_id) {
            if (stream_manager_) {
                stream_manager_->update_last_processed_stream_id(stream_id);
                STREAM_LOG(INFO, shared_from_this(), stream_id, "流标记为已成功处理");
            }
        }


        //启动会话，异步读写
        void start() {
            ScopedTimer timer("start,启动会话，开启异步读写", shared_from_this());

            //在https加密的情况下必须先进行加密握手，握手之后才可以进行异步读
            auto self = shared_from_this();

            // 🌟 新增：在握手前设置 SNI/ALPN 回调
            //这里的客户端证书直接验证通过，在生产环境下是绝对禁止的
            socket_.set_verify_callback([](bool, asio::ssl::verify_context&) { return true; });

            // 设置证书验证（至少 verify_peer）
           // socket_.set_verify_mode(asio::ssl::ve rify_peer);
           // socket_.set_verify_callback([](bool preverified, asio::ssl::verify_context& ctx) {
           //     // 实现实际验证逻辑
           //     return preverified; // 简单示例
           // });

            socket_.async_handshake(asio::ssl::stream_base::server,
                [this, self](const asio::error_code& ec) {
                    if (!ec) {
                        SESSION_LOG(INFO, self, "SSL握手成功");
#ifdef ENABLE_HTTP2
                        // ==============================================
                        // ✅ 【正确】官方 API 读取 ALPN 协商结果（无坑！）
                        // ==============================================
                        const unsigned char* alpn_data = nullptr;
                        unsigned int alpn_len = 0;
                        //获取协商结果
                        SSL_get0_alpn_selected(socket_.native_handle(), &alpn_data, &alpn_len);

                        if (alpn_data && alpn_len == 2 &&
                            memcmp(alpn_data, "h2", 2) == 0) {
                            negotiated_protocol_ = ProtocolVersion::HTTP_2_0;
                            SESSION_LOG(INFO, self, "协议协商成功，客户端IP: {}，协议: HTTP2", 
                                    client_ip_);
                            // do_read(); // ❌ 注释掉这行，否则会崩
                            // 这里可以正式进入 HTTP/2 流程了
                            do_http2_handshake();//直接http2.0握手读取数据帧了
                            //do_read(); 
                        } else {
                            negotiated_protocol_ = ProtocolVersion::HTTP_1_1;
                            SESSION_LOG(INFO, self, "协议协商成功，客户端IP: {}，协议: HTTP1.1", 
                                    client_ip_);
                            do_read();
                        }
#else
                        negotiated_protocol_ = ProtocolVersion::HTTP_1_1;
                        SESSION_LOG(INFO, self, "客户端IP: {} ,仅支持: HTTP/1.1", client_ip_);
                        do_read();
#endif
                    } else {
                        SESSION_LOG(ERROR, self, "SSL握手失败: {}, 错误码: {}", ec.message(), ec.value());
                    }
                }
            );
        }

        // ==========================================
        // 1. 在 Session 类中增加一个公共方法，供用户主动向客户端发消息
        // ==========================================
        void send_ws_string(const std::string& message) {
            auto self = shared_from_this();
            // 🌟 必须用 asio::post 投递到 Session 自己的执行上下文中，保证线程安全！
            asio::post(socket_.get_executor(), [this, self, message]() {
                //只有当这个消息队列为空的时候，确保底层的TCP流在同一时刻仅仅传输一条信息，保证不会乱
                bool write_in_progress = !ws_write_queue_.empty();
                ws_write_queue_.push_back(message); // 放入队列
                if (!write_in_progress) {
                    do_ws_write_next(); // 如果当前没在发消息，就开始发
                }
                });
        }
        // ==========================================

        void setClean(std::function<void()> fun) {
            clean = std::move(fun);
        }

        ~Session() {
            SPDLOG_INFO("[Session] 析构函数被调用，会话ID: {}, trace_id: {}", session_id_, trace_id_);
            // 什么都不做，让成员自然析构
            if (clean) {
                SPDLOG_INFO("[Session] 执行clean回调");
                clean();
                SPDLOG_INFO("[Session] clean回调执行完毕");
            } else {
                SPDLOG_INFO("[Session] clean回调为空");
            }
        }

    private:
        ssl_socket socket_; //会话时客户端的socket信息
        Route& route_;
        //缓冲区
        enum { max_buffer_length = 4096 };
        char buffer_[max_buffer_length] = { 0 };

        //添加大文件异步发送的缓冲池32KB和文件流
        std::shared_ptr<std::ifstream> ifs;
        char file_buffer_[32768];

        //设置session会话结束的时候的回调函数
        std::function<void()> clean;

        //设置这个会话所要使用的中间层
        std::vector<std::shared_ptr<IMiddleware>> middlewares_;

        // 在 Session 类的 private 区域添加一个成员变量，用来缓存读到的数据
        std::string read_buffer_;

        //WebSocket的专属缓冲
        char ws_header_[2];
        std::string ws_payload_;

        // 在 Session.h 类的 private 区域新增三个变量：
        WebSocketRule* ws_rule_ = nullptr; // 当前连接命中的 WS 路由规则，里面保存有该路由下的各种回调函数
        std::vector<std::string> ws_write_queue_; // 🌟 多线程安全的消息发送队列
        bool ws_is_closed_ = false; // 防止重复触发 close


        //设置支持http2的协议枚举
        // 在 Session 类的 private 区域添加
        enum class ProtocolVersion {
            UNKNOWN,
            HTTP_1_0,
            HTTP_1_1,
            HTTP_2_0,
            WEBSOCKET
        };

        ProtocolVersion negotiated_protocol_ = ProtocolVersion::UNKNOWN;

        // 并发控制
        asio::strand<asio::any_io_executor> strand_;

        // HTTP/2.0 相关成员
        std::vector<uint8_t> http2_read_buffer_; //读取的缓冲区
        std::unique_ptr<Http2Frame> current_frame_; //读取的帧基类指针
        size_t frame_bytes_needed_ = 0; //还需要读取多少字节，才能完成当前帧的解析
        /**
        初始值 = 0
        代表：没有正在解析的帧，接下来要读 9 字节固定帧头。
        读完 9 字节帧头
        解析出帧长度 header.length
        计算：总需要字节 = 9 + length
        frame_bytes_needed_ = 总字节 - 已读字节
        继续读负载
        每读一点，就减少这个值
        值 = 0
        代表：一个完整的帧读取完毕，可以解析处理了。
         */

        
        // HTTP/2.0 流管理器
        std::unique_ptr<Http2StreamManager> stream_manager_;
        
         // ✅ 1. 每个 Session 拥有自己独立且唯一的编解码器（生命周期与TCP连接同步）
        HpackEncoder hpack_encoder_;
        HpackDecoder hpack_decoder_; 
        
        // ✅ 2. 增加一把锁：保护多流并发响应时，HPACK 编码与发送队列写入的强一致性
        std::mutex hpack_encode_mutex_;
        

        // 待发送的帧队列 (已弃用旧的 http2_write_queue_，改用调度系统)
        std::deque<std::vector<uint8_t>> http2_control_queue_; // 控制帧队列（Stream 0），优先级最高
        std::deque<uint32_t> http2_ready_streams_;             // 待发送数据的流 ID 队列 (Round-Robin)
        //起到一个去重的作用，避免同一个流频繁多次加入发送就绪队列上
        std::unordered_set<uint32_t> http2_streams_in_queue_;  // 记录流是否已经在调度队列中
        bool http2_write_in_progress_ = false; //是否有数据正在发送
        std::atomic<bool> is_closing_{false};  // 标记会话是否正在关闭

        // CONTINUATION 帧处理状态
        uint32_t pending_headers_stream_id_ = 0;
        std::vector<uint8_t> pending_headers_block_;

        //是 HTTP/2 流量控制的连接级窗口**，用于限制整个连接上所有流的总数据发送量。**
        uint32_t connection_window_size_ = 65535; // 连接级流量控制窗口
        uint32_t initial_window_size_ = 65535;    // 初始窗口大小（用于 SETTINGS_INITIAL_WINDOW_SIZE 更新）

        //日志操作对象
        uint64_t session_id_;                    // 唯一会话ID
        std::string client_ip_;                  // 客户端IP（用于日志）
        std::string trace_id_;                   // 请求追踪ID



        // 替换原来的 do_read()
        void do_read() {
            auto self = shared_from_this();
            // 异步读取一些数据（追加到 read_buffer_ 后面）
            socket_.async_read_some(asio::buffer(buffer_, max_buffer_length),
                [this, self](const asio::error_code& ec, std::size_t read_bytes) {
                    if (ec) {
                        if (ec == asio::error::eof) {
                            std::cout << "Client disconnected: " << socket_.lowest_layer().remote_endpoint().address() << std::endl;
                        } else {
                            std::cerr << "Read error: " << ec.message() << std::endl;
                        }
                        return;
                    }

                    // 1. 将新读到的数据追加到缓冲区
                    read_buffer_.append(buffer_, read_bytes);

                    // 2. 检查是否读到了完整的 HTTP 头 (即是否遇到了 \r\n\r\n)
                    size_t header_end = read_buffer_.find("\r\n\r\n");
                    if (header_end == std::string::npos) {
                        // 还没读到头，继续读
                        do_read();
                        return;
                    }

                    // 3. 尝试从头里面提取 Content-Length
                    // 这里我们简单解析一下，看看还需要读多少 Body
                    size_t content_length = 0;
                    bool has_body = false;

                    // 简单的查找 Content-Length (为了不依赖 parse_request，这里手动找一下)
                    std::string heards = read_buffer_.substr(0, header_end);//获得头部数据

                    //转化为小写方便统一操作
                    std::transform(heards.begin(), heards.end(), heards.begin(), ::tolower);

                    //查找一下content-length
                    size_t pos = heards.find("content-length:");

                    //如果有数据部分
                    if (pos != std::string::npos) {
                        has_body = true;
                        //数据的开始部分
                        size_t value_start = pos + 15;
                        //找到下一个\r\n
                        size_t value_end = heards.find("\r\n", value_start);
                        //如果这个键值对是最后一个了、
                        if (value_end == std::string::npos) value_end = heards.size();//就在最后
                        try {
                            content_length = std::stoul(heards.substr(value_start, value_end - value_start));
                        }
                        catch (const std::exception& e) {
                            std::cerr << e.what() << std::endl;
                        }
                    }

                    // 4. 计算当前已经拥有的 Body 长度
                    size_t current_body_len = read_buffer_.size() - (header_end + 4);

                    // 5. 判断数据是否收齐
                    if (!has_body || current_body_len >= content_length) {
                        // 数据收齐了！开始解析
                        Request req;
                        if (!parse_request(read_buffer_, req)) {
                            //=====解析失败的逻辑，
                            Response res;
                            res.status = HttpStatus::BAD_REQUEST;
                            res.body = "BAD_REQUEST";
                            do_write(req, res);
                            return;
                        }

                        //新增拦截 WebSocket 升级请求
                        auto upgrade_it = req.headers.find("upgrade");
                        if (upgrade_it != req.headers.end() && isequal(upgrade_it->second, "websocket")) {
                            // 🌟 查找有没有给这个路径注册 WebSocket！
                            WebSocketRule* ws_rule = route_.match_ws(req.path);
                            if (ws_rule) {
                                auto key_it = req.headers.find("sec-websocket-key");
                                if (key_it != req.headers.end()) {
                                    //获得两边协议升级所用的密钥，然会写个响应报文过去
                                    std::string client_key = key_it->second;
                                    std::string accept_key = ws_util::calculate_accept_key(client_key);
                                    std::string res_str = "HTTP/1.1 101 Switching Protocols\r\n"
                                        "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                                        "Sec-WebSocket-Accept: " + accept_key + "\r\n\r\n";

                                    auto res_ptr = std::make_shared<std::string>(res_str);
                                    asio::async_write(socket_, asio::buffer(*res_ptr),
                                        [this, res_ptr, self, ws_rule](const asio::error_code& ec, size_t) {
                                            if (!ec) {
                                                read_buffer_.clear();
                                                // 保存当前命中规则，也就是根据路由找到的路由规则类，里面存放了回调函数
                                                ws_rule_ = ws_rule;

                                                // 🌟 触发用户的 on_open 业务回调！
                                                if (ws_rule_->open_handler) ws_rule_->open_handler(self);

                                                do_ws_read_header();
                                            }
                                        }
                                    );
                                    return;
                                }
                            }
                        }

                        HandlerFunc func = route_.match(req);
                        Response res;

                        // 执行中间件 (保持原样)
                        int pass_count = 0;
                        bool iscontinue = true;
                        for (const auto& middle : middlewares_) {
                            if (!middle->before_handle(req, res)) {
                                iscontinue = false;
                                break;
                            }
                            pass_count++;
                        }
                        if (iscontinue) {
                            if (func) {
                                func(req, res);
                            } else {
                                res.status = HttpStatus::NOT_FOUND;
                                res.body = "NOT_FOUND";
                            }
                        }
                        for (int i = pass_count - 1; i >= 0; --i) {
                            middlewares_[i]->after_handle(req, res);
                        }

                        do_write(req, res);

                        // 🔔 重要：处理完请求后清空缓冲区，以便处理下一个请求 (长连接)
                        read_buffer_.clear();
                    } else {
                        // ❌ 还没收齐 Body，继续读
                        do_read();
                    }
                }
            );
        }

        //========================================解析websock帧=========================================
                    /**
                     * text

          0                   1                   2                   3
          0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
         +-+-+-+-+-------+-+-------------+-------------------------------+
         |F|R|R|R| opcode|M| Payload len |    Extended payload length    |
         |I|S|S|S|  (4)  |A|     (7)     |             (16/64)           |
         |N|V|V|V|       |S|             |   (if payload len==126/127)   |
         | |1|2|3|       |K|             |                               |
         +-+-+-+-+-------+-+-------------+ - - - - - - - - - - - - - - - +
         |     Extended payload length continued, if payload len == 127  |
         + - - - - - - - - - - - - - - - +-------------------------------+
         |                               |Masking-key, if MASK set to 1  |
         +-------------------------------+-------------------------------+
         | Masking-key (continued)       |          Payload Data         |
         +-------------------------------- - - - - - - - - - - - - - - - +
         :                     Payload Data continued ...                :
         + - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - +
         |                     Payload Data continued ...                |
         +---------------------------------------------------------------+

        字段详解

            FIN (1 bit)：是否为最后一个分片（1 表示结束，0 表示后续还有分片）。

            RSV1, RSV2, RSV3 (各 1 bit)：保留位，必须为 0，除非协商了扩展。

            Opcode (4 bits)：操作码，定义帧类型：

                0x0：延续帧（continuation frame）

                0x1：文本帧（UTF-8 文本）

                0x2：二进制帧

                0x8：连接关闭帧（close）

                0x9：ping 帧

                0xA：pong 帧

                其他值保留。

            MASK (1 bit)：是否掩码（客户端发送给服务器的帧必须置 1，服务器发送给客户端的帧必须置 0）。

            Payload length (7 bits, 或 7+16, 或 7+64)：有效载荷长度：

                如果值在 0~125，表示实际载荷长度。

                如果值为 126，则后面 2 字节（16 位无符号整数）表示实际长度。

                如果值为 127，则后面 8 字节（64 位无符号整数）表示实际长度。

            Masking-key (0 或 4 字节)：如果 MASK=1，则后面 4 字节是掩码密钥；否则没有。

            Payload Data：实际数据，如果使用了掩码，则每个字节需与掩码密钥按位异或解码。
                     */
                     //读取websocket的2字节帧头
        void do_ws_read_header() {
            auto self = shared_from_this();
            //使用async_read严格读指定字节数
            asio::async_read(socket_, asio::buffer(ws_header_, 2),
                [this, self](const asio::error_code& ec, size_t read_bytes) {
                    if (ec) {
                        //出错的情况
                        socket_.lowest_layer().close();
                        return;
                    }
                    //读取前两个字节
                    /*
                        FIN (1 bit)：是否为最后一个分片（1 表示结束，0 表示后续还有分片）。

                        RSV1, RSV2, RSV3 (各 1 bit)：保留位，必须为 0，除非协商了扩展。

                        Opcode (4 bits)：操作码，定义帧类型：

                            0x0：延续帧（continuation frame）

                            0x1：文本帧（UTF-8 文本）

                            0x2：二进制帧

                            0x8：连接关闭帧（close）

                            0x9：ping 帧

                            0xA：pong 帧

                            其他值保留。
                    */
                    uint8_t b1 = ws_header_[0];
                    /*
                        MASK (1 bit)：是否掩码（客户端发送给服务器的帧必须置 1，服务器发送给客户端的帧必须置 0）。

                        Payload length (7 bits, 或 7+16, 或 7+64)：有效载荷长度：

                            如果值在 0~125，表示实际载荷长度。

                            如果值为 126，则后面 2 字节（16 位无符号整数）表示实际长度。

                            如果值为 127，则后面 8 字节（64 位无符号整数）表示实际长度。
                    */
                    uint8_t b2 = ws_header_[1];

                    //判断是否为最后一帧，即fin是否为1,那么就需要第一个字节跟1000 0000进行与运算
                    bool fin = (b1 & 0x80) != 0;
                    //判断操作码，那就是跟后面4位进行与运算，即 0000 1111
                    uint8_t opcode = b1 & 0x0F;
                    //判断是否有掩码
                    bool mask = (b2 & 0x80) != 0;
                    //找负载长度 0111 1111
                    uint64_t payload_len = b2 & 0x7F;

                    if (opcode == 0x8) {
                        //客户端发来断开请求
                        std::cout << "[websock] 客户端请求断开连接" << std::endl;
                        handle_ws_close();//底层还是tcp的断开连接
                        return;
                    }

                    //这里为了方便，先支持126以下字节的通信
                    //mask为1表示客户端发消息
                    if (payload_len < 126 && mask) {
                        //读取并解除掩码
                        do_ws_read_payload(payload_len);
                    } else {
                        std::cerr << "[WebSocket] 暂不支持大帧或无掩码帧" << std::endl;
                        socket_.lowest_layer().close();
                    }
                }
            );
        }

        ////读取并解除掩码
        void do_ws_read_payload(size_t length) {
            auto self = shared_from_this();
            //Masking-key (0 或 4 字节)：如果 MASK=1，则后面 4 字节是掩码密钥；否则没有。
            //客户端发来的消息必有4字节的言马 MASK Key
            ws_payload_.resize(4 + length);

            asio::async_read(socket_, asio::buffer(ws_payload_.data(), ws_payload_.size()),
                [this, self, length](const asio::error_code& ec, std::size_t read_bytes) {
                    if (ec) {
                        socket_.lowest_layer().close();
                        return;
                    }

                    //提取4字节的掩码密钥
                    uint8_t mask_key[4] = {
                        static_cast<uint8_t>(ws_payload_[0]), static_cast<uint8_t>(ws_payload_[1]),
                        static_cast<uint8_t>(ws_payload_[2]), static_cast<uint8_t>(ws_payload_[3])
                    };

                    //异或解码
                    std::string message;
                    message.resize(length);
                    for (size_t i = 0;i < length;++i) {
                        message[i] = ws_payload_[i + 4] ^ mask_key[i % 4];
                    }

                    std::cout << "收到WebSocket消息：" << message << std::endl;

                    // 🌟 触发用户的 on_message 业务回调！
                    if (ws_rule_ && ws_rule_->message_handler) {
                        ws_rule_->message_handler(self, message);
                    }

                    // 读完这一帧，继续死循环等待下一帧
                    do_ws_read_header();

                }
            );
        }

        //向浏览器发送websocket帧
       // 4. 替换你原来的 do_ws_write，改为使用队列的 do_ws_write_next：
        void do_ws_write_next() {
            if (ws_write_queue_.empty()) return;
            std::string message = ws_write_queue_.front(); // 取出队头消息

            std::vector<uint8_t> frame; //创建ws帧
            frame.push_back(0x81);
            frame.push_back(static_cast<uint8_t>(message.size())); // 暂只支持<126字节的小消息
            frame.insert(frame.end(), message.begin(), message.end());

            auto frame_ptr = std::make_shared<std::vector<uint8_t>>(std::move(frame));
            auto self = shared_from_this();

            asio::async_write(socket_, asio::buffer(*frame_ptr),
                [this, self, frame_ptr](const asio::error_code& ec, std::size_t) {
                    if (!ec) {
                        ws_write_queue_.erase(ws_write_queue_.begin()); // 发完就从队列移除
                        do_ws_write_next(); // 继续发下一条！
                    } else {
                        handle_ws_close(); // 出错就断开
                    }
                }
            );
        }

        void do_write(Request& req, Response& res) {
            auto self = shared_from_this();

            //判断是否是长链接，并在响应头中加上（如果之前没有的话）
            auto it = res.headers.find("connection");
            if (req.keep_alive_) {
                if (it == res.headers.end()) {
                    res.headers["connection"] = "keep-alive";
                }
            } else {
                if (it == res.headers.end()) {
                    res.headers["connection"] = "close";
                }
            }

            //判断是否是HEAD方法
            if (req.method == HttpMethod::HEAD) {
                res.skip_body = true;
            }

            //打印响应消息
            //std::cout << res.to_string() << std::endl;

            //判断是否是大文件读写,并且不是HEAD方法时
            bool is_big_file = !res.file_path.empty() && !res.skip_body;
            std::string file_path = res.file_path; //提取文件路径
            bool keep_alive = req.keep_alive_; //提取是否长链接

            //res_str如果要是局部变量，那么在异步操作中可能提前释放，不安全,所以要变成智能指针且在lambda函数中捕获
            auto res_str = std::make_shared<std::string>(res.to_string());

            //异步写
            asio::async_write(socket_, asio::buffer(*res_str),
                [this, self, keep_alive, res_str, file_path, is_big_file](const asio::error_code& ec, std::size_t write_byte) {

                    if (ec) {
                        std::cerr << "write error" << std::endl;
                        return;
                    }

                    //判断是否为大文件响应
                    if (is_big_file) {
                        //打开文件流
                        ifs = std::make_shared<std::ifstream>(file_path, std::ios::binary);
                        //执行大文件读取
                        if (ifs->is_open()) {
                            do_write_file(keep_alive);
                        } else {
                            if (keep_alive) do_read();
                            else socket_.lowest_layer().close();
                        }

                    } else {
                        //是否递归写入(普通小文件)
                        if (keep_alive) {
                            do_read();
                        } else {
                            socket_.lowest_layer().close();
                        }
                    }

                }
            );
        }


        //执行异步大文件读取然后发送http响应操作
        void do_write_file(bool keep_alive) {
            auto self = shared_from_this();

            //从文件中读取一段数据（最多32K）到缓冲区
            ifs->read(file_buffer_, sizeof(file_buffer_));
            std::streamsize bytes_read = ifs->gcount();//获得实际读取到的数据

            if (bytes_read > 0) {
                //有数据就发
                asio::async_write(socket_, asio::buffer(file_buffer_),
                    [this, self, keep_alive](const asio::error_code& ec, std::size_t write_bytes) {
                        if (ec) {
                            ifs.reset();
                            return;
                        }
                        //发送成功之后继续发送，直到发送完全
                        do_write_file(keep_alive);
                    }
                );
            } else {
                //文件读取完毕
                ifs.reset();
                if (keep_alive) {
                    do_read();//长链接就继续等待下一次http请求
                } else {
                    socket_.lowest_layer().close();
                }
            }

        }


        // 3. 增加一个统一安全的 WS 关闭函数，并在出错或断开时调用它：
        void handle_ws_close() {
            if (!ws_is_closed_) {
                ws_is_closed_ = true; //避免重复关闭
                // 🌟 触发用户的 on_close 业务回调！
                if (ws_rule_ && ws_rule_->close_handler) {
                    ws_rule_->close_handler(shared_from_this());
                }
                socket_.lowest_layer().close();  //调用最底层tcp、关闭连接
            }
        }


        // 🌟 新增：HTTP/2.0 握手
        void do_http2_handshake() {

            ScopedTimer timer("do_http2_handshake,http2握手操作", shared_from_this());

            auto self = shared_from_this();

            // 先读取连接前言
            http2_read_buffer_.resize(Http2ConnectionPreface::PREFACE_LENGTH);

            asio::async_read(socket_, asio::buffer(http2_read_buffer_),
                [this, self](const asio::error_code& ec, size_t bytes_read) {
                    if (ec) {
                        SESSION_LOG(ERROR, self, "[HTTP/2] 读取连接前言失败", ec.message());
                        return;
                    }

                    if (!Http2ConnectionPreface::is_preface(http2_read_buffer_.data(), bytes_read)) {
                        SESSION_LOG(ERROR, self,  "[HTTP/2] 无效的连接前言");
                        socket_.lowest_layer().close();
                        return;
                    }

                    std::string str(http2_read_buffer_.begin(), http2_read_buffer_.end());
                    SESSION_LOG(INFO, self, "[HTTP/2] 收到有效连接前言{}",str);

                    // 发送服务器连接（SETTINGS 帧）
                    SESSION_LOG(INFO, self, "[HTTP/2] 收到前言后发送设置帧设置参数");
                    send_http2_settings();

                    // 开始读取帧
                    do_http2_read_frame();
                }
            );
        }

        //读取一个完整的帧，然后交给对应的帧解析函数处理
        void do_http2_read_frame() {
            ScopedTimer timer("do_http2_read_frame,读取帧操作", shared_from_this());

            if (is_closing_) {
                SESSION_LOG(INFO, shared_from_this(), "当前处于关闭状态，不能继续读取");
                return;
            }
            auto self = shared_from_this();

            // ======================================
            // 状态1：还没开始读 → 先读 9 字节帧头
            // ======================================
            if (frame_bytes_needed_ == 0) {
                // 读取帧头（9字节）
                frame_bytes_needed_ = Http2FrameHeader::SIZE;
                http2_read_buffer_.resize(Http2FrameHeader::SIZE);
                SESSION_LOG(INFO, self, "当前准备读取该帧的帧头，初始化缓冲区的长度，预计读取的大小为 {}", frame_bytes_needed_);
            }
            // 异步读取：通过 strand 序列化
            SESSION_LOG(INFO, self, "读取完消息后交给strand顺序执行去");
            asio::async_read(socket_, asio::buffer(http2_read_buffer_.data(), frame_bytes_needed_),
                asio::bind_executor(strand_, [this, self](const asio::error_code& ec, size_t bytes_read) {
                    if (is_closing_) {
                        SESSION_LOG(INFO, self, "当前处于关闭状态，不能继续读取");
                        return;
                    }       
                    if (ec) {
                        if (ec != asio::error::operation_aborted) {
                            SESSION_LOG(ERROR, self, "帧读取失败：{}",ec.message());
                            handle_http2_error();
                        }
                        return;
                    }
                    //这个是判断后续继续读取负载的时候不再解析帧头，而是去读取数据
                    if (!current_frame_) {
                        SESSION_LOG(INFO, self, "开始解析帧头");
                        // 解析帧头
                        Http2FrameHeader header{};
                        if (!Http2FrameHeader::parse(http2_read_buffer_.data(), header)) {
                            SESSION_LOG(ERROR, self, "无效的帧头");
                            handle_http2_error();
                            return;
                        }
                        SESSION_LOG(INFO, self, "帧头解析成功，具体信息如下：{}",header.to_string());
                        //拿到当前帧以及类型
                        current_frame_ = Http2Frame::create_frame(header);

                        if (header.length > 0) {
                            frame_bytes_needed_ = header.length;//更新还需要多少字节才读取完整个帧
                            http2_read_buffer_.resize(frame_bytes_needed_);
                            STREAM_LOG(INFO, self, header.get_stream_id(),
                                "当前帧存在负载，还需要读取 {} 字节", frame_bytes_needed_);
                            // 继续读取负载
                            STREAM_LOG(INFO, self, header.get_stream_id(),
                                "继续把读取该帧负载的任务扔到strand顺序执行");
                            asio::post(strand_, [this, self]() {
                                do_http2_read_frame();
                            });
                            return;
                        } else {
                            // 🔥 长度为 0 的帧，直接处理
                            STREAM_LOG(INFO, self, header.get_stream_id(),
                                "当前帧没有存在负载，直接去处理");
                            process_http2_frame(std::move(current_frame_));
                            SESSION_LOG(INFO, self, "重置当前帧以及还需要读取的字节数量");
                            current_frame_.reset();
                            frame_bytes_needed_ = 0;
                        }
                    } else {
                        // 解析帧负载
                        if (!current_frame_->parse_payload(http2_read_buffer_.data(), bytes_read)) {
                            STREAM_LOG(ERROR, self, current_frame_->header.get_stream_id(),"解析帧负载失败");
                            handle_http2_error();
                            return;
                        }
                        //交给任务函数出路接收到的帧
                        STREAM_LOG(INFO, self, current_frame_->header.get_stream_id(),
                                "解析帧负载成功，开始处理该帧");
                        process_http2_frame(std::move(current_frame_));
                        // 🔥 重置状态：准备读下一帧
                        SESSION_LOG(INFO, self, "重置当前帧以及还需要读取的字节数量");
                        current_frame_.reset();
                        frame_bytes_needed_ = 0;
                    }

                    // 继续读取下一帧
                    SESSION_LOG(INFO, shared_from_this(), "上一帧已经交给处理函数，在strand中顺序处理下一帧");
                        asio::post(strand_, [this, self]() {
                        do_http2_read_frame();
                    });
                })
            );
        }

        //处理http2客户端发来的header帧，解析请求行以及请求头的内容，随后较个处理请求的函数
        void process_headers_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_headers_frame,处理头部帧的操作", shared_from_this());

            // 防御性检查：确保 stream_manager_ 不为空
            if (!stream_manager_) {
                SESSION_LOG(ERROR, shared_from_this(), "stream_manager_ 为空，无法处理 HEADERS 帧");
                return;
            }

            auto headers_frame = dynamic_cast<HeadersFrame*>(frame.get());
            if (!headers_frame) {
                SESSION_LOG(INFO, shared_from_this(), "当前header帧是空帧");
                return;
            }

            uint32_t stream_id = headers_frame->header.stream_id;
            // 🌟 增加日志：清楚地看到客户端终于发来请求头了
            STREAM_LOG(INFO, shared_from_this(), stream_id,
                "收到 HEADERS 帧, end_stream={}, block_size={}",
                (headers_frame->end_stream() ? "true" : "false"),
                headers_frame->header_block.size());
            
            if (stream_id == 0) {
                STREAM_LOG(ERROR, shared_from_this(), stream_id,
                    "收到 HEADERS 帧，但是其流id为0,表示为控制帧，出现错误，直接断开连接，发和哦客户端goway");
                send_http2_goaway(static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR), 0, "HEADERS on stream 0");
                return;
            }

            // 检查是否正在等待另一个流的 CONTINUATION
            if (pending_headers_stream_id_ != 0) {
                SESSION_LOG(INFO, shared_from_this(),
                    "当前正在等待其他流的CONTINUATION，不应该到这里，直接给客户端会goaway");
                send_http2_goaway(static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR), 0, "HEADERS while waiting for CONTINUATION");
                return;
            }

            auto stream = stream_manager_->get_stream(stream_id);
            if (!stream) {
                SESSION_LOG(INFO, shared_from_this(),
                    "当前流不存在，创建一个新的流");
                stream = stream_manager_->create_stream(stream_id);
                if (!stream) {
                    SESSION_LOG(ERROR, shared_from_this(),
                        "新流创建失败");
                    send_http2_goaway(static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR),
                                      stream_manager_->get_last_processed_stream_id(),
                                      "Failed to create stream");
                    return;
                }
            }

            if (!headers_frame->end_headers()) {
                // 开启 CONTINUATION 序列，暂存当前块
                pending_headers_stream_id_ = stream_id;
                pending_headers_block_ = headers_frame->header_block;
                /*
                    当头部过大时，后续的帧将会以 CONTINUATION 帧的形式发送

                    保存：在 HEADERS 帧处理时，保存 END_STREAM 标志
                    传递：通过流对象传递给后续的 CONTINUATION 帧
                    使用：当头部块完整时，用暂存值决定是否结束请求
                */

                stream->set_pending_end_stream(headers_frame->end_stream());
                STREAM_LOG(INFO, shared_from_this(), stream_id,
                    "帧过大，一次性处理不完，开启 CONTINUATION 序列，后续的帧将会以 CONTINUATION 帧的形式发送");
                return;
            }

            // 只有一帧，直接处理
            STREAM_LOG(INFO, shared_from_this(), stream_id, "开始处理 HEADERS 块解码");
            if (!stream->process_headers(headers_frame->header_block, headers_frame->end_stream(), hpack_decoder_)) {
                STREAM_LOG(ERROR, shared_from_this(), stream_id, "process_headers 失败 (HPACK 错误)");
                send_http2_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::COMPRESSION_ERROR));
                if (stream_manager_) stream_manager_->remove_stream(stream_id);
                // 从调度队列中清除
                http2_streams_in_queue_.erase(stream_id);
                auto it = std::find(http2_ready_streams_.begin(), http2_ready_streams_.end(), stream_id);
                if (it != http2_ready_streams_.end()) http2_ready_streams_.erase(it);
                return;
            }
            STREAM_LOG(INFO, shared_from_this(), stream_id, "HEADERS 解码成功");

            //当前请求没有请求体的情况，请求的所有内容全在这个header帧里面，直接处理就好了
            if (headers_frame->end_stream() || stream->is_request_complete()) {
                STREAM_LOG(INFO, shared_from_this(), stream_id,
                    " 当前客户端的请求所有内容全在这个header帧里面，直接处理就好了");
                handle_http2_request(stream);
            }
        }

        //处理http2客户端发来的数据帧，解析完之后会放到该流对象request的bosy里面，然后执行处理请求的函数
        void process_data_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_data_frame,处理数据帧的操作", shared_from_this());

            auto data_frame = dynamic_cast<DataFrame*>(frame.get());
            if (!data_frame) {
                SESSION_LOG(INFO, shared_from_this(), "当前 data 帧是空帧");
                return;
            }

            uint32_t stream_id = frame->header.stream_id;
            bool end_stream = data_frame->end_stream();

            STREAM_LOG(INFO, shared_from_this(), stream_id,
                "收到 DATA 帧, size={}, end_stream={}",
                data_frame->data.size(),
                (end_stream ? "true" : "false"));

            auto stream = stream_manager_->get_stream(stream_id);
            if (!stream) {
                STREAM_LOG(ERROR, shared_from_this(), stream_id,
                    "当前流已经关闭了，直接发送RST_STREAM重置");
                // 如果流已经关闭，收到数据帧可能需要发送 RST_STREAM 或者忽略（取决于流状态）
                // 这里简单发送 RST_STREAM
                send_http2_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::STREAM_CLOSED));
                return;
            }

            if (!stream->process_data(data_frame->data, end_stream)) {
                STREAM_LOG(ERROR, shared_from_this(), stream_id,
                    "解析data帧中的数据失败，直接发送RST_STREAM重置");
                send_http2_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::FLOW_CONTROL_ERROR));
                return;
            }

            // 如果请求完整，开始处理业务逻辑
            if (stream->is_request_complete()) {
                STREAM_LOG(INFO, shared_from_this(), stream_id,
                    "当前已经解析完客户端请求的所有data帧了，前面也已经解析完所有head帧了，接下来开始处理请求");
                handle_http2_request(stream);
            }
        }

        //当请求的head帧过大一帧发不完，就来限就会进入continuation序列，
        //接下来的head帧的后面内容为continuation帧
        void process_continuation_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_continuation_frame,处理延续帧的操作", shared_from_this());

            auto cont_frame = dynamic_cast<ContinuationFrame*>(frame.get());
            if (!cont_frame) {
                SESSION_LOG(INFO, shared_from_this(), "当前 ContinuationFrame 帧是空帧");
                return;
            }

            uint32_t stream_id = frame->header.stream_id;
            if (stream_id != pending_headers_stream_id_) {
                SESSION_LOG(ERROR, shared_from_this(), 
                    "当前的流ID：{}，和之前记录的流ID：{} 不一致",stream_id,pending_headers_stream_id_);
                send_http2_goaway(static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR), 0, "CONTINUATION stream mismatch");
                return;
            }

            // 拼接 payload (CONTINUATION 的整个 payload 都是 header block fragment)
            pending_headers_block_.insert(pending_headers_block_.end(), cont_frame->payload.begin(), cont_frame->payload.end());

            if (cont_frame->end_headers()) {
                auto stream = stream_manager_->get_stream(stream_id);
                if (stream) {
                    bool end_stream = stream->get_pending_end_stream();

                    if (!stream->process_headers(pending_headers_block_, end_stream, hpack_decoder_)) {
                        STREAM_LOG(ERROR, shared_from_this(), pending_headers_stream_id_,
                            "该head帧解析失败，这个时候请求的头部所有信息已集齐，但是解析失败了");
                        send_http2_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::COMPRESSION_ERROR));
                    } else if (end_stream || stream->is_request_complete()) {
                        STREAM_LOG(INFO, shared_from_this(), pending_headers_stream_id_,
                            "当前客户端的请求所有内容全在这个header帧里面，直接处理就好了");
                        handle_http2_request(stream);
                    }
                }

                // 重置状态
                pending_headers_stream_id_ = 0;
                pending_headers_block_.clear();
                STREAM_LOG(INFO, shared_from_this(), stream_id, "CONTINUATION 序列结束");
            }
        }

        //处理从客户端发送来的重置帧操作
        void process_rst_stream_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_rst_stream_frame,处理重置流帧的操作", shared_from_this());

            uint32_t stream_id = frame->header.stream_id;
            STREAM_LOG(INFO, shared_from_this(), stream_id, "收到 RST_STREAM 帧");
            if (stream_manager_) {
                stream_manager_->remove_stream(stream_id);
                SESSION_LOG(INFO, shared_from_this(), "已移除流：{}", stream_id);
            }
        }

        //收到完整的帧之后交给对应解析函数进行处理
        void process_http2_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_http2_frame,将帧交给具体函数进行解析", shared_from_this());

            if (!frame) {
                SESSION_LOG(INFO, shared_from_this(), "收到了空帧，丢弃");
                return;
            }

            // 将位域成员复制到局部变量以避免位域引用问题
            uint32_t stream_id = frame->header.get_stream_id();
            uint32_t length = frame->header.length;
            uint8_t flags = frame->header.flags;
            uint8_t type = frame->header.type;

            STREAM_LOG(INFO, shared_from_this(), stream_id,
                "刚刚从客户端解析成功的是 {} 帧，现在交给对应的处理函数",
                Http2Frame::type_to_string(type));

            switch (static_cast<Http2FrameType>(type)) {
                //处理设置帧
                case Http2FrameType::SETTINGS:
                    process_settings_frame(std::move(frame));
                        break;

            //处理头部帧
                case Http2FrameType::HEADERS: {
                        auto headers_frame = dynamic_cast<HeadersFrame*>(frame.get());
                        if (headers_frame) {
                            process_headers_frame(std::move(frame));
                        }
                        break;
                    }
            //处理数据帧
                case Http2FrameType::DATA: {
                    auto data_frame = dynamic_cast<DataFrame*>(frame.get());
                    if (data_frame) {
                        process_data_frame(std::move(frame));
                    }
                    break;
                }

            //处理更新窗口请求
                case Http2FrameType::WINDOW_UPDATE: {
                    auto window_frame = dynamic_cast<WindowUpdateFrame*>(frame.get());
                    if (window_frame) {
                        process_window_update_frame(std::move(frame));
                    }
                    break;
                }

            //处理ping
                case Http2FrameType::PING: {
                    auto ping_frame = dynamic_cast<PingFrame*>(frame.get());
                    if (ping_frame) {
                        process_ping_frame(std::move(frame));
                    }
                    break;
                }
            //处理关闭
                case Http2FrameType::GOAWAY: {
                    auto goaway_frame = dynamic_cast<GoAwayFrame*>(frame.get());
                    if (goaway_frame) {
                        process_goaway_frame(std::move(frame));
                    }
                    break;
                }

                case Http2FrameType::CONTINUATION:
                    process_continuation_frame(std::move(frame));
                    break;

                case Http2FrameType::RST_STREAM: {
                    auto rst_frame = dynamic_cast<RstStreamFrame*>(frame.get());
                    if (rst_frame) {
                        process_rst_stream_frame(std::move(frame));
                    }
                    break;
                }

                default:
                    // 将位域成员复制到局部变量以避免位域引用问题
                    uint32_t stream_id = frame->header.get_stream_id();
                    uint32_t length = frame->header.length;
                    uint8_t flags = frame->header.flags;
                    uint8_t type = frame->header.type;
                    STREAM_LOG(INFO, shared_from_this(), stream_id,
                        "未处理的帧类型: type={}, length={}, flags=0x{:x}",
                        Http2Frame::type_to_string(type),
                        length,
                        static_cast<int>(flags));
                    break;
            }
        }

        //给客户端发送设置帧
        void send_http2_settings() {
            ScopedTimer timer("send_http2_settings,发送设置帧",shared_from_this());

            SettingsFrame frame{};
            frame.header.type = static_cast<uint8_t>(Http2FrameType::SETTINGS);
            frame.header.flags = 0;
            frame.header.stream_id = 0; // 连接控制帧

            // 添加一些基本设置
            frame.settings.push_back({ 0x1, 4096 }); // SETTINGS_HEADER_TABLE_SIZE 头部表大小
            frame.settings.push_back({ 0x2, 0 });    // SETTINGS_ENABLE_PUSH (禁用服务器推送)
            frame.settings.push_back({ 0x3, 100 });  // SETTINGS_MAX_CONCURRENT_STREAMS 最大并发流
            frame.settings.push_back({ 0x4, 65535 });// SETTINGS_INITIAL_WINDOW_SIZE 初始窗口大小
            frame.settings.push_back({ 0x5, 16384 });// SETTINGS_MAX_FRAME_SIZE 最大帧大小

            // 计算帧长度：每个设置项6字节（2字节标识符 + 4字节值）
            frame.header.length = static_cast<uint32_t>(frame.settings.size() * 6);

            STREAM_LOG(INFO, shared_from_this(), static_cast<uint32_t>(frame.header.stream_id),
                "[HTTP/2] 已创建完成设置帧，长度为：{}", static_cast<uint32_t>(frame.header.length));
            
            enqueue_http2_control_frame(frame.serialize());
            
        }

        void handle_http2_error() {

            // 修复1：原子变量不能直接给 fmt 打印，需调用 .load()
            if (is_closing_.exchange(true)) return;

            SESSION_LOG(INFO, shared_from_this(), "当前的是否为关闭状态：{}，准备关闭连接", is_closing_.load());
            
            auto self = shared_from_this();
            SESSION_LOG(INFO, self, "正在关闭连接，清理所有异步操作和队列");

           // 🌟 核心修复：
            // 绝对不要在这里调用 socket_.lowest_layer().cancel() 或 close()！
            // 只要把队列清空，拦截新的操作即可。
            // 正在进行的 async_write 会因为 TCP 层已断开而在下一次系统调用中自然报错（如 Broken pipe），
            // 待所有挂起的回调返回后，Session 将自然析构并安全释放。

            http2_control_queue_.clear();
            http2_ready_streams_.clear();
            http2_streams_in_queue_.clear();
            http2_write_in_progress_ = false;
        };
    
    
        //处理设置帧，然后发送设置帧的确认信息
        void process_settings_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_settings_frame,处理设置帧的操作", shared_from_this());

            auto settings_frame = dynamic_cast<SettingsFrame*>(frame.get());
            if (!settings_frame) {
                SESSION_LOG(INFO, shared_from_this(), "当前settings帧为空");
                return;
            }

            // 🌟 如果这是对我们发出的 SETTINGS 的 ACK，直接返回，不再回复
            if (settings_frame->header.flags & static_cast<uint8_t>(Http2FrameFlag::ACK)) {
                STREAM_LOG(INFO, shared_from_this(),
                    settings_frame->header.get_stream_id(),
                    "这是对我们发出的 SETTINGS 的 ACK，无需进行其他操作");
                return;
            }

            STREAM_LOG(INFO, shared_from_this(),
                    settings_frame->header.get_stream_id(),
                "接收到的客户端的seetting帧，设置的项数为 {}",
                settings_frame->settings.size());

            // 处理 SETTINGS 参数
            for (const auto& setting : settings_frame->settings) {
                switch (setting.identifier) {
                    case 0x1: // SETTINGS_HEADER_TABLE_SIZE
                        hpack_encoder_.set_dynamic_table_size(setting.value);
                        STREAM_LOG(INFO, shared_from_this(),
                            settings_frame->header.get_stream_id(),
                            "客户端设置头部表大小: {}", setting.value);
                        break;
                    case 0x2: // SETTINGS_ENABLE_PUSH
                        STREAM_LOG(INFO, shared_from_this(),
                            settings_frame->header.get_stream_id(),
                            "客户端设置服务器推送: {}", setting.value);
                        // 服务器推送功能，目前未实现
                        break;
                    case 0x3: // SETTINGS_MAX_CONCURRENT_STREAMS
                        if (stream_manager_) {
                            stream_manager_->set_max_concurrent_streams(setting.value);
                            STREAM_LOG(INFO, shared_from_this(),
                                settings_frame->header.get_stream_id(),
                                "客户端设置最大并发流数: {}", setting.value);
                        }
                        break;
                    case 0x4: // SETTINGS_INITIAL_WINDOW_SIZE
                        if (stream_manager_) {
                            // 计算新旧初始窗口大小的差值
                            int32_t delta = static_cast<int32_t>(setting.value) - static_cast<int32_t>(initial_window_size_);
                            if (delta != 0) {
                                // 更新所有现有流的窗口大小
                                for (auto& [stream_id, stream] : stream_manager_->get_all_streams()) {
                                    stream->apply_window_size_delta(delta);
                                }
                                // 更新初始窗口大小记录
                                initial_window_size_ = setting.value;
                                STREAM_LOG(INFO, shared_from_this(),
                                    settings_frame->header.get_stream_id(),
                                    "客户端设置初始窗口大小: {} (delta: {})", setting.value, delta);
                            }
                        }
                        break;
                    case 0x5: // SETTINGS_MAX_FRAME_SIZE
                        if (setting.value < 16384 || setting.value > 16777215) {
                            // 协议错误，应发送 GOAWAY
                            send_http2_goaway(static_cast<uint32_t>(ErrorCode::PROTOCOL_ERROR),
                                              stream_manager_->get_last_processed_stream_id(),
                                              "Invalid MAX_FRAME_SIZE setting");
                            return;
                        }
                        STREAM_LOG(INFO, shared_from_this(),
                            settings_frame->header.get_stream_id(),
                            "客户端设置最大帧大小: {}", setting.value);
                        break;
                    default:
                        STREAM_LOG(INFO, shared_from_this(),
                            settings_frame->header.get_stream_id(),
                            "忽略未知设置标识符: {}", setting.identifier);
                        break;
                }
            }

             STREAM_LOG(INFO, shared_from_this(),
                    settings_frame->header.get_stream_id(),
                "已经设置完毕客户端传来的参数，接下来发送ACK确认帧");
            // 发送 SETTINGS ACK
            send_http2_settings_ack();
        }

        //处理发过来的http2请求，找到相关请求路由，执行中间件以及对用逻辑函数，建对应响应，然后在才转为帧send_http2_response发出去
        void handle_http2_request(std::shared_ptr<Http2Stream> stream) {
            ScopedTimer timer("handle_http2_request,处理HTTP/2请求的操作，生成响应交给流", shared_from_this());

            uint32_t stream_id = stream->get_id();
            STREAM_LOG(INFO, shared_from_this(), stream_id, "开始进入业务逻辑处理");

            auto request = stream->get_request();
            if (!request) {
                STREAM_LOG(ERROR, shared_from_this(), stream_id, "流没有有效的请求对象");
                return;
            }
            
            STREAM_LOG(INFO, shared_from_this(), stream_id, "处理请求: {}", request->path);
            
            // 使用现有路由系统处理请求
            HandlerFunc func = route_.match(*request);
            auto response = std::make_shared<Response>();//整个响应
            
            // 执行中间件
            int pass_count = 0;
            bool iscontinue = true;
            for (const auto& middle : middlewares_) {
                if (!middle->before_handle(*request, *response)) {
                    iscontinue = false;
                    break;
                }
                pass_count++;
            }
            
            if (iscontinue) {
                if (func) {
                    func(*request, *response);
                } else {
                    response->status = HttpStatus::NOT_FOUND;
                    response->body = "NOT_FOUND";
                }
            }
            
            for (int i = pass_count - 1; i >= 0; --i) {
                middlewares_[i]->after_handle(*request, *response);
            }

            

            // 设置响应
            stream->set_response(response); 

            STREAM_LOG(INFO, shared_from_this(), stream_id, "响应已构建完成，并写入流中");

            // 发送响应帧
            send_http2_response(stream);
        }

        //发出http2.0的响应
        void send_http2_response(std::shared_ptr<Http2Stream> stream) {
            ScopedTimer timer("send_http2_response,发出响应", shared_from_this());

            auto self = shared_from_this();
            uint32_t stream_id = stream->get_id();

            // 🌟 投递到 strand，保证线程安全地操作调度队列
            STREAM_LOG(INFO, self, stream_id, "将交叉写入网卡的操作放入strand中顺序执行");

            asio::post(strand_, [this, self, stream_id]() {
                if (is_closing_) return;
                if (http2_streams_in_queue_.find(stream_id) == http2_streams_in_queue_.end()) {
                    //当前要发送的流在就绪队列中不存在，那么就放进去
                    http2_ready_streams_.push_back(stream_id);
                    http2_streams_in_queue_.insert(stream_id);
                }

                if (!http2_write_in_progress_) {
                    do_http2_write_next();
                }
            });
        }

        // 统一写入循环：支持优先级和帧交织发送（多路复用核心）
        void do_http2_write_next() {
            ScopedTimer time("do_http2_write_next,帧写入操作", shared_from_this());

            auto self = shared_from_this();

            // 🌟 核心修复：如果标记为关闭，立马截断写入循环，不要再产生新的 async_write
            if (is_closing_.load()) {
                http2_write_in_progress_ = false;
                return;
            }

            std::vector<uint8_t> frame_to_send; //本次将要发送的帧

            // 优先级 1：优先发送控制帧（Stream 0）
            if (!http2_control_queue_.empty()) {
                frame_to_send = std::move(http2_control_queue_.front());
                http2_control_queue_.pop_front();
            }
            // 优先级 2：轮询（Round-Robin）发送数据流帧
            else if (!http2_ready_streams_.empty()) {
                // 检查连接级窗口
                /*
                    窗口检查不放最前面的原因：
                    ✅ 协议要求：控制帧不受流量控制
                    ✅ 功能必需：窗口为0时仍需发送PING/GOAWAY等关键帧
                    ✅ 优先级合理：控制信息优先于数据
                    ✅ 资源优化：避免DATA帧阻塞控制帧
                */
                if (connection_window_size_ == 0) {
                    SESSION_LOG(INFO, self, "当前连接的窗口为0,已阻塞所有流的发送");
                    http2_write_in_progress_ = false; //设置当前没有帧发送，以便控制帧能够直接发出去
                    return; // 整体连接被阻塞，等待 WINDOW_UPDATE
                }

                //获得就绪流队列中的头部，拿到流id
                uint32_t stream_id = http2_ready_streams_.front();
                http2_ready_streams_.pop_front();
                http2_streams_in_queue_.erase(stream_id);

                SESSION_LOG(INFO, self, "成功拿到要发送的流ID：{}", stream_id);

                //获取该流
                auto stream = stream_manager_->get_stream(stream_id);

                if (stream) {

                    STREAM_LOG(INFO, self, stream_id,
                        "成功获得该流，当前连接的窗口大小为 {}，当前流的窗口大小为 {}",
                        connection_window_size_, stream->get_window_size());
                    
                    std::vector<std::vector<uint8_t>> frames{};
                    {
                        // 仅在 HPACK 编码时加锁，保护动态表状态
                        std::lock_guard<std::mutex> lock(hpack_encode_mutex_);

                        STREAM_LOG(INFO, self, stream->get_id(), "开始获取响应帧数组");

                        frames = stream->get_response_frames(hpack_encoder_, connection_window_size_, self,1);
                        STREAM_LOG(INFO, self, stream->get_id(), "获取响应帧数组结束，大小为 {}",frames.size());
                    }

                    if (!frames.empty()) {
                        // 取出当前生成的一个帧发送（HEADERS 或者是 DATA 分片）
                        frame_to_send = std::move(frames[0]);

                        // 如果是 DATA 帧，扣除连接窗口和流窗口
                        if (frame_to_send.size() > Http2FrameHeader::SIZE &&
                            frame_to_send[3] == static_cast<uint8_t>(Http2FrameType::DATA)) {
                            size_t payload_len = frame_to_send.size() - Http2FrameHeader::SIZE;
                            if (payload_len <= connection_window_size_) {
                                connection_window_size_ -= payload_len;
                                // 同时减少流窗口
                                stream->update_window_size(-static_cast<int32_t>(payload_len));
                            } else {
                                // 这种情况不应该发生，因为 get_response_frames 应该遵守窗口
                                // 但为了鲁棒性，我们只发窗口允许的部分（这里简化处理）
                                STREAM_LOG(ERROR, self, stream_id, "流量控制错误: 数据大小({})超过连接窗口({})，帧将不被发送",
                                         payload_len, connection_window_size_);
                                connection_window_size_ = 0;
                                // 窗口不足，不发送这个帧
                                return;
                            }
                        }

                        // 核心：交织逻辑。如果该流还有更多数据并且正处于开启状态，将其放回队尾排队
                        /*
                            ✅ 实现流级流量控制：防止单个流耗尽资源
                            ✅ 避免无效排队：窗口为0的流不应占用调度资源
                            ✅ 支持精细控制：每个流独立控制发送速率
                        */
                        if (stream->is_writable() && stream->get_window_size() > 0) {
                            http2_ready_streams_.push_back(stream_id);
                            http2_streams_in_queue_.insert(stream_id);
                        }
                    }
                }
            }

            if (frame_to_send.empty()) {
                SESSION_LOG(INFO, self, "当前的frame_to_send是空的");
                http2_write_in_progress_ = false;
                // 如果队列空了，检查一下是否有新流进来了
                if (!http2_control_queue_.empty() || !http2_ready_streams_.empty()) {
                    SESSION_LOG(INFO, self, "当前的frame_to_send是空的,但是立马又有新的数据要发送了");
                    do_http2_write_next();
                }
                return;
            }

            //将条件改为现在有数据要发送
            http2_write_in_progress_ = true;
            auto frame_ptr = std::make_shared<std::vector<uint8_t>>(std::move(frame_to_send));

            /*

                send_http2_response() 
                    ↓ (asio::post到strand)
                do_http2_write_next()          // 在strand中执行
                    ↓
                get_response_frames()          // 在strand中执行（生成帧）
                    ↓
                asio::async_write()            // 后台异步I/O
                    ↓ (asio::bind_executor绑定strand)
                回调函数                        // 在strand中执行
                    ↓
                do_http2_write_next()          // 递归，仍在strand中

            */
            SESSION_LOG(INFO, self, "将当前要发送的帧丢给strand顺序发送");
            asio::async_write(socket_, asio::buffer(*frame_ptr),
                asio::bind_executor(strand_, [this, self, frame_ptr](const asio::error_code& ec, size_t) {
                    uint8_t frame_type = (*frame_ptr)[3];
                    std::string type_name = Http2Frame::type_to_string(frame_type);

                    // 正确解析流ID（字节5-8，网络字节序）
                    uint32_t raw_stream_net;
                    std::memcpy(&raw_stream_net, &(*frame_ptr)[5], 4);
                    uint32_t raw_stream = ntohl(raw_stream_net);
                    uint32_t stream_id = raw_stream & 0x7FFFFFFF; // 去掉保留位

                    if (!ec) {

                        STREAM_LOG(INFO, self, stream_id,
                            "已发送{}帧，发送大小为{}", type_name, frame_ptr->size());
                        //🌟 安全关闭修复：检查刚发完的是不是 GOAWAY 帧
                        // 这样就保证了没有任何并发的写入操作进行时关闭 Socket
                        if (frame_ptr->size() >= Http2FrameHeader::SIZE &&
                            (*frame_ptr)[3] == static_cast<uint8_t>(Http2FrameType::GOAWAY)) {
                            STREAM_LOG(INFO, self, stream_id,"GOAWAY 帧已发送完毕，安全断开连接");
                            // asio::error_code ignore_ec;
                            // socket_.lowest_layer().shutdown(asio::ip::tcp::socket::shutdown_both, ignore_ec);
                            // socket_.lowest_layer().close(ignore_ec);
                            // 不立即关闭socket，让连接自然关闭，避免段错误
                            // 继续处理下一个帧（可能没有），以便正确清理状态
                            do_http2_write_next();
                            return;
                        }
                        do_http2_write_next(); // 发送成功，递归处理下一个帧
                    } else {
                        if (ec != asio::error::operation_aborted) {
                            STREAM_LOG(INFO, self, stream_id,"发送{}帧失败: {}",type_name, ec.message());
                        }
                        http2_write_in_progress_ = false;
                        // 写失败也触发错误处理，确保连接正确关闭
                        handle_http2_error();
                        }
                    }
                )
            );
        }

        // 辅助函数：将控制帧加入高优先级队列并启动发送
        void enqueue_http2_control_frame(std::vector<uint8_t> frame) {
            ScopedTimer timer("enqueue_http2_control_frame,将控制帧入队操作", shared_from_this());
           

            auto self = shared_from_this();

             // 修复3：外部应该使用 frame 而不是未定义的 f
            if (frame.size() > 3) {
                SESSION_LOG(INFO, self, "将 {} 帧放到strand的工作队列，长度为 {}", 
                            Http2Frame::type_to_string(frame[3]), frame.size());
            }
            
            //SESSION_LOG(INFO, self, "将 {} 帧放到strand的工作队列，长度为 {}", Http2Frame::type_to_string(f[3]), f.size());

            //将匿名函数（执行入队的操作）仍给strand顺序执行
            asio::post(strand_, [this, self, f = std::move(frame)]() mutable {
                /*
                    is_closing_ 是原子布尔标志，在 handle_http2_error() 或收到 GOAWAY 帧时设置为 true
                    表示连接已经进入关闭流程
                */

                 // 如果帧太小，无法判断类型，直接拒绝
                if (f.size() < Http2FrameHeader::SIZE) {
                    SESSION_LOG(INFO, self, "连接关闭时收到过小帧，大小: {}", f.size());
                    return;
                }

                if (is_closing_) {
                   
                    
                    // 检查帧类型
                    if (f[3] != static_cast<uint8_t>(Http2FrameType::GOAWAY)) {
                        SESSION_LOG(INFO, self, "连接关闭时丢弃非GOAWAY帧，类型: {}", Http2Frame::type_to_string(f[3]));
                        return;
                    }
                    
                    // 只有GOAWAY帧能通过
                    SESSION_LOG(INFO, self, "连接关闭时允许GOAWAY帧");
                }


                http2_control_queue_.push_back(std::move(f));
                SESSION_LOG(INFO, self, "成功向控制帧队列插入 {} 帧",
                    Http2Frame::type_to_string(http2_control_queue_.back()[3]));

                if (!http2_write_in_progress_) {
                    SESSION_LOG(INFO, self, "此时没有数据正在发送，发送该 {} 帧",
                        Http2Frame::type_to_string(http2_control_queue_.back()[3]));
                    do_http2_write_next();
                }
            });
        }


        //给客户端发出设置帧的确认信号
        void send_http2_settings_ack() {
            ScopedTimer timer("send_http2_ping_ack,发送setting ack帧", shared_from_this());
            SESSION_LOG(INFO, shared_from_this(), "开始构建settings_ack帧");
            SettingsFrame frame{};
            frame.header.type = static_cast<uint8_t>(Http2FrameType::SETTINGS);
            frame.header.flags = static_cast<uint8_t>(Http2FrameFlag::ACK);
            frame.header.stream_id = 0;
            frame.header.length = 0; // ACK 帧没有负载

            enqueue_http2_control_frame(frame.serialize());
            SESSION_LOG(INFO, shared_from_this(), "已入队 SETTINGS ACK");
        }


        // 错误码定义 (RFC 7540 Section 11.4)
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

        //解析客户端发来的窗口更新帧（分为连接级的和流级的窗口变更）
        void process_window_update_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_window_update_frame,处理窗口更新帧的操作", shared_from_this());

            // 防御性检查：确保 stream_manager_ 不为空
            if (!stream_manager_) {
                SESSION_LOG(ERROR, shared_from_this(), "stream_manager_ 为空，无法处理 WINDOW_UPDATE 帧");
                return;
            }

            auto window_frame = dynamic_cast<WindowUpdateFrame*>(frame.get());
            if (!window_frame) {
                SESSION_LOG(INFO, shared_from_this(), "当前settings帧为空");
                return;
            }

            uint32_t increment = window_frame->window_size_increment;
            uint32_t stream_id = frame->header.stream_id;

            STREAM_LOG(INFO, shared_from_this(), stream_id,
                "收到 WINDOW_UPDATE, increment={}", increment);

            if (increment == 0) {
                STREAM_LOG(ERROR, shared_from_this(), stream_id, "无效的窗口增量: 0");
                // 根据 RFC 7540 Section 6.9，增量为0是协议错误
                if (stream_id == 0) {
                    STREAM_LOG(ERROR, shared_from_this(), stream_id, "连接级错误，触发关闭流程");
                    handle_http2_error(); // 连接级错误，触发关闭流程
                } else {
                    STREAM_LOG(ERROR, shared_from_this(), stream_id, "流级错误，关闭该流");
                    send_http2_rst_stream(stream_id, static_cast<uint32_t>(ErrorCode::FLOW_CONTROL_ERROR));
                }
                return;
            }

            // 更新窗口大小
            if (stream_id == 0) {
                // 连接级窗口更新 (影响所有流)
                SESSION_LOG(INFO, shared_from_this(), "连接级窗口更新: +{}", increment);

                uint64_t new_window = static_cast<uint64_t>(connection_window_size_) + increment;
                if (new_window > 0x7FFFFFFF) {
                    STREAM_LOG(ERROR, shared_from_this(), stream_id, "发生错误，连接窗口溢出");
                    send_http2_goaway(static_cast<uint32_t>(ErrorCode::FLOW_CONTROL_ERROR),
                                      stream_manager_->get_last_processed_stream_id(),
                                      "Window overflow");
                    handle_http2_error();
                    return;
                }
                connection_window_size_ = static_cast<uint32_t>(new_window);
                SESSION_LOG(INFO, shared_from_this(), "当前连接窗口为: {}", connection_window_size_);

                // 🌟 核心：连接窗口打开后，所有被阻塞的流都可能恢复 
                if (connection_window_size_ > 0) {
                    // 唤醒所有活跃流并尝试发送，获取整个连接的所有流
                    auto active_ids = stream_manager_->get_active_stream_ids();
                    for (uint32_t sid : active_ids) {
                        //依次判断是否在待三发送队列里面
                        if (http2_streams_in_queue_.find(sid) == http2_streams_in_queue_.end()) {
                            auto stream = stream_manager_->get_stream(sid);
                            if (stream && stream->get_window_size() > 0) {
                                http2_ready_streams_.push_back(sid);
                                http2_streams_in_queue_.insert(sid);
                            }
                        }
                    }
                    if (!http2_write_in_progress_ && (!http2_ready_streams_.empty() || !http2_control_queue_.empty())) {
                        do_http2_write_next();
                    }
                }
            } else {
                // 流级窗口更新
                auto stream = stream_manager_->get_stream(stream_id);
                if (stream) {
                    stream->update_window_size(increment);
                    STREAM_LOG(INFO, shared_from_this(), stream_id, "流窗口更新: +{}", increment);

                    // 🌟 核心：当窗口从 0 变为正数时，如果该流有数据待发，将其重新加入调度队列
                    if (stream->get_window_size() > 0) {
                        if (http2_streams_in_queue_.find(stream_id) == http2_streams_in_queue_.end()) {
                            http2_ready_streams_.push_back(stream_id);
                            http2_streams_in_queue_.insert(stream_id);
                            if (!http2_write_in_progress_) {
                                do_http2_write_next();
                            }
                        }
                    }
                } else {
                    STREAM_LOG(ERROR, shared_from_this(), stream_id, "WINDOW_UPDATE 对应不存在的流");
                }
            }
        }
        
        //解析客户端发来的ping帧
        void process_ping_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_ping_frame,处理ping帧的操作", shared_from_this());

            auto ping_frame = dynamic_cast<PingFrame*>(frame.get());
            if (!ping_frame) {
                SESSION_LOG(INFO, shared_from_this(), "当前 ping 帧为空");
                return;
            }

            bool is_ack = ping_frame->is_ack();
            uint32_t stream_id = frame->header.stream_id;
            
            if (stream_id != 0) {
                SESSION_LOG(ERROR, shared_from_this(), "PING 帧的流ID必须为0，实际为: {}", stream_id);
                return;
            }
            
            if (frame->payload.size() != 8) {
                SESSION_LOG(ERROR, shared_from_this(), "PING 帧负载长度必须为8字节，实际为: {}", frame->payload.size());
                return;
            }
            
            if (is_ack) {
                // 这是对我们之前发送的PING的回应
                SESSION_LOG(INFO, shared_from_this(), "收到 PING ACK");
                // 可以计算RTT时间
            } else {
                // 客户端发来的PING，需要回复ACK
                SESSION_LOG(INFO, shared_from_this(), "收到 PING 请求，回复 ACK");
                send_http2_ping_ack(frame->payload);
            }
        }

        //解析客户端发来的goaway帧
        void process_goaway_frame(std::unique_ptr<Http2Frame> frame) {
            ScopedTimer timer("process_goaway_frame,处理goaway帧的操作", shared_from_this());

            auto goaway_frame = dynamic_cast<GoAwayFrame*>(frame.get());
            if (!goaway_frame) {
                SESSION_LOG(INFO, shared_from_this(), "当前 goaway 帧为空");
                return;
            }

            //获取最后一次发送的流id
            uint32_t last_stream_id = goaway_frame->last_stream_id;
            uint32_t error_code = goaway_frame->error_code; //错误码
            std::string debug_data = goaway_frame->debug_data; //deug信息

            SESSION_LOG(INFO, shared_from_this(),
                "收到 GOAWAY 帧: last_stream={}, error_code={}, debug_data={}",
                last_stream_id, error_code, (debug_data.empty() ? "无" : debug_data));
            
            // 停止接受新流（ID大于last_stream_id的流）
            // 继续处理已接受的流直到完成
            // 然后优雅关闭连接

            // 🌟 核心修复：收到 GOAWAY 后，进入相同的安全关闭流
            handle_http2_error();


            // SESSION_LOG(INFO, shared_from_this(), "连接将被优雅关闭");

            // // 标记连接正在关闭，防止后续读写
            // is_closing_ = true;

            // auto self = shared_from_this();
            // asio::post(strand_, [this, self]() {
            //     asio::error_code ec;
            //     // 直接断开 TCP 层，不要用 SSL shutdown
            //     if(socket_.lowest_layer().is_open()) {
            //         socket_.lowest_layer().close(ec);
            //     }
            // });

            // 标记连接即将关闭
            // socket_.lowest_layer().close(); // 可以立即关闭，或等待当前流完成
            // SESSION_LOG(INFO, shared_from_this(), "连接将被优雅关闭");

            // // 标记连接正在关闭，防止后续读写
            // is_closing_ = true;

            // // 立即关闭连接，因为客户端已经发送了 GOAWAY
            // /*
            //     1. asio::post 将关闭操作放入 strand_ 的执行队列
            //     2. strand_ 确保：之前通过它提交的所有操作都已完成
            //     3. 然后执行关闭操作（此时没有其他并发操作）
            //     4. 关闭完成后，后续通过 strand_ 提交的操作会看到 is_closing_ = true
            // */
            // auto self = shared_from_this();
            // asio::post(strand_, [this, self]() {
            //     asio::error_code ec;
            //     socket_.lowest_layer().shutdown(asio::ip::tcp::socket::shutdown_both, ec);
            //     socket_.lowest_layer().close(ec);
            // });
            
            // // 发送 FIN 帧确认（可选）
            // // 实际实现应该等待所有流处理完成再关闭
        }
        

        // 辅助函数：发送 PING ACK
        void send_http2_ping_ack(const std::vector<uint8_t>& opaque_data) {
            ScopedTimer timer("send_http2_ping_ack,发送ping ack帧", shared_from_this());
            if (opaque_data.size() != 8) {
                SESSION_LOG(ERROR, shared_from_this(), "发生错误，PING 数据必须为8字节");
                return;
            }

            Http2FrameHeader header;
            header.length = 8;
            header.type = static_cast<uint8_t>(Http2FrameType::PING);
            header.flags = static_cast<uint8_t>(Http2FrameFlag::ACK);
            header.stream_id = 0;
            header.reserved = false;

            std::vector<uint8_t> frame;
            frame.resize(Http2FrameHeader::SIZE + 8);
            header.serialize(frame.data());
            std::copy(opaque_data.begin(), opaque_data.end(), frame.begin() + Http2FrameHeader::SIZE);

            enqueue_http2_control_frame(std::move(frame));
            SESSION_LOG(INFO, shared_from_this(), "已入队 PING ACK");
        }
        
        // 辅助函数：发送 GOAWAY 帧
        //GOAWAY 帧的主要作用是告知对方：
        //“我准备挂电话了，或者我遇到了无法恢复的错误，请不要再通过这个连接发起新的请求（流）”。
        /*
            error_code (uint32_t): 错误码。告知对方关闭的原因（如 NO_ERROR 表示正常关闭，PROTOCOL_ERROR 表示协议错误）。
            last_stream_id (uint32_t): 最后一个处理的流 ID。这非常关键，它告诉对方：“ID 小于或等于这个值的请求我都已经开始处理了，比这个值大的请求你可以安全地重试”。
            debug_data (string): 可选。用于存储人类可读的调试信息，帮助定位连接关闭的具体原因
        */
        void send_http2_goaway(uint32_t error_code, uint32_t last_stream_id = 0,
            const std::string& debug_data = "") {
            ScopedTimer timer("send_http2_goaway,发送goaway帧", shared_from_this());

            std::vector<uint8_t> payload;
            payload.resize(8 + debug_data.size());

            // 最后处理的流ID (保留位为0)
            uint32_t raw_last_stream = last_stream_id & 0x7FFFFFFF;
            uint32_t net_last_stream = htonl(raw_last_stream);
            std::memcpy(payload.data(), &net_last_stream, 4);

            SESSION_LOG(INFO, shared_from_this(),
                "正在构建goaway帧，当前最后一个应答的流ID为{},错误信息为 {}",raw_last_stream,debug_data);
            // 错误码
            uint32_t net_error = htonl(error_code);
            std::memcpy(payload.data() + 4, &net_error, 4);

            // 调试数据
            if (!debug_data.empty()) {
                std::copy(debug_data.begin(), debug_data.end(), payload.begin() + 8);
            }

            //构建goway帧的头部
            Http2FrameHeader header;
            header.length = payload.size();
            header.type = static_cast<uint8_t>(Http2FrameType::GOAWAY);
            header.flags = 0;
            header.stream_id = 0;  //// GOAWAY 必须在 0 号流上发送，因为它属于连接控制帧
            header.reserved = false;

            //连接构帧的头部 and 负载内容
            std::vector<uint8_t> frame;
            frame.resize(Http2FrameHeader::SIZE + payload.size());
            header.serialize(frame.data());
            std::copy(payload.begin(), payload.end(), frame.begin() + Http2FrameHeader::SIZE);

            SESSION_LOG(INFO, shared_from_this(),
                "构建完成，即将进入控制帧发送队列");
            enqueue_http2_control_frame(std::move(frame));
            
        }
        
        // 辅助函数：发送 RST_STREAM 帧
        void send_http2_rst_stream(uint32_t stream_id, uint32_t error_code) {
            ScopedTimer timer("send_http2_rst_stream,发送rst帧", shared_from_this());

            std::vector<uint8_t> payload(4);

            // 错误码
            uint32_t net_error = htonl(error_code);
            std::memcpy(payload.data(), &net_error, 4);

            Http2FrameHeader header;
            header.length = 4;
            header.type = static_cast<uint8_t>(Http2FrameType::RST_STREAM);
            header.flags = 0;
            header.stream_id = stream_id;
            header.reserved = false;

            std::vector<uint8_t> frame;
            frame.resize(Http2FrameHeader::SIZE + 4);
            header.serialize(frame.data());
            std::copy(payload.begin(), payload.end(), frame.begin() + Http2FrameHeader::SIZE);

            enqueue_http2_control_frame(std::move(frame));
            STREAM_LOG(INFO, shared_from_this(), stream_id, "已入队 RST_STREAM 帧");
        }
        

    };

    // 实现辅助函数：获取会话ID
    // 这个函数在 LogMacros.h 中声明，用于避免宏中直接调用 Session 成员函数导致的循环依赖问题
    inline uint64_t get_session_id_from_ptr(const std::shared_ptr<Session>& session) {
        return session ? session->get_session_id() : 0;
    }
}


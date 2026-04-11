// include/LogMacros.h
#pragma once
#include "Logger.h"
#include <sstream>
#include <memory>

// 前向声明 Session 类，避免循环依赖
namespace crow {
    class Session;

    // 辅助函数：获取会话ID（避免在宏中直接调用成员函数）
    inline uint64_t get_session_id_from_ptr(const std::shared_ptr<Session>& session);
}

namespace crow {

    // 生成唯一会话ID（线程安全）
    inline uint64_t generate_session_id() {
        static std::atomic<uint64_t> counter{0};
        return ++counter;
    }
    
    // 会话感知日志宏
/*

    level：日志等级（如 INFO, DEBUG）。
    session_ptr：指向你的 Session 对象的指针。
    fmt：用户的格式化字符串。
    ...：用户的可变参数。

    SPDLOG_##level：

        如果你传 INFO，## 会把它粘贴成 SPDLOG_INFO。
        如果你传 ERROR，就变成 SPDLOG_ERROR。

    "[Session:{}] " fmt：

        C/C++ 预处理器会自动将两个相邻的字符串字面量拼接成一个。
        假设你传 "Processing data"，最终编译器看到的是 "[Session:{}] Processing data"。

    ##__VA_ARGS__ 的保命作用：

        如果你写 SESSION_LOG(INFO, sess, "Hello")（没传可变参数），没有 ## 会变成 ..., )（多了个逗号），编译报错。
        有了 ##，它会智能删掉逗号，变成 ...)，安全通过。

*/
    #define SESSION_LOG(level, session_ptr, fmt, ...) \
        if (session_ptr) { \
            SPDLOG_##level("[Session:{}] " fmt, get_session_id_from_ptr(session_ptr), ##__VA_ARGS__); \
        } else { \
            SPDLOG_##level("[Session:unknown] " fmt, ##__VA_ARGS__); \
        }
    
// HTTP/2流感知日志宏

    /*
    stream_id == 0：在 HTTP/2 协议中，流 ID 为 0 表示这是连接层面的控制帧（如 SETTINGS、PING），而不是某个具体的数据流。
    分支逻辑：

    如果是 0：打 [Conn] 标记，表示这是连接管理日志。
    如果非 0：打 [Stream:ID]，方便调试 HTTP/2 多路复用下的具体流状态。

     */
    #define STREAM_LOG(level, session_ptr, stream_id, fmt, ...) \
        if (session_ptr) { \
            if (stream_id == 0) { \
                SPDLOG_##level("[Session:{}][Conn] " fmt, get_session_id_from_ptr(session_ptr), ##__VA_ARGS__); \
            } else { \
                SPDLOG_##level("[Session:{}][Stream:{}] " fmt, get_session_id_from_ptr(session_ptr), stream_id, ##__VA_ARGS__); \
            } \
        }
    
    // 性能追踪工具
    class ScopedTimer {
    public:
        /*
            operation：操作名称（如 "ParseHeaders"）。
            session：可选的 Session 指针（前向声明 class Session，避免循环依赖）。
            初始化列表：

            保存操作名和 Session 指针。
            start_ = steady_clock::now()：记录开始时间。
            注意用 steady_clock（单调时钟），而不是 system_clock（系统时间可能会被用户修改，导致计时为负）。

        */
        ScopedTimer(const std::string& operation, std::shared_ptr<Session> session = nullptr)
            : operation_(operation), session_(session),
            start_(std::chrono::steady_clock::now()) {

            if (session_) {
                SPDLOG_DEBUG("[Session:{}] {} start",
                    get_session_id_from_ptr(session_), operation_);
            } else {
                SPDLOG_DEBUG("[Session:unknown] {} start", operation_);
            }

        }


        /*
            当对象离开作用域（函数返回、throw 异常）时，析构函数自动被调用。
            计算 end - start_，并转换为微秒（μs），精度足够高。
            根据是否有 Session 指针，决定日志格式。
        */
        ~ScopedTimer() {
            auto end = std::chrono::steady_clock::now();
            auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start_);

            if (session_) {
                SPDLOG_DEBUG("[Session:{}] {} completed in {}μs",
                            get_session_id_from_ptr(session_), operation_, duration.count());
            } else {
                SPDLOG_DEBUG("{} completed in {}μs", operation_, duration.count());
            }
        }
        
    private:
        std::string operation_;
        std::shared_ptr<Session> session_;
        std::chrono::steady_clock::time_point start_;
    };
    
    // 请求追踪ID（用于跨服务追踪）
    /*

        std::hex：以十六进制输出，更短更专业。
        std::this_thread::get_id()：混入线程 ID。
        time_since_epoch().count()：混入当前时间戳（纳秒级）。

        组合起来：线程ID-时间戳，在分布式环境下冲突概率极低。

    */
    inline std::string generate_trace_id() {
        std::stringstream ss;
        ss << std::hex << std::this_thread::get_id() 
           << "-" << std::chrono::steady_clock::now().time_since_epoch().count();
        return ss.str();
    }
}
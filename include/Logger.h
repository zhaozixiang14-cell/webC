#pragma once
#include <spdlog/spdlog.h>
#include <spdlog/async.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <memory>
#include <ctime>
#include <cstdio>

namespace crow {
    class Logger {
    public:
        /*
            init 函数参数：

            name：日志器名称（默认 "asio_server"）。
            log_dir：日志文件存储目录（默认 "./logs"）。
            level：全局日志级别
            （默认 info，可选 trace/debug/info/warn/error/critical）。

        */
        static void init(const std::string& name = "asio_server",
                        const std::string& log_dir = "../logs",
                        spdlog::level::level_enum level = spdlog::level::trace);

        // 获取日志器实例（用于自定义格式）
        static std::shared_ptr<spdlog::logger> get();
        
        // 动态调整日志级别
        static void set_level(spdlog::level::level_enum level);
        
        // 手动刷新缓冲区
        static void flush();

        /*
            手动关闭日志系统，等待后台线程处理完队列中的所有日志。
            释放线程池、关闭文件句柄等资源。
            ⚠️ 建议：程序退出前调用 Logger::shutdown()，确保所有日志都被写入文件。
        */
        // 关闭日志系统
        static void shutdown();

        
    private:
        static std::shared_ptr<spdlog::logger> logger_;
    };

}

#pragma once
#include <spdlog/spdlog.h>
#include <spdlog/async.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <memory>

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
                        spdlog::level::level_enum level = spdlog::level::trace) {


            // 从环境变量读取配置
            const char* env_level = std::getenv("LOG_LEVEL");
            if (env_level) {
                std::string level_str(env_level);
                if (level_str == "trace") level = spdlog::level::trace;
                else if (level_str == "debug") level = spdlog::level::debug;
                else if (level_str == "warn") level = spdlog::level::warn;
                else if (level_str == "error") level = spdlog::level::err;
                else if (level_str == "off") level = spdlog::level::off;
            }

            // 创建异步日志器（8192队列最大容量，1个后台线程）
            spdlog::init_thread_pool(8192, 1);
            
            // 控制台输出（彩色）
            /**
                mt 表示 多线程安全（multi-threaded），对应 _st 为单线程版本。
                自动根据日志级别显示颜色（如 error 红色，warn 黄色）。
             */
            auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
            //设置控制台输出的日志级别（仅输出 ≥ level 的日志）。
            console_sink->set_level(level);
            
            // 文件输出（按大小轮转：100MB × 10个文件）
            /*
                文件路径：log_dir + "/" + name + ".log"（如 ./logs/asio_server.log）。
                单个文件大小：1024 * 1024 * 100 = 100MB（超过此大小则创建新文件）。
                保留文件数：10（最多保留 10 个日志文件，旧文件会被自动删除）。
            */
            auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
                log_dir + "/" + name + ".log", 1024 * 1024 * 100, 10
            );
            //文件记录所有级别日志（最详细，包括 trace），便于排查问题。
            file_sink->set_level(spdlog::level::trace);
            
            // 组合多个sink，sinks 向量：将控制台和文件 sink 组合，实现同时输出到多个目标。
            std::vector<spdlog::sink_ptr> sinks{console_sink, file_sink};
            
            // 创建异步日志器
            /**
                name：日志器名称。
                sinks.begin()/sinks.end()：sink 列表的迭代器范围。
                spdlog::thread_pool()：使用之前初始化的全局线程池。
                async_overflow_policy::block：队列满时的策略：

                    block：阻塞等待（不丢失日志，默认）。
                    overrun_oldest：覆盖最旧的日志（非阻塞，可能丢日志）。

             */
            auto logger = std::make_shared<spdlog::async_logger>(
                name, sinks.begin(), sinks.end(),
                spdlog::thread_pool(),
                spdlog::async_overflow_policy::block
            );
            
            // 设置日志格式
            //日期 时间（带毫秒） 日志级别（%^ 开始颜色，%$ 结束颜色）线程 ID 文件名：行号 实际日志消息
            logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] [thread %t] [%s:%#] %v");
            //设置日志器的全局过滤级别（最终输出级别 = logger 级别 ∩ sink 级别）。
            logger->set_level(level);

            //将此日志器设为全局默认，后续可直接用 SPDLOG_XXX 宏（无需手动获取 logger）。
            spdlog::set_default_logger(logger);
            //flush_on(spdlog::level::warn)：遇到 warn 及以上级别日志时，立即刷新缓冲区到文件（防止程序崩溃时丢失日志）。
            spdlog::flush_on(spdlog::level::warn); // WARN以上立即刷新

            //使用默认日志器输出 info 级别日志，参数通过 fmt 库格式化（类似 printf）。
            SPDLOG_INFO("Logger initialized. Level={}, Dir={}",
                       spdlog::level::to_string_view(level), log_dir);
        }


        // 获取日志器实例（用于自定义格式）
        static std::shared_ptr<spdlog::logger> get() {
            return logger_;
        }
        
        // 动态调整日志级别
        static void set_level(spdlog::level::level_enum level) {
            if (logger_) {
                logger_->set_level(level);
                SPDLOG_INFO("Log level changed to {}", spdlog::level::to_string_view(level));
            }
        }
        
        // 手动刷新缓冲区
        static void flush() { if (logger_) logger_->flush(); }

        /*
            手动关闭日志系统，等待后台线程处理完队列中的所有日志。
            释放线程池、关闭文件句柄等资源。
            ⚠️ 建议：程序退出前调用 Logger::shutdown()，确保所有日志都被写入文件。
        */
        // 关闭日志系统
        static void shutdown() { 
            SPDLOG_INFO("Shutting down logger...");
            spdlog::shutdown(); 
        }

        
    private:
        static std::shared_ptr<spdlog::logger> logger_;

        
    };

    inline std::shared_ptr<spdlog::logger> Logger::logger_ = nullptr;

}

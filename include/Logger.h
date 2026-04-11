/**
 * @file Logger.h
 * @brief 日志系统封装
 * 
 * 该文件封装了 spdlog 日志库，提供异步日志记录功能，支持文件轮转和控制台输出。
 * 日志系统采用单例模式，确保全局只有一个日志器实例。
 */

#pragma once
#include <spdlog/spdlog.h>
#include <spdlog/async.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <memory>
#include <ctime>
#include <cstdio>

namespace crow {

    /**
     * @brief 日志系统封装类
     * 
     * 基于 spdlog 实现的异步日志系统，支持：
     * - 控制台彩色输出
     * - 文件轮转（按大小和数量限制）
     * - 多级别日志（trace/debug/info/warn/error/critical）
     * - 线程安全的异步写入
     */
    class Logger {
    public:
        /**
         * @brief 初始化日志系统
         * 
         * 创建异步日志器，配置文件轮转和控制台输出。
         * 调用此方法前会自动清理之前的日志器实例，避免线程池冲突。
         * 
         * @param name 日志器名称（默认 "asio_server"）
         * @param log_dir 日志文件存储目录（默认 "../logs"）
         * @param level 全局日志级别（默认 trace）
         * 
         * @note 可选日志级别：trace < debug < info < warn < error < critical
         */
        static void init(const std::string& name = "asio_server",
                        const std::string& log_dir = "../logs",
                        spdlog::level::level_enum level = spdlog::level::trace);

        /**
         * @brief 获取日志器实例
         * 
         * 返回底层的 spdlog 日志器指针，用于自定义日志格式或高级操作。
         * @return 日志器共享指针
         */
        static std::shared_ptr<spdlog::logger> get();
        
        /**
         * @brief 动态调整日志级别
         * 
         * 在运行时改变日志输出级别，无需重启程序。
         * @param level 新的日志级别
         */
        static void set_level(spdlog::level::level_enum level);
        
        /**
         * @brief 手动刷新日志缓冲区
         * 
         * 将内存中的日志立即写入文件，适用于关键操作后强制刷新。
         */
        static void flush();

        /**
         * @brief 关闭日志系统
         * 
         * 等待后台线程处理完队列中的所有日志，释放线程池和文件句柄。
         * 
         * @warning 建议在程序退出前调用此方法，确保所有日志都被写入文件。
         */
        static void shutdown();

    private:
        static std::shared_ptr<spdlog::logger> logger_;  ///< 日志器实例
    };

}
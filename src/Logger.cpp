#include "../include/Logger.h"

namespace crow {

std::shared_ptr<spdlog::logger> Logger::logger_ = nullptr;

/**
 * @brief 初始化日志系统
 * 
 * @param name 日志器名称（默认 "asio_server"）
 * @param log_dir 日志文件存储目录（默认 "../logs"）
 * @param level 全局日志级别（默认 info，可选 trace/debug/info/warn/error/critical）
 * 
 * 功能说明：
 * - 支持从环境变量 LOG_LEVEL 读取日志级别配置
 * - 创建异步日志器（8192队列最大容量，1个后台线程）
 * - 同时输出到控制台（彩色）和文件（按大小轮转）
 * - 文件轮转策略：100MB × 10个文件
 */
void Logger::init(const std::string& name,
                const std::string& log_dir,
                spdlog::level::level_enum level) {

    // 清理之前可能存在的日志器状态（处理程序异常退出后重新启动的情况）
    spdlog::drop_all();
    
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
    // mt 表示多线程安全（multi-threaded），自动根据日志级别显示颜色
    auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    console_sink->set_level(level);  // 仅输出 ≥ level 的日志
    
    // 文件输出（按大小轮转：100MB × 10个文件）
    // 单个文件超过 100MB 则创建新文件，最多保留 10 个日志文件
    char filename[128];
    time_t now = time(nullptr);
    std::tm tm = *localtime(&now);
    std::sprintf(filename, "%d-%02d-%02d.log",  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        log_dir + "/" + filename, 1024 * 1024 * 100, 10
    );
    file_sink->set_level(spdlog::level::trace);  // 文件记录所有级别日志
    
    // 组合多个sink，实现同时输出到控制台和文件
    std::vector<spdlog::sink_ptr> sinks{console_sink, file_sink};
    
    // 创建异步日志器
    // async_overflow_policy::block：队列满时阻塞等待（不丢失日志）
    auto logger = std::make_shared<spdlog::async_logger>(
        name, sinks.begin(), sinks.end(),
        spdlog::thread_pool(),
        spdlog::async_overflow_policy::block
    );
    
    // 设置日志格式：[时间] [级别] [线程] [文件:行号] 消息
    logger->set_pattern("[%H:%M:%S] [%^%l%$] [thread %t] [%s:%#] %v");
    logger->set_level(level);

    // 将此日志器设为全局默认，后续可直接用 SPDLOG_XXX 宏
    spdlog::set_default_logger(logger);
    spdlog::flush_on(spdlog::level::warn);  // WARN以上级别立即刷新

    SPDLOG_INFO("Logger initialized. Level={}, Dir={}",
               spdlog::level::to_string_view(level), log_dir);
}

/**
 * @brief 获取日志器实例（用于自定义格式）
 * 
 * @return 日志器智能指针
 */
std::shared_ptr<spdlog::logger> Logger::get() {
    return logger_;
}

/**
 * @brief 动态调整日志级别
 * 
 * @param level 新的日志级别
 */
void Logger::set_level(spdlog::level::level_enum level) {
    if (logger_) {
        logger_->set_level(level);
        SPDLOG_INFO("Log level changed to {}", spdlog::level::to_string_view(level));
    }
}

/**
 * @brief 手动刷新缓冲区
 * 
 * 强制将缓冲区中的日志写入文件
 */
void Logger::flush() { 
    if (logger_) logger_->flush(); 
}

/**
 * @brief 关闭日志系统
 * 
 * 等待后台线程处理完队列中的所有日志，释放线程池和文件句柄等资源。
 * ⚠️ 建议：程序退出前调用此函数，确保所有日志都被写入文件。
 */
void Logger::shutdown() { 
    SPDLOG_INFO("Shutting down logger...");
    spdlog::shutdown(); 
}

} // namespace crow
#include "../include/Logger.h"

namespace crow {

std::shared_ptr<spdlog::logger> Logger::logger_ = nullptr;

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
    auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    console_sink->set_level(level);
    
    // 文件输出（按大小轮转：100MB × 10个文件）
    char filename[128];
    time_t now = time(nullptr);
    std::tm tm = *localtime(&now);
    std::sprintf(filename, "%d-%02d-%02d.log",  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        log_dir + "/" + filename, 1024 * 1024 * 100, 10
    );
    file_sink->set_level(spdlog::level::trace);
    
    // 组合多个sink
    std::vector<spdlog::sink_ptr> sinks{console_sink, file_sink};
    
    // 创建异步日志器
    auto logger = std::make_shared<spdlog::async_logger>(
        name, sinks.begin(), sinks.end(),
        spdlog::thread_pool(),
        spdlog::async_overflow_policy::block
    );
    
    // 设置日志格式
    logger->set_pattern("[%H:%M:%S] [%^%l%$] [thread %t] [%s:%#] %v");
    logger->set_level(level);

    // 将此日志器设为全局默认
    spdlog::set_default_logger(logger);
    spdlog::flush_on(spdlog::level::warn);

    SPDLOG_INFO("Logger initialized. Level={}, Dir={}",
               spdlog::level::to_string_view(level), log_dir);
}

std::shared_ptr<spdlog::logger> Logger::get() {
    return logger_;
}

void Logger::set_level(spdlog::level::level_enum level) {
    if (logger_) {
        logger_->set_level(level);
        SPDLOG_INFO("Log level changed to {}", spdlog::level::to_string_view(level));
    }
}

void Logger::flush() { 
    if (logger_) logger_->flush(); 
}

void Logger::shutdown() { 
    SPDLOG_INFO("Shutting down logger...");
    spdlog::shutdown(); 
}

} // namespace crow
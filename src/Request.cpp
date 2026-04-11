#include "../include/Request.h"

namespace crow {

/**
 * @brief 将请求对象转换为 HTTP 请求字符串
 * 
 * 用于调试和日志记录，输出完整的 HTTP 请求格式。
 * 
 * @return HTTP 请求字符串
 */
std::string Request::to_string() {
    std::ostringstream oss;

    std::string method_str = "UNKNOW";
    switch (method) {
        case HttpMethod::GET: method_str = "GET"; break;
        case HttpMethod::POST: method_str = "POST"; break;
        case HttpMethod::HEAD: method_str = "HEAD"; break;
        case HttpMethod::DELETE: method_str = "DELETE"; break;
        case HttpMethod::PATCH: method_str = "PATCH"; break;
        case HttpMethod::OPTIONS: method_str = "OPTIONS"; break;
        case HttpMethod::UNKNOW: method_str = "UNKNOW"; break;
    }

    oss << method_str << " " << path << " " << version << "\r\n";

    for (const auto& [k, v] : path_params) {
        oss << k << ": " << v << "\n";
    }

    for (const auto& [k, v] : headers) {
        oss << k << ": " << v << '\n';
    }

    oss << "\r\n";
    oss << body;

    return oss.str();
}

/**
 * @brief 将请求体解析为 JSON 对象
 * 
 * 尝试将 body 解析为 JSON 格式，解析失败时返回空 JSON 对象。
 * 
 * @return 解析后的 JSON 对象，失败返回空对象
 */
json Request::get_json() {
    try {
        if (body.empty()) {
            return json({});
        }
        return json::parse(body);
    }
    catch (const std::exception& e) {
        std::cerr << "[JSON Parse Error]" << e.what() << std::endl;
        return json({});
    }
}

} // namespace crow
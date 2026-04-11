#include "../include/Response.h"

namespace crow {

/**
 * @brief 构建完整的 HTTP 响应
 * 
 * 将 Response 对象转换为标准 HTTP 响应字符串格式，包括：
 * - 状态行（版本 + 状态码）
 * - 响应头部
 * - 空行（分隔头部和体）
 * - 响应体（可选）
 * 
 * @return 完整的 HTTP 响应字符串
 */
std::string Response::to_string() {
    std::ostringstream os;

    std::string status_str;
    switch (status) {
        case HttpStatus::OK: status_str = "200 OK"; break;
        case HttpStatus::NOT_FOUND: status_str = "404 NOT FOUND"; break;
        case HttpStatus::BAD_REQUEST: status_str = "400 BAD REQUEST"; break;
        case HttpStatus::FOUND: status_str = "302 FOUND"; break;
        case HttpStatus::INTERNAL_SERVER_ERROR: status_str = "500 INTERNAL SERVER ERROR"; break;
        default: status_str = "200 OK"; break;
    }

    os << version << status_str << "\r\n";

    for (const auto& [k, v] : headers) {
        os << k << ": " << v << "\r\n";
    }

    if (headers.find("content-length") == headers.end()) {
        os << "Content-Length: " << body.size() << "\r\n";
    }

    os << "\r\n";

    if (!skip_body && file_path.empty()) {
        os << body;
    }

    if (!file_path.empty()) {
        os << file_path;
    }

    return os.str();
}

/**
 * @brief 一键返回 JSON 数据，并设置正确的 JSON 头
 * 
 * 将 JSON 对象序列化并设置为响应体，同时自动设置 Content-Type 为 application/json。
 * 
 * @param j 要序列化的 JSON 对象
 */
void Response::write_json(const json& j) {
    body = j.dump();
    headers["content-type"] = "application/json; charset=utf-8";
}

} // namespace crow
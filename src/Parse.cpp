#include "../include/Parse.h"

namespace crow {

/**
 * @brief 对 URL 中的参数值进行解码操作
 * 
 * 当客户端（如浏览器或 curl）发送 HTTP 请求时，
 * 如果 URL 的查询参数中包含中文、空格或 & 等字符，会自动进行 URL 编码。例如：
 * 原始参数：name=张三&age=20
 * 编码后：name=%E5%BC%A0%E4%B8%89&age=20
 * 
 * @param str 需要解码的 URL 编码字符串
 * @return 解码后的原始字符串
 */
std::string urlcode(std::string& str) {
    std::string result;
    for (size_t i = 0; i < str.size(); ++i) {
        if (str[i] == '%' && i + 2 < str.size()) {
            int val;
            std::istringstream iss(str.substr(i + 1, 2));
            iss >> std::hex >> val;
            result += static_cast<char>(val);
            i += 2;
        } else if (str[i] == '+') {
            result += ' ';
        } else {
            result += str[i];
        }
    }
    return result;
}

// /**
//  * @brief 解析 HTTP 请求行和请求头
//  * 
//  * 一个完整的请求示例：
//  * 
//    POST /api/v1/users?source=web&utm_id=12345 HTTP/1.1
//    Host: api.example.com
//    User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36
//    Accept: application/json, text/plain, */*
//    Accept-Language: zh-CN,zh;q=0.9,en;q=0.8
//    Accept-Encoding: gzip, deflate, br
//    Content-Type: application/json; charset=utf-8
//    Content-Length: 187
//    Origin: https://www.example.com
//    Referer: https://www.example.com/register
//    Authorization: Bearer eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9...
//    Cookie: session_id=abc123; preferred_theme=dark
//    Connection: keep-alive
//    Cache-Control: no-cache

//  * 
//  * @param header_data 请求头数据（到 "\r\n\r\n" 为止）
//  * @param req 用于存储解析结果的 Request 对象
//  * @return 解析成功返回 true，失败返回 false
//  */
bool parse_request_header(const std::string& header_data, Request& req) {
    std::istringstream iss(header_data);
    std::string line;

    // 解析请求行
    if (!std::getline(iss, line)) return false;
    line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
    std::istringstream req_line_iss(line);
    std::string method_str;
    req_line_iss >> method_str >> req.path >> req.version;
    req.method = get_method(method_str);

    // 解析 URL 查询参数
    std::size_t qpos = req.path.find('?');
    if (qpos != std::string::npos) {
        std::string query = req.path.substr(qpos + 1);
        req.path = req.path.substr(0, qpos);
        std::istringstream isquery(query);
        std::string pair;
        while (getline(isquery, pair, '&')) {
            size_t pos = pair.find('=');
            if (pos != std::string::npos) {
                std::string key = pair.substr(0, pos);
                std::string value = pair.substr(pos + 1);
                req.query_params[key] = urlcode(value);
            } else {
                req.query_params[pair] = " ";
            }
        }
    }

    // 解析请求头
    while (std::getline(iss, line)) {
        line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
        if (line.empty()) break;
        size_t colon_pos = line.find(':');
        if (colon_pos == std::string::npos) continue;
        std::string key = line.substr(0, colon_pos);
        std::string value = line.substr(colon_pos + 1);
        value.erase(0, value.find_first_not_of(" \t"));
        value.erase(value.find_last_not_of(" \t") + 1);
        req.headers[key] = value;
    }

    // 解析 Connection 头，确定是否保持连接
    auto it = req.headers.find("connection");
    if (req.version == "HTTP/2.0") {
        req.keep_alive_ = true;
    } else if (req.version == "HTTP/1.0") {
        if (it != req.headers.end() && isequal(it->second, "keep-alive")) {
            req.keep_alive_ = true;
        } else {
            req.keep_alive_ = false;
        }
    } else if (req.version == "HTTP/1.1") {
        if (it != req.headers.end() && isequal(it->second, "close")) {
            req.keep_alive_ = false;
        } else {
            req.keep_alive_ = true;
        }
    }

    return true;
}

/**
 * @brief 解析 HTTP 请求体
 * 
 * 根据请求头中的 Content-Type 和 Content-Length 解析请求体
 * 支持普通表单、JSON、multipart/form-data 等格式
 * 
 * multipart/form-data 示例：
    POST /upload HTTP/1.1
    Host: localhost:8080
    Content-Type: multipart/form-data; boundary=----WebKitFormBoundary7MA4YWxkTrZu0gW
    Content-Length: 456

    ------WebKitFormBoundary7MA4YWxkTrZu0gW
    Content-Disposition: form-data; name="username"

    Alice
    ------WebKitFormBoundary7MA4YWxkTrZu0gW
    Content-Disposition: form-data; name="avatar"; filename="profile.jpg"
    Content-Type: image/jpeg

    [二进制数据：JPEG 文件内容]
    ------WebKitFormBoundary7MA4YWxkTrZu0gW--

 * @param req Request 对象（已解析好请求头）
 * @param body_data 请求体数据
 * @return 解析成功返回 true，失败返回 false
 */
bool parse_request_body(Request& req, const std::string& body_data) {
    // 设置请求体内容
    req.body = body_data;

    // 解析 multipart/form-data 格式
    auto ct_it = req.headers.find("content-type");
    if (ct_it != req.headers.end() && ct_it->second.find("multipart/form-data") != std::string::npos) {
        // 1. 查找 boundary 边界分隔符
        size_t b_pos = ct_it->second.find("boundary=");
        if (b_pos != std::string::npos) {
            std::string boundry = "--" + ct_it->second.substr(b_pos + 9);
            if (boundry.front() == '\"') boundry.erase(0, 1);
            if (boundry.back() == '\"') boundry.pop_back();

            size_t pos = 0;
            while ((pos = req.body.find(boundry, pos)) != std::string::npos) {
                pos += boundry.size();
                if (req.body.substr(pos, 2) == "--") break;

                // 跳过换行符
                if (req.body.substr(pos, 2) == "\r\n") pos += 2;
                else if (req.body.substr(pos, 1) == "\n") pos += 1;

                // 查找 part header 结束位置
                size_t header_end = req.body.find("\r\n\r\n", pos);
                if (header_end == std::string::npos) {
                    header_end = req.body.find("\n\n", pos);
                    if (header_end == std::string::npos) break;
                }

                std::string part_header = req.body.substr(pos, header_end - pos);

                // 定位到 part 数据开始位置
                if (req.body.substr(header_end, 4) == "\r\n\r\n") pos = header_end + 4;
                else if (req.body.substr(header_end, 2) == "\n\n") pos = header_end + 2;

                // 查找下一个 boundary（处理粘包时可能有多个请求在缓冲区）
                size_t next_boundary = req.body.find("\r\n" + boundry, pos);
                if (next_boundary == std::string::npos) {
                    next_boundary = req.body.find("\n" + boundry, pos);
                }
                if (next_boundary == std::string::npos) {
                    next_boundary = req.body.find(boundry, pos);
                }
                if (next_boundary == std::string::npos) {
                    // 如果找不到下一个 boundary，说明数据不完整，等待更多数据
                    return false;
                }

                std::string part_data = req.body.substr(pos, next_boundary - pos);

                // 解析 part header 中的 name、filename、content-type
                std::string name, filename, content_type;
                size_t name_pos = part_header.find("name=\"");
                if (name_pos != std::string::npos) {
                    size_t name_end = part_header.find("\"", name_pos + 6);
                    name = part_header.substr(name_pos + 6, name_end - name_pos - 6);
                }
                size_t file_pos = part_header.find("filename=\"");
                if (file_pos != std::string::npos) {
                    size_t file_end = part_header.find("\"", file_pos + 10);
                    filename = part_header.substr(file_pos + 10, file_end - file_pos - 10);
                }

                // 根据是否有 filename 判断是文件还是普通字段
                if (!filename.empty()) {
                    MultipartFile file;
                    file.filename = filename;
                    file.data = part_data;
                    req.files[name] = std::move(file);
                } else {
                    req.form_params[name] = part_data;
                }
                pos = next_boundary;
            }
        }
    }

    return true;
}

/**
 * @brief 解析完整的 HTTP 请求（兼容性包装）
 * 
 * 保留原有接口，内部调用新的拆分函数
 * 
 * @param data HTTP 请求原始数据
 * @param req 用于存储解析结果的 Request 对象
 * @return 解析成功返回 true，失败返回 false
 */
bool parse_request(const std::string& data, Request& req) {
    // 查找请求头结束位置
    size_t pos = data.find("\r\n\r\n");
    if (pos == std::string::npos) {
        return false;
    }

    // 解析请求头
    std::string header_data = data.substr(0, pos);
    if (!parse_request_header(header_data, req)) {
        return false;
    }

    // 解析请求体
    std::string body_data = data.substr(pos + 4);
    return parse_request_body(req, body_data);
}

} // namespace crow

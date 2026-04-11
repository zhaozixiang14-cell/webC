#pragma once
#include<string>
#include<sstream>
#include"Http.h"
#include"Request.h"
#include "util.h"

namespace crow
{

    //获得http请求中的请求方法
    inline HttpMethod get_method(std::string& method_str) {
        if (method_str == "GET") {
            return HttpMethod::GET;
        }
        if (method_str == "POST") {
            return HttpMethod::POST;
        }
        if (method_str == "DELETE"){
            return HttpMethod::DELETE;
        }
        if (method_str == "HEAD") {
            return HttpMethod::HEAD;
        }
        if (method_str == "PATCH") {
            return HttpMethod::PATCH;
        }
        if (method_str == "OPTIONS") {
            return HttpMethod::OPTIONS;
        }
        return HttpMethod::UNKNOW;
    }

    //对url中的参数在在值进行解码操作
    /*
        当客户端（如浏览器或 curl）发送 HTTP 请求时，
        如果 URL 的查询参数中包含中文、空格或 & 等字符，会自动进行 URL 编码。例如：
        原始参数：name=张三&age=20
        编码后：name=%E5%BC%A0%E4%B8%89&age=20
    */
    inline std::string urlcode(std::string& str) {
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

    /**
     *一个完整的请求如下
       POST /api/v1/users?source=web&utm_id=12345 HTTP/1.1
    // Host: api.example.com
    // User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36
    // Accept: application/json, text/plain, */
    // Accept-Language: zh-CN,zh;q=0.9,en;q=0.8
    // Accept-Encoding: gzip, deflate, br
    // Content-Type: application/json; charset=utf-8
    // Content-Length: 187
    // Origin: https://www.example.com
    // Referer: https://www.example.com/register
    // Authorization: Bearer eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9...
    // Cookie: session_id=abc123; preferred_theme=dark
    // Connection: keep-alive
    // Cache-Control: no-cache

    // {
    //   "username": "johndoe",
    //   "email": "john.doe@example.com",
    //   "password": "SecurePass123!",
    //   "profile": {
    //     "fullName": "John Doe",
    //     "age": 30,
    //     "interests": ["coding", "reading", "hiking"]
    //   },
    //   "newsletter": true
    // }
    
    //解析http请求
        inline bool parse_request(const std::string& data, Request& req) {
            std::istringstream iss(data);
            std::string line;

            //解析请求行
            if (!std::getline(iss, line))return false; //如果第一行没有东西直接返回错误
            //去掉”\r“
            line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
            std::istringstream req_line_iss(line);
            std::string method_str;
            req_line_iss >> method_str >> req.path >> req.version;
            req.method = get_method(method_str);



            //解析请求路径中的各种参数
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
            //解析请求头
            while (std::getline(iss,line)) {
                line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
                if (line.empty())break;
                size_t colon_pos = line.find(':');
                if (colon_pos == std::string::npos)continue;
                std::string key = line.substr(0, colon_pos);
                std::string value = line.substr(colon_pos + 1);
                //去掉空白比如 key:       value这种
                // 去掉 value 前导空白
                value.erase(0, value.find_first_not_of(" \t"));
                // 去掉尾部空白（可选）
                value.erase(value.find_last_not_of(" \t") + 1);
                req.headers[key] = value;
            }

            //看看是否是长链接
            auto it = req.headers.find("connection");
            if (req.version == "HTTP/2.0") {
                // HTTP/2.0 默认保持连接
                req.keep_alive_ = true;
                // 不需要 Connection 头部
            }else if (req.version == "HTTP/1.0") {
                ///默认短链接
                if (it != req.headers.end() && isequal(it->second, "keep-alive")) {
                    req.keep_alive_ = true;
                } else {
                    req.keep_alive_ = false;
                }
            } else if (req.version == "HTTP/1.1") {
                ///默认长链接
                if (it != req.headers.end() && isequal(it->second, "close")) {
                    req.keep_alive_ = false;
                } else {
                    req.keep_alive_ = true;
                }
            }

            //解析请求体
            it = req.headers.find("Content-Length");
            if (it != req.headers.end()) {
                int length = std::stoi(it->second);
                if (length > 0) {
                    req.body.resize(length);
                    iss.read(&req.body[0], length);
                    // ✅ 添加这行检查
                    if (iss.gcount() != length) {
                        std::cerr << "[Warning] Incomplete body read! Expected=" << length 
                                << ", Got=" << iss.gcount() << std::endl;
                    }
                }
            }

            //解析Mutipart/from-data
            /*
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
                ------WebKitFormBoundary7MA4YWxkTrZu0gW
                Content-Disposition: form-data; name="metadata"
                Content-Type: application/json

                {"age": 30, "city": "Beijing"}
                ------WebKitFormBoundary7MA4YWxkTrZu0gW--

            */
            auto ct_it = req.headers.find("content-type");
            if (ct_it != req.headers.end() && ct_it->second.find("multipart/form-data") != std::string::npos) {
                //1找边界字符
                size_t b_pos = ct_it->second.find("boundary=");
                if (b_pos != std::string::npos) {
                    //得到每一个边界分割------WebKitFormBoundary7MA4YWxkTrZu0gW
                    std::string boundry = "--" + ct_it->second.substr(b_pos + 9);
                    // 去除可能的空格或引号（边界通常不包含引号，但有时会被引号包裹）
                    if (boundry.front() == '\"') boundry.erase(0, 1);
                    if (boundry.back() == '\"') boundry.pop_back();
                    //切割body
                    size_t pos = 0;
                    //查找pos后边界boundry第一次出现的位置
                    while ((pos = req.body.find(boundry, pos)) != std::string::npos) {
                        //然后将pos位置新新向后移动boundary的长度，跳过边界
                        pos += boundry.size();
                        //判断是否已经结束
                        if (req.body.substr(pos, 2) == "--")break;
                        //跳过\r\n
                        // 跳过边界后的换行符（可能是 \r\n 或 \n）
                        if (req.body.substr(pos, 2) == "\r\n") pos += 2;
                        else if (req.body.substr(pos, 1) == "\n") pos += 1;

                        //解析当前分块的头部，直到\r\n\r\n
                        size_t header_end = req.body.find("\r\n\r\n", pos);
                        if (header_end == std::string::npos) {
                            header_end = req.body.find("\n\n", pos);
                            if (header_end == std::string::npos) break;
                        }

                        //获取当前头部的信息
                        std::string part_header = req.body.substr(pos, header_end - pos);

                        //获取当前分块数据内容的起点，跳过\r\n\r\n
                        if (req.body.substr(header_end, 4) == "\r\n\r\n") pos = header_end + 4;
                        else if (req.body.substr(header_end, 2) == "\n\n") pos = header_end + 2;

                        //获取下一个分块头部boundaary的位置，然后就可以得到当前数据内容的长度大小了
                        // ================== 修复后的代码 ==================
                        // 1. 优先找 \r\n--boundary (标准格式)
                        size_t next_boundary = req.body.find("\r\n" + boundry, pos);
                        // 2. 没找到？试试 \n--boundary (兼容 Unix 风格换行)
                        if (next_boundary == std::string::npos) {
                            next_boundary = req.body.find("\n" + boundry, pos);
                        }
                        // 3. 还是没找到？直接找 --boundary (处理边界情况)
                        if (next_boundary == std::string::npos) {
                            next_boundary = req.body.find(boundry, pos);
                        }
                        // 4. 真的找不到，打印日志并退出（避免崩溃）
                        if (next_boundary == std::string::npos) {
                            std::cerr << "[Multipart Error] Boundary not found! pos=" << pos 
                                    << ", body_len=" << req.body.size() << std::endl;
                            std::cerr << "[Debug] Boundary was: " << boundry << std::endl;
                            break;
                        }

                        //得到当前分块的数据
                        std::string part_data = req.body.substr(pos, next_boundary - pos);

                        //从分块头部提取name和filename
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
                        //分类保存
                        if (!filename.empty()) {
                            //表示这是个文件
                            MultipartFile file;
                            file.filename = filename;
                            file.data = part_data;
                            req.files[name] = std::move(file);
                        } else {
                            //是一个普通的字段
                            req.form_params[name] = part_data;
                        }
                        pos = next_boundary;
                    }
                }
            }

            return true;
        }
}
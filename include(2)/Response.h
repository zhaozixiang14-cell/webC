#pragma once
#include "Http.h"
#include"json.hpp"
#include <sstream>

namespace crow
{

    using json = nlohmann::json;

    //创建HTTP响应结构体
    struct Response {
        //版本
        std::string version = "HTTP/1.1 ";
        //响应状态（状态码）
        HttpStatus status = HttpStatus::OK;
        //响应中的响应头部
        HeaderMap headers;
        //是否跳过响应体
        bool skip_body = false;
        //响应体
        std::string body;

        //判断响应从从出去的首否是一个大文件,如果是一个大文件，就把文件的绝对地址存到这里
        std::string file_path;

        //构建完整的HTTP响应
        std::string to_string(){
            std::ostringstream os;

            std::string status_str;//将状态码转化为状态字符
            switch (status) {
                case HttpStatus::OK: status_str = "200 OK";break;
                case HttpStatus::NOT_FOUND: status_str = "404 NOT FOUND";break;
                case HttpStatus::BAD_REQUEST: status_str = "400 BAD REQUEST";break;
                case HttpStatus::FOUND:status_str = "302 FOUND";break;
                case HttpStatus::INTERNAL_SERVER_ERROR: status_str = "500 INTERNAL SERVER ERROR";break;
            }

            //响应行
            os << version << status_str << "\r\n";

            //响应头部
            for (const auto& [k, v] : headers) {
                os << k << ": " << v << "\r\n";
            }

            //检查是否已经有了这个头部数据
            if (headers.find("content-length") == headers.end()) {
                //响应体中的数据长度
                os << "Content-Length: " << body.size() << "\r\n";
            }
            
            //空行
            os << "\r\n";

            //响应体，再添加一个如果是大文件传输的话，也不需要传递响应体
            if (!skip_body && file_path.empty()) {
                os << body;
            }

            if (!file_path.empty()) {
                os << file_path;
            }

            return os.str();
        }

        //一键返回JSON数据，并设置正确的JSON头
        void write_json(const json& j){
            body = j.dump();//将json对象序列化成为字符串
            headers["content-type"] = "application/json; charset=utf-8";
        }
    };
}
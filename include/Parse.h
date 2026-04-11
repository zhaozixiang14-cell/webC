#pragma once
#include<string>
#include<sstream>
#include"Http.h"
#include"Request.h"
#include "util.h"

namespace crow
{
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

    //对url进行解码
    //将%20替换为%
    //将%2B替换为+
    std::string urlcode(std::string& str);

    /**
     * @brief 解析 HTTP 请求行和请求头
     * 
     * @param header_data 请求头数据（到 "\r\n\r\n" 为止）
     * @param req 用于存储解析结果的 Request 对象
     * @return 解析成功返回 true，失败返回 false
     */
    bool parse_request_header(const std::string& header_data, Request& req);

    /**
     * @brief 解析 HTTP 请求体
     * 
     * 根据请求头中的 Content-Type 和 Content-Length 解析请求体
     * 支持普通表单、JSON、multipart/form-data 等格式
     * 
     * @param req Request 对象（已解析好请求头）
     * @param body_data 请求体数据
     * @return 解析成功返回 true，失败返回 false
     */
    bool parse_request_body(Request& req, const std::string& body_data);

}
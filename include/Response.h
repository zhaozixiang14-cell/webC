/**
 * @file Response.h
 * @brief HTTP 响应对象定义
 * 
 * 该文件定义了 HTTP 响应的数据结构，包括状态码、头部、响应体等信息，
 * 以及将响应序列化为字符串的方法。
 */

#pragma once
#include "Http.h"
#include "json.hpp"
#include <sstream>

namespace crow
{
    using json = nlohmann::json;

    /**
     * @brief HTTP 响应对象
     * 
     * 封装 HTTP 响应的所有信息，用于构建和发送 HTTP 响应给客户端。
     */
    struct Response {
        std::string version = "HTTP/1.1 ";  ///< HTTP 版本字符串
        HttpStatus status = HttpStatus::OK;  ///< HTTP 状态码
        HeaderMap headers;                   ///< HTTP 响应头部
        bool skip_body = false;              ///< 是否跳过响应体（用于 HEAD 请求）
        std::string body;                    ///< 响应体内容

        std::string file_path;               ///< 待发送的文件路径（用于静态文件服务）

        /**
         * @brief 将响应转换为字符串表示
         * 
         * 将响应的状态行、头部和正文组合成完整的 HTTP 响应字符串。
         * @return HTTP 响应字符串
         */
        std::string to_string();

        /**
         * @brief 将 JSON 对象写入响应体
         * 
         * 自动设置 Content-Type 为 application/json，并将 JSON 对象序列化为字符串。
         * @param j JSON 对象
         */
        void write_json(const json& j);
    };
}
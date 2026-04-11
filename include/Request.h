/**
 * @file Request.h
 * @brief HTTP 请求对象定义
 * 
 * 该文件定义了 HTTP 请求的数据结构，包括请求方法、路径、版本、头部、
 * 查询参数、表单数据、文件上传等信息，以及相关的辅助方法。
 */

#pragma once
#include "Http.h"
#include <any>
#include "json.hpp"
#include <fstream>
#include <sstream>

namespace crow
{
    using json = nlohmann::json;

    /**
     * @brief 多部分文件上传数据结构
     * 
     * 用于存储通过 multipart/form-data 上传的文件信息。
     */
    struct MultipartFile {
        std::string filename;      ///< 文件名
        std::string content_type;  ///< Content-Type 类型
        std::string data;          ///< 文件二进制数据

        /**
         * @brief 将文件保存到磁盘
         * @param path 目标文件路径
         * @return 成功返回 true，失败返回 false
         */
        bool save_to(const std::string& path) {
            std::ofstream ofs(path, std::ios::binary);
            if (!ofs) return false;
            ofs.write(data.data(), data.size());
            return true;
        }
    };

    /**
     * @brief HTTP 请求对象
     * 
     * 封装 HTTP 请求的所有信息，包括请求行、头部、正文、参数等。
     */
    struct Request {
        HttpMethod method = HttpMethod::UNKNOW;                         ///< HTTP 请求方法
        bool keep_alive_ = false;                                       ///< 是否保持连接
        std::string path;                                               ///< 请求路径（不含查询字符串）
        std::string version;                                            ///< HTTP 版本（如 "HTTP/1.1"）
        std::unordered_map<std::string, std::string> query_params;      ///< 查询参数（URL 中的 ?key=value）
        HeaderMap headers;                                              ///< HTTP 头部键值对
        std::string body;                                               ///< 请求正文

        std::unordered_map<std::string, std::string> path_params;       ///< 路径参数（如 /users/{id} 中的 id）

        std::unordered_map<std::string, std::any> context;              ///< 请求上下文，用于中间件传递数据

        std::unordered_map<std::string, std::string> form_params;       ///< 表单参数（application/x-www-form-urlencoded）
        std::unordered_map<std::string, MultipartFile> files;           ///< 上传的文件（multipart/form-data）

        /**
         * @brief 将请求转换为字符串表示
         * @return 请求的字符串形式
         */
        std::string to_string();

        /**
         * @brief 解析请求正文为 JSON 对象
         * @return 解析后的 JSON 对象
         */
        json get_json();
    };

}
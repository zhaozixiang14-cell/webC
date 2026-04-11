/**
 * @file Http.h
 * @brief HTTP 协议核心类型定义
 * 
 * 该文件包含 HTTP 协议的基础数据类型定义，包括 HTTP 方法枚举、
 * HTTP 状态码枚举、大小写不敏感的哈希函数和比较函数，以及 HTTP 头部映射类型。
 */

#pragma once
#include <string>
#include <cstddef>
#include <iostream>
#include <algorithm>
#include <unordered_map>

namespace crow
{
    /**
     * @brief HTTP 请求方法枚举
     * 
     * 定义了标准的 HTTP 请求方法，用于标识客户端对服务器资源的操作类型。
     */
    enum class HttpMethod {
        GET,         ///< 获取资源
        POST,        ///< 提交数据到服务器
        PUT,         ///< 更新资源
        DELETE,      ///< 删除资源
        HEAD,        ///< 获取资源头部信息（不含正文）
        PATCH,       ///< 部分更新资源
        OPTIONS,     ///< 获取服务器支持的 HTTP 方法
        UNKNOW       ///< 未知方法
    };

    /**
     * @brief HTTP 响应状态码枚举
     * 
     * 定义了标准的 HTTP 响应状态码，用于表示请求的处理结果。
     */
    enum class HttpStatus {
        OK = 200,                     ///< 请求成功
        SWITCHING_PROTOCOLS = 101,    ///< 协议切换成功（如 WebSocket 升级）
        FOUND = 302,                  ///< 资源重定向
        NOT_FOUND = 404,              ///< 资源未找到
        BAD_REQUEST = 400,            ///< 请求格式错误
        INTERNAL_SERVER_ERROR = 500   ///< 服务器内部错误
    };

    /**
     * @brief 大小写不敏感的哈希函数
     * 
     * 用于 HTTP 头部键的哈希计算，将字符串转换为小写后再计算哈希值，
     * 确保 "Content-Type" 和 "content-type" 具有相同的哈希值。
     */
    struct CaseInsensitiveHash
    {
        /**
         * @brief 计算字符串的哈希值（忽略大小写）
         * @param str 输入字符串
         * @return 哈希值
         */
        size_t operator ()(const std::string& str) const {
            std::string lower_str = str;
            std::transform(lower_str.begin(), lower_str.end(), lower_str.begin(), ::tolower);
            return std::hash<std::string>()(lower_str);
        }
    };

    /**
     * @brief 大小写不敏感的比较函数
     * 
     * 用于 HTTP 头部键的比较，忽略大小写差异。
     */
    struct CaseInsensitiveEqual {
        /**
         * @brief 比较两个字符串是否相等（忽略大小写）
         * @param a 第一个字符串
         * @param b 第二个字符串
         * @return 相等返回 true，否则返回 false
         */
        bool operator() (const std::string& a, const std::string& b) const {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i) {
                if (tolower(a[i]) != tolower(b[i])) return false;
            }
            return true;
        }
    };

    /**
     * @brief HTTP 头部映射类型
     * 
     * 使用大小写不敏感的哈希函数和比较函数，实现 HTTP 头部的键值对存储，
     * 符合 HTTP 协议规范中头部名称不区分大小写的要求。
     */
    using HeaderMap = std::unordered_map<std::string, std::string, CaseInsensitiveHash, CaseInsensitiveEqual>;

}
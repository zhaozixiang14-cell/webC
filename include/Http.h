#pragma once
#include <string>
#include <cstddef>
#include <iostream>
#include <algorithm>
#include <unordered_map>
namespace crow
{
    //Http方法
    enum class HttpMethod {
        GET,
        POST,
        PUT,
        DELETE,
        HEAD,
        PATCH,
        OPTIONS,
        UNKNOW
    };

    //Http状态码
    enum class HttpStatus {
        OK = 200,
        SWITCHING_PROTOCOLS = 101,
        FOUND = 302,
        NOT_FOUND = 404,
        BAD_REQUEST = 400,
        INTERNAL_SERVER_ERROR = 500 //内部服务器错误
    };

    //一个简易的哈希表来忽略http请求的大小写
    //制定具体的哈希规则(根据小写字母的hash值来确定哈希规则）
    struct CaseInsensitiveHash
    {
        size_t operator ()(const std::string& str) const {
            std::string lower_str = str;
            std::transform(lower_str.begin(), lower_str.end(), lower_str.begin(), ::tolower);
            return std::hash<std::string>()(lower_str);//获取转变为小写之后的哈希值
        }
    };

    //制定具体的比较规则
    struct CaseInsensitiveEqual {
        bool operator() (const std::string& a,const std::string& b) const{
            if (a.size() != b.size()) return false;
            for (int i = 0;i < a.size();++i) {
                if (tolower(a[i]) != tolower(b[i])) return false;
            }
            return true;
        }
    };

    //创建一个HTTP的头部映射（主要是指代请求头中的映射，USER=....等多个键值对）
    using HeaderMap = std::unordered_map<std::string, std::string, CaseInsensitiveHash, CaseInsensitiveEqual>;

}
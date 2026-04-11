#pragma once
#include "Http.h"
#include <any>
#include"json.hpp"
#include<fstream>

namespace crow
{
    using json = nlohmann::json;//方便使用


    //用于存放上传的文件数据
    struct MultipartFile {
        std::string filename;  //文件名
        std::string content_type; //文件类型
        std::string data; //文件真实的二进制数据

        //一键把文件存放到硬盘
        bool save_to(const std::string& path) {
            std::ofstream ofs(path, std::ios::binary);
            if (!ofs) return false;
            ofs.write(data.data(), data.size());
            return true;
        }
    };

    //创建HTTP请求结构
    struct Request {
        //请求方法
        HttpMethod method = HttpMethod::UNKNOW;
        //是否支持长链接
        bool keep_alive_ = false;
        //请求路径（请求url）
        std::string path;
        //HTTP版本
        std::string version;
        //在请求头中的参数
        std::unordered_map<std::string, std::string> query_params;
        //HTTP的请求头
        HeaderMap headers;
        //HTTP请求体
        std::string body;

        //存放在url中的提取出来的动态参数，比如传进来个/user/234  就存放{"<int>":"234"}
        std::unordered_map<std::string, std::string> path_params;

        //新增上下文信息，用于中间件之间、或则中间件与handler之间安全传递信息
        std::unordered_map<std::string, std::any> context;

        //解析后的普通表单信息 (比如 <input type="text" name="user">)
        std::unordered_map<std::string, std::string> form_params;
        //解析后的上传文件 (比如 <input type="file" name="avatar">)
        std::unordered_map<std::string, MultipartFile> files;

        std::string to_string() {
            std::ostringstream oss;

            std::string method_str="UNKNOW";//将状态码转化为状态字符
            switch (method) {
                case HttpMethod::GET: method_str = "GET";break;
                case HttpMethod::POST: method_str = "POST";break;
                case HttpMethod::HEAD: method_str = "HEAD";break;
                case HttpMethod::UNKNOW: method_str = "UNKNOW";break;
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

        //将body对象解析为JSON对象
        json get_json() {
            try {
                if (body.empty()) {
                    return json({});
                }
                return json::parse(body);//转为json对象
            }
            catch (const std::exception& e) {
                std::cerr << "[JSON Parse Erroe]" << e.what() << std::endl;
                return json({});//为了防止崩溃，返回空json
            }
        }
    };

} 

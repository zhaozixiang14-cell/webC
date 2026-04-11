#pragma once
#include "Http.h"
#include <any>
#include"json.hpp"
#include<fstream>
#include <sstream>

namespace crow
{
    using json = nlohmann::json;

    struct MultipartFile {
        std::string filename;
        std::string content_type;
        std::string data;

        bool save_to(const std::string& path) {
            std::ofstream ofs(path, std::ios::binary);
            if (!ofs) return false;
            ofs.write(data.data(), data.size());
            return true;
        }
    };

    struct Request {
        HttpMethod method = HttpMethod::UNKNOW;
        bool keep_alive_ = false;
        std::string path;
        std::string version;
        std::unordered_map<std::string, std::string> query_params;
        HeaderMap headers;
        std::string body;

        std::unordered_map<std::string, std::string> path_params;

        std::unordered_map<std::string, std::any> context;

        std::unordered_map<std::string, std::string> form_params;
        std::unordered_map<std::string, MultipartFile> files;

        std::string to_string();

        json get_json();
    };

}
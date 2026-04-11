#pragma once
#include "Http.h"
#include"json.hpp"
#include <sstream>

namespace crow
{
    using json = nlohmann::json;

    struct Response {
        std::string version = "HTTP/1.1 ";
        HttpStatus status = HttpStatus::OK;
        HeaderMap headers;
        bool skip_body = false;
        std::string body;

        std::string file_path;

        std::string to_string();

        void write_json(const json& j);
    };
}
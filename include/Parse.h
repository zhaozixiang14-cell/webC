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

    std::string urlcode(std::string& str);

    bool parse_request(const std::string& data, Request& req);

}
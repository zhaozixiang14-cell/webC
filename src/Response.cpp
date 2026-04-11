#include "../include/Response.h"

namespace crow {

std::string Response::to_string() {
    std::ostringstream os;

    std::string status_str;
    switch (status) {
        case HttpStatus::OK: status_str = "200 OK"; break;
        case HttpStatus::NOT_FOUND: status_str = "404 NOT FOUND"; break;
        case HttpStatus::BAD_REQUEST: status_str = "400 BAD REQUEST"; break;
        case HttpStatus::FOUND: status_str = "302 FOUND"; break;
        case HttpStatus::INTERNAL_SERVER_ERROR: status_str = "500 INTERNAL SERVER ERROR"; break;
        default: status_str = "200 OK"; break;
    }

    os << version << status_str << "\r\n";

    for (const auto& [k, v] : headers) {
        os << k << ": " << v << "\r\n";
    }

    if (headers.find("content-length") == headers.end()) {
        os << "Content-Length: " << body.size() << "\r\n";
    }

    os << "\r\n";

    if (!skip_body && file_path.empty()) {
        os << body;
    }

    if (!file_path.empty()) {
        os << file_path;
    }

    return os.str();
}

void Response::write_json(const json& j) {
    body = j.dump();
    headers["content-type"] = "application/json; charset=utf-8";
}

} // namespace crow
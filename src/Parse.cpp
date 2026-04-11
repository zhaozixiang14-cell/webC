#include "../include/Parse.h"

namespace crow {

std::string urlcode(std::string& str) {
    std::string result;
    for (size_t i = 0; i < str.size(); ++i) {
        if (str[i] == '%' && i + 2 < str.size()) {
            int val;
            std::istringstream iss(str.substr(i + 1, 2));
            iss >> std::hex >> val;
            result += static_cast<char>(val);
            i += 2;
        } else if (str[i] == '+') {
            result += ' ';
        } else {
            result += str[i];
        }
    }
    return result;
}

bool parse_request(const std::string& data, Request& req) {
    std::istringstream iss(data);
    std::string line;

    if (!std::getline(iss, line)) return false;
    line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
    std::istringstream req_line_iss(line);
    std::string method_str;
    req_line_iss >> method_str >> req.path >> req.version;
    req.method = get_method(method_str);

    std::size_t qpos = req.path.find('?');
    if (qpos != std::string::npos) {
        std::string query = req.path.substr(qpos + 1);
        req.path = req.path.substr(0, qpos);
        std::istringstream isquery(query);
        std::string pair;
        while (getline(isquery, pair, '&')) {
            size_t pos = pair.find('=');
            if (pos != std::string::npos) {
                std::string key = pair.substr(0, pos);
                std::string value = pair.substr(pos + 1);
                req.query_params[key] = urlcode(value);
            } else {
                req.query_params[pair] = " ";
            }
        }
    }

    while (std::getline(iss, line)) {
        line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
        if (line.empty()) break;
        size_t colon_pos = line.find(':');
        if (colon_pos == std::string::npos) continue;
        std::string key = line.substr(0, colon_pos);
        std::string value = line.substr(colon_pos + 1);
        value.erase(0, value.find_first_not_of(" \t"));
        value.erase(value.find_last_not_of(" \t") + 1);
        req.headers[key] = value;
    }

    auto it = req.headers.find("connection");
    if (req.version == "HTTP/2.0") {
        req.keep_alive_ = true;
    } else if (req.version == "HTTP/1.0") {
        if (it != req.headers.end() && isequal(it->second, "keep-alive")) {
            req.keep_alive_ = true;
        } else {
            req.keep_alive_ = false;
        }
    } else if (req.version == "HTTP/1.1") {
        if (it != req.headers.end() && isequal(it->second, "close")) {
            req.keep_alive_ = false;
        } else {
            req.keep_alive_ = true;
        }
    }

    it = req.headers.find("Content-Length");
    if (it != req.headers.end()) {
        int length = std::stoi(it->second);
        if (length > 0) {
            req.body.resize(length);
            iss.read(&req.body[0], length);
            if (iss.gcount() != length) {
                std::cerr << "[Warning] Incomplete body read! Expected=" << length
                        << ", Got=" << iss.gcount() << std::endl;
            }
        }
    }

    auto ct_it = req.headers.find("content-type");
    if (ct_it != req.headers.end() && ct_it->second.find("multipart/form-data") != std::string::npos) {
        size_t b_pos = ct_it->second.find("boundary=");
        if (b_pos != std::string::npos) {
            std::string boundry = "--" + ct_it->second.substr(b_pos + 9);
            if (boundry.front() == '\"') boundry.erase(0, 1);
            if (boundry.back() == '\"') boundry.pop_back();

            size_t pos = 0;
            while ((pos = req.body.find(boundry, pos)) != std::string::npos) {
                pos += boundry.size();
                if (req.body.substr(pos, 2) == "--") break;

                if (req.body.substr(pos, 2) == "\r\n") pos += 2;
                else if (req.body.substr(pos, 1) == "\n") pos += 1;

                size_t header_end = req.body.find("\r\n\r\n", pos);
                if (header_end == std::string::npos) {
                    header_end = req.body.find("\n\n", pos);
                    if (header_end == std::string::npos) break;
                }

                std::string part_header = req.body.substr(pos, header_end - pos);

                if (req.body.substr(header_end, 4) == "\r\n\r\n") pos = header_end + 4;
                else if (req.body.substr(header_end, 2) == "\n\n") pos = header_end + 2;

                size_t next_boundary = req.body.find("\r\n" + boundry, pos);
                if (next_boundary == std::string::npos) {
                    next_boundary = req.body.find("\n" + boundry, pos);
                }
                if (next_boundary == std::string::npos) {
                    next_boundary = req.body.find(boundry, pos);
                }
                if (next_boundary == std::string::npos) {
                    std::cerr << "[Multipart Error] Boundary not found! pos=" << pos
                            << ", body_len=" << req.body.size() << std::endl;
                    std::cerr << "[Debug] Boundary was: " << boundry << std::endl;
                    break;
                }

                std::string part_data = req.body.substr(pos, next_boundary - pos);

                std::string name, filename, content_type;
                size_t name_pos = part_header.find("name=\"");
                if (name_pos != std::string::npos) {
                    size_t name_end = part_header.find("\"", name_pos + 6);
                    name = part_header.substr(name_pos + 6, name_end - name_pos - 6);
                }
                size_t file_pos = part_header.find("filename=\"");
                if (file_pos != std::string::npos) {
                    size_t file_end = part_header.find("\"", file_pos + 10);
                    filename = part_header.substr(file_pos + 10, file_end - file_pos - 10);
                }

                if (!filename.empty()) {
                    MultipartFile file;
                    file.filename = filename;
                    file.data = part_data;
                    req.files[name] = std::move(file);
                } else {
                    req.form_params[name] = part_data;
                }
                pos = next_boundary;
            }
        }
    }

    return true;
}

} // namespace crow
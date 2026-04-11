#pragma once
#include <algorithm>
#include<string>
#include <vector>
#include <cstdint>

namespace crow
{
    inline bool isequal(const std::string& a, const std::string& b) {
        if (a.size() != b.size())return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (tolower(a[i]) != tolower(b[i]))return false;
        }
        return true;
    }

    std::string get_mime_type(const std::string& path);

    namespace ws_util
    {
        std::string base64_encode(const std::vector<uint8_t>& data);

        inline uint32_t left_rotate(uint32_t value, size_t count) {
            return (value << count) ^ (value >> (32 - count));
        }

        std::vector<uint8_t> sha1(const std::string& data);

        std::string calculate_accept_key(const std::string& client_key);
    }
}
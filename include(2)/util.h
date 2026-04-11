#pragma once
#include<string>
#include <vector>
#include <cstdint>

namespace crow
{
    //判断两个字符串是否相等，大小写不敏感
    inline bool isequal(const std::string& a, const std::string& b) {
        if (a.size() != b.size())return false;
        for (int i = 0;i < a.size();++i) {
            if (tolower(a[i]) != tolower(b[i]))return false;
        }
        return true;
    }

    //根据文件路径来对文件类型进行推导
    inline std::string get_mime_type(const std::string& path) {
        size_t pos = path.find_last_of('.');
        //默认二进制流
        if (pos == std::string::npos) {
            return "application/octet-stream";
        }

        std::string ext = path.substr(pos);//截取下来
        //进行大小写转换
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
        if (ext == ".css") return "text/css; charset=utf-8";
        if (ext == ".js") return "application/javascript; charset=utf-8";
        if (ext == ".json") return "application/json; charset=utf-8";
        if (ext == ".png") return "image/png";
        if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
        if (ext == ".gif") return "image/gif";
        if (ext == ".svg") return "image/svg+xml";
        if (ext == ".ico") return "image/x-icon";
        if (ext == ".txt") return "text/plain; charset=utf-8";
        
        return "application/octet-stream";
    }


    namespace ws_util
    {
         // 1. Base64 编码器
        inline std::string base64_encode(const std::vector<uint8_t>& data) {
            static const char* b64_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::string ret;
            int i = 0, j = 0;
            uint8_t char_array_3[3], char_array_4[4];
            for (uint8_t c : data) {
                char_array_3[i++] = c;
                if (i == 3) {
                    char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
                    char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
                    char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
                    char_array_4[3] = char_array_3[2] & 0x3f;
                    for (i = 0; i < 4; i++) ret += b64_chars[char_array_4[i]];
                    i = 0;
                }
            }
            if (i) {
                for (j = i; j < 3; j++) char_array_3[j] = '\0';
                char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
                char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
                char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
                for (j = 0; j < i + 1; j++) ret += b64_chars[char_array_4[j]];
                while (i++ < 3) ret += '=';
            }
            return ret;
        }

        // 2. 辅助位运算
        inline uint32_t left_rotate(uint32_t value, size_t count) {
            return (value << count) ^ (value >> (32 - count));
        }

        // 3. SHA-1 哈希算法
        inline std::vector<uint8_t> sha1(const std::string& data) {
            uint32_t h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476, h4 = 0xC3D2E1F0;
            std::vector<uint8_t> buffer(data.begin(), data.end());
            uint64_t ml = buffer.size() * 8;
            buffer.push_back(0x80);
            while ((buffer.size() * 8) % 512 != 448) buffer.push_back(0);
            for (int i = 7; i >= 0; --i) buffer.push_back(static_cast<uint8_t>(ml >> (i * 8)));

            for (size_t offset = 0; offset < buffer.size(); offset += 64) {
                uint32_t w[80];
                for (int i = 0; i < 16; ++i) {
                    w[i] = (buffer[offset + i * 4] << 24) | (buffer[offset + i * 4 + 1] << 16) |
                        (buffer[offset + i * 4 + 2] << 8) | (buffer[offset + i * 4 + 3]);
                }
                for (int i = 16; i < 80; ++i) w[i] = left_rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
                uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
                for (int i = 0; i < 80; ++i) {
                    uint32_t f, k;
                    if (i < 20)      { f = (b & c) | ((~b) & d); k = 0x5A827999; }
                    else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
                    else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
                    else             { f = b ^ c ^ d; k = 0xCA62C1D6; }
                    uint32_t temp = left_rotate(a, 5) + f + e + k + w[i];
                    e = d; d = c; c = left_rotate(b, 30); b = a; a = temp;
                }
                h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
            }

            std::vector<uint8_t> hash(20);
            uint32_t* h_arr[] = { &h0, &h1, &h2, &h3, &h4 };
            for (int i = 0; i < 5; ++i) {
                hash[i * 4] = (*h_arr[i]) >> 24;
                hash[i * 4 + 1] = (*h_arr[i]) >> 16;
                hash[i * 4 + 2] = (*h_arr[i]) >> 8;
                hash[i * 4 + 3] = (*h_arr[i]);
            }
            return hash;
        }

        // 4. 一键计算 WebSocket 握手 Accept-Key
        inline std::string calculate_accept_key(const std::string& client_key) {
            // 魔法字符串，RFC6455 官方规定，绝不能改！
            std::string magic = client_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
            return base64_encode(sha1(magic));
        }
    }
}
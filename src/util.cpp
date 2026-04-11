#include "../include/util.h"

namespace crow {

/**
 * @brief 根据文件路径推导 MIME 类型
 * 
 * 通过文件扩展名判断内容类型，用于 HTTP 响应的 Content-Type 头。
 * 
 * @param path 文件路径
 * @return MIME 类型字符串，未知类型返回 "application/octet-stream"
 */
std::string get_mime_type(const std::string& path) {
    size_t pos = path.find_last_of('.');
    if (pos == std::string::npos) {
        return "application/octet-stream";
    }

    std::string ext = path.substr(pos);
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

namespace ws_util {

/**
 * @brief Base64 编码器
 * 
 * 将二进制数据编码为 Base64 字符串，用于 WebSocket 握手等场景。
 * 
 * @param data 待编码的二进制数据
 * @return Base64 编码后的字符串
 */
std::string base64_encode(const std::vector<uint8_t>& data) {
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

/**
 * @brief SHA-1 哈希算法
 * 
 * 实现标准的 SHA-1 哈希函数，用于生成消息摘要。
 * 
 * @param data 输入数据
 * @return 20 字节的哈希值
 */
std::vector<uint8_t> sha1(const std::string& data) {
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

/**
 * @brief 计算 WebSocket 握手 Accept-Key
 * 
 * 根据 RFC 6455 规范，将客户端发送的 Sec-WebSocket-Key 转换为 Accept-Key。
 * 算法：将 client_key 与固定魔法字符串拼接后进行 SHA-1 哈希，再进行 Base64 编码。
 * 
 * @param client_key 客户端发送的 Sec-WebSocket-Key
 * @return 计算后的 Accept-Key
 */
std::string calculate_accept_key(const std::string& client_key) {
    // 魔法字符串，RFC 6455 官方规定，绝不能改！
    std::string magic = client_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    return base64_encode(sha1(magic));
}

} // namespace ws_util

} // namespace crow
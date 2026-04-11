/**
 * @file Hpack.h
 * @brief HPACK 头部压缩实现
 * 
 * 该文件实现了 HTTP/2 协议中的 HPACK 头部压缩算法，包括：
 * - 静态字典表（Static Table）：预定义的常用头部字段
 * - 动态字典表（Dynamic Table）：运行时动态更新的头部字段
 * - Huffman 编码/解码：用于字符串压缩
 * - 编码器（HpackEncoder）：将头部编码为 HPACK 格式
 * - 解码器（HpackDecoder）：将 HPACK 格式解码为头部
 */

#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <cstring>
#include <algorithm>
#include <array>
#include <utility>
#include <cstdint>

namespace crow
{
    /**
     * @brief 敏感头部字段集合
     * 
     * 这些头部字段包含敏感信息，不应添加到动态字典表中。
     */
    const std::unordered_set<std::string> sensitive_headers = {
        "cookie", "authorization", "proxy-authorization", "set-cookie"
    };

    /**
     * @brief HPACK 静态字典表
     * 
     * 包含 HTTP/2 规范定义的 61 个预定义头部字段，索引从 1 开始。
     * 索引 0 保留用于特殊用途。
     */
    const std::vector<std::pair<std::string, std::string>> static_table = {
        {"", ""},
        {":authority", ""}, {":method", "GET"}, {":method", "POST"},
        {":path", "/"}, {":path", "/index.html"}, {":scheme", "http"},
        {":scheme", "https"}, {":status", "200"}, {":status", "204"},
        {":status", "206"}, {":status", "304"}, {":status", "400"},
        {":status", "404"}, {":status", "500"}, {"accept-charset", ""},
        {"accept-encoding", "gzip, deflate"}, {"accept-language", ""},
        {"accept-ranges", ""}, {"accept", ""}, {"access-control-allow-origin", ""},
        {"age", ""}, {"allow", ""}, {"authorization", ""}, {"cache-control", ""},
        {"content-disposition", ""}, {"content-encoding", ""},
        {"content-language", ""}, {"content-length", ""}, {"content-location", ""},
        {"content-range", ""}, {"content-type", ""}, {"cookie", ""}, {"date", ""},
        {"etag", ""}, {"expect", ""}, {"expires", ""}, {"from", ""}, {"host", ""},
        {"if-match", ""}, {"if-modified-since", ""}, {"if-none-match", ""},
        {"if-range", ""}, {"if-unmodified-since", ""}, {"last-modified", ""},
        {"link", ""}, {"location", ""}, {"max-forwards", ""},
        {"proxy-authenticate", ""}, {"proxy-authorization", ""}, {"range", ""},
        {"referer", ""}, {"refresh", ""}, {"retry-after", ""}, {"server", ""},
        {"set-cookie", ""}, {"strict-transport-security", ""},
        {"transfer-encoding", ""}, {"user-agent", ""}, {"vary", ""}, {"via", ""},
        {"www-authenticate", ""}
    };

    /**
     * @brief Huffman 编码表
     * 
     * 包含 257 个符号的 Huffman 编码（0-255 为字节值，256 为结束标记）。
     * 每个条目包含编码值和编码长度。
     */
    const std::array<std::pair<uint32_t, uint8_t>, 257> huffman_codes = {{
        {0x1ff8, 13},      {0x7fffd8, 23},    {0xfffffe2, 28},   {0xfffffe3, 28},
        {0xfffffe4, 28},   {0xfffffe5, 28},   {0xfffffe6, 28},   {0xfffffe7, 28},
        {0xfffffe8, 28},   {0xffffea, 24},    {0x3ffffffc, 30},  {0xfffffe9, 28},
        {0xfffffea, 28},   {0x3ffffffd, 30},  {0xfffffeb, 28},   {0xfffffec, 28},
        {0xfffffed, 28},   {0xfffffee, 28},   {0xfffffef, 28},   {0xffffff0, 28},
        {0xffffff1, 28},   {0xffffff2, 28},   {0x3fffffe, 30},   {0xffffff3, 28},
        {0xffffff4, 28},   {0xffffff5, 28},   {0xffffff6, 28},   {0xffffff7, 28},
        {0xffffff8, 28},   {0xffffff9, 28},   {0xffffffa, 28},   {0xffffffb, 28},
        {0x14, 6},         {0x3f8, 10},       {0x3f9, 10},       {0xffa, 12},
        {0x1ff9, 13},      {0x15, 6},         {0xf8, 8},         {0x7fa, 11},
        {0x3fa, 10},       {0x3fb, 10},       {0xf9, 8},         {0x7fb, 11},
        {0xfa, 8},         {0x16, 6},         {0x17, 6},         {0x18, 6},
        {0x0, 5},          {0x1, 5},          {0x2, 5},          {0x19, 6},
        {0x1a, 6},         {0x1b, 6},         {0x1c, 6},         {0x1d, 6},
        {0x1e, 6},         {0x1f, 6},         {0x5c, 7},         {0xfb, 8},
        {0x7ffc, 15},      {0x20, 6},         {0xffb, 12},       {0x3fc, 10},
        {0x1ffa, 13},      {0x21, 6},         {0x5d, 7},         {0x5e, 7},
        {0x5f, 7},         {0x60, 7},         {0x61, 7},         {0x62, 7},
        {0x63, 7},         {0x64, 7},         {0x65, 7},         {0x66, 7},
        {0x67, 7},         {0x68, 7},         {0x69, 7},         {0x6a, 7},
        {0x6b, 7},         {0x6c, 7},         {0x6d, 7},         {0x6e, 7},
        {0x6f, 7},         {0x70, 7},         {0x71, 7},         {0x72, 7},
        {0xfc, 8},         {0x73, 7},         {0xfd, 8},         {0x1ffb, 13},
        {0x7fff0, 19},     {0x1ffc, 13},      {0x3ffc, 14},      {0x22, 6},
        {0x7ffd, 15},      {0x3, 5},          {0x23, 6},         {0x4, 5},
        {0x24, 6},         {0x5, 5},          {0x25, 6},         {0x26, 6},
        {0x27, 6},         {0x6, 5},          {0x74, 7},         {0x75, 7},
        {0x28, 6},         {0x29, 6},         {0x2a, 6},         {0x7, 5},
        {0x2b, 6},         {0x76, 7},         {0x2c, 6},         {0x8, 5},
        {0x9, 5},          {0x2d, 6},         {0x77, 7},         {0x78, 7},
        {0x79, 7},         {0x7a, 7},         {0x7b, 7},         {0x7ffe, 15},
        {0x7fc, 11},       {0x3ffd, 14},      {0x1ffd, 13},      {0xffffffc, 28},
        {0xfffe6, 20},     {0x3fffd2, 22},    {0xfffe7, 20},     {0xfffe8, 20},
        {0x3fffd3, 22},    {0x3fffd4, 22},    {0x3fffd5, 22},    {0x7fffd9, 23},
        {0x3fffd6, 22},    {0x7fffda, 23},    {0x7fffdb, 23},    {0x7fffdc, 23},
        {0x7fffdd, 23},    {0x7fffde, 23},    {0xffffeb, 24},    {0x7fffdf, 23},
        {0xffffec, 24},    {0xffffed, 24},    {0x3fffd7, 22},    {0x7fffe0, 23},
        {0xffffee, 24},    {0x7fffe1, 23},    {0x7fffe2, 23},    {0x7fffe3, 23},
        {0x7fffe4, 23},    {0x1fffdc, 21},    {0x3fffd8, 22},    {0x7fffe5, 23},
        {0x3fffd9, 22},    {0x7fffe6, 23},    {0x7fffe7, 23},    {0xffffef, 24},
        {0x3fffda, 22},    {0x1fffdd, 21},    {0xfffe9, 20},     {0x3fffdb, 22},
        {0x3fffdc, 22},    {0x7fffe8, 23},    {0x7fffe9, 23},    {0x1fffde, 21},
        {0x7fffea, 23},    {0x3fffdd, 22},    {0x3fffde, 22},    {0xfffff0, 24},
        {0x1fffdf, 21},    {0x3fffdf, 22},    {0x7fffeb, 23},    {0x7fffec, 23},
        {0x1fffe0, 21},    {0x1fffe1, 21},    {0x3fffe0, 22},    {0x1fffe2, 21},
        {0x7fffed, 23},    {0x3fffe1, 22},    {0x7fffee, 23},    {0x7fffef, 23},
        {0xfffea, 20},     {0x3fffe2, 22},    {0x3fffe3, 22},    {0x3fffe4, 22},
        {0x7ffff0, 23},    {0x3fffe5, 22},    {0x3fffe6, 22},    {0x7ffff1, 23},
        {0x3ffffe0, 26},   {0x3ffffe1, 26},   {0xfffeb, 20},     {0x7fff1, 19},
        {0x3fffe7, 22},    {0x7ffff2, 23},    {0x3fffe8, 22},    {0x1ffffec, 25},
        {0x3ffffe2, 26},   {0x3ffffe3, 26},   {0x3ffffe4, 26},   {0x7ffffde, 27},
        {0x7ffffdf, 27},   {0x3ffffe5, 26},   {0xfffff1, 24},    {0x1ffffed, 25},
        {0x7fff2, 19},     {0x1fffe3, 21},    {0x3ffffe6, 26},   {0x7ffffe0, 27},
        {0x7ffffe1, 27},   {0x3ffffe7, 26},   {0x7ffffe2, 27},   {0xfffff2, 24},
        {0x1fffe4, 21},    {0x1fffe5, 21},    {0x3ffffe8, 26},   {0x3ffffe9, 26},
        {0xffffffd, 28},   {0x7ffffe3, 27},   {0x7ffffe4, 27},   {0x7ffffe5, 27},
        {0xfffec, 20},     {0xfffff3, 24},    {0xfffed, 20},     {0x1fffe6, 21},
        {0x3fffe9, 22},    {0x1fffe7, 21},    {0x1fffe8, 21},    {0x7ffff3, 23},
        {0x3fffea, 22},    {0x3fffeb, 22},    {0x1ffffee, 25},   {0x1ffffef, 25},
        {0xfffff4, 24},    {0xfffff5, 24},    {0x3ffffea, 26},   {0x7ffff4, 23},
        {0x3ffffeb, 26},   {0x7ffffe6, 27},   {0x3ffffec, 26},   {0x3ffffed, 26},
        {0x7ffffe7, 27},   {0x7ffffe8, 27},   {0x7ffffe9, 27},   {0x7ffffea, 27},
        {0x7ffffeb, 27},   {0xffffffe, 28},   {0x7ffffec, 27},   {0x7ffffed, 27},
        {0x7ffffee, 27},   {0x7ffffef, 27},   {0x7fffff0, 27},   {0x3ffffee, 26},
        {0x3fffffff, 30}
    }};

    /**
     * @brief HPACK 解码器类
     * 
     * 负责将 HPACK 编码的头部块解码为头部键值对。
     */
    class HpackDecoder {
    public:
        /**
         * @brief 构造函数
         */
        HpackDecoder() = default;

        /**
         * @brief 解码 HPACK 头部块
         * 
         * 将二进制数据解码为头部键值对映射。
         * @param data 编码数据指针
         * @param length 数据长度
         * @param headers 输出的头部映射
         * @return 解码成功返回 true
         */
        bool decode(const uint8_t* data, size_t length,
            std::unordered_map<std::string, std::string>& headers);

        /**
         * @brief 设置动态表最大大小
         * @param size 最大大小
         */
        void set_dynamic_table_size(size_t size) { max_dynamic_table_size_ = size; }

        /**
         * @brief 获取动态表当前大小
         * @return 当前条目数量
         */
        size_t get_dynamic_table_size() const { return dynamic_table_.size(); }

        /**
         * @brief 重置动态表
         */
        void reset_dynamic_table() {
            dynamic_table_.clear();
            dynamic_table_size_ = 0;
        }

    private:
        /**
         * @brief 解码单个头部字段
         * @param data 数据指针（引用传递，会被修改）
         * @param remaining 剩余长度（引用传递，会被修改）
         * @param headers 输出的头部映射
         * @return 解码成功返回 true
         */
        bool decode_field(const uint8_t*& data, size_t& remaining,
            std::unordered_map<std::string, std::string>& headers);

        /**
         * @brief 读取整数
         * 
         * 根据前缀位数读取可变长度编码的整数。
         * @param data 数据指针（引用传递，会被修改）
         * @param remaining 剩余长度（引用传递，会被修改）
         * @param prefix_bits 前缀位数
         * @return 读取的整数值
         */
        uint64_t read_integer(const uint8_t*& data, size_t& remaining,
            uint8_t prefix_bits);

        /**
         * @brief 读取字符串
         * 
         * 读取可能经过 Huffman 编码的字符串。
         * @param data 数据指针（引用传递，会被修改）
         * @param remaining 剩余长度（引用传递，会被修改）
         * @return 解码后的字符串
         */
        std::string read_string(const uint8_t*& data, size_t& remaining);

        /**
         * @brief 根据索引获取头部字段
         * 
         * 从静态表或动态表中获取指定索引的头部字段。
         * @param index 索引值
         * @param name 输出的字段名
         * @param value 输出的字段值
         * @return 获取成功返回 true
         */
        bool get_indexed_field(uint64_t index,
            std::string& name, std::string& value);

        /**
         * @brief 添加到动态表
         * 
         * 将头部字段添加到动态表，若超过最大大小则进行淘汰。
         * @param name 字段名
         * @param value 字段值
         */
        void add_to_dynamic_table(const std::string& name, const std::string& value);

        /**
         * @brief Huffman 解码
         * 
         * 将 Huffman 编码的二进制数据解码为字符串。
         * @param data 编码数据
         * @param length 数据长度
         * @return 解码后的字符串
         */
        std::string huffman_decode(const uint8_t* data, size_t length);

    private:
        std::vector<std::pair<std::string, std::string>> dynamic_table_;  ///< 动态字典表
        size_t dynamic_table_size_ = 0;         ///< 当前动态表条目数
        size_t max_dynamic_table_size_ = 4096;  ///< 动态表最大大小（字节）
    };

    /**
     * @brief HPACK 编码器类
     * 
     * 负责将头部键值对编码为 HPACK 格式的二进制数据。
     */
    class HpackEncoder {
    public:
        /**
         * @brief 构造函数
         */
        HpackEncoder() = default;

        /**
         * @brief 编码单个头部字段
         * @param name 字段名
         * @param value 字段值
         * @param is_sensitive 是否为敏感字段（不添加到动态表）
         * @return 编码后的二进制数据
         */
        std::vector<uint8_t> encode(const std::string& name, const std::string& value, bool is_sensitive = false);

        /**
         * @brief 编码头部映射
         * 
         * 将头部映射编码为 HPACK 格式。
         * @param headers 头部映射
         * @return 编码后的二进制数据
         */
        std::vector<uint8_t> encode(const std::unordered_map<std::string, std::string>& headers);

        /**
         * @brief 设置动态表最大大小
         * @param size 最大大小
         */
        void set_dynamic_table_size(size_t size) { max_dynamic_table_size_ = size; }

    private:
        /**
         * @brief 编码方法枚举
         */
        enum class EncodingMethod {
            INDEXED,           ///< 完全匹配索引
            LITERAL_WITH_INDEX,///< 名称匹配索引，值字面量
            LITERAL            ///< 完全字面量
        };

        /**
         * @brief 选择编码方法
         * 
         * 根据头部字段在静态表和动态表中的匹配情况选择最优编码方式。
         * @param name 字段名
         * @param value 字段值
         * @param out_index 输出匹配的索引
         * @param out_full_match 是否完全匹配
         * @return 选择的编码方法
         */
        EncodingMethod choose_encoding(const std::string& name, const std::string& value,
            uint64_t& out_index, bool& out_full_match);

        /**
         * @brief 查找完全匹配
         * 
         * 在静态表和动态表中查找名称和值都匹配的条目。
         * @param name 字段名
         * @param value 字段值
         * @return 匹配的索引（0 表示未找到）
         */
        uint64_t find_full_match(const std::string& name, const std::string& value);

        /**
         * @brief 查找名称匹配
         * 
         * 在静态表和动态表中查找名称匹配的条目。
         * @param name 字段名
         * @return 匹配的索引（0 表示未找到）
         */
        uint64_t find_name_match(const std::string& name);

        /**
         * @brief 写入整数
         * 
         * 将整数编码为可变长度格式。
         * @param output 输出缓冲区
         * @param value 整数值
         * @param prefix_bits 前缀位数
         * @param first_byte 第一个字节的初始值
         */
        void write_integer(std::vector<uint8_t>& output, uint64_t value,
            uint8_t prefix_bits, uint8_t first_byte);

        /**
         * @brief 写入字符串
         * 
         * 将字符串写入输出缓冲区，可选使用 Huffman 编码。
         * @param output 输出缓冲区
         * @param str 字符串
         * @param huffman 是否使用 Huffman 编码
         */
        void write_string(std::vector<uint8_t>& output, const std::string& str, bool huffman);

        /**
         * @brief Huffman 编码
         * 
         * 将字符串编码为 Huffman 格式。
         * @param str 输入字符串
         * @return 编码后的二进制数据
         */
        std::vector<uint8_t> huffman_encode(const std::string& str);

        /**
         * @brief 添加到动态表
         * 
         * 将头部字段添加到动态表。
         * @param name 字段名
         * @param value 字段值
         */
        void add_to_dynamic_table(const std::string& name, const std::string& value);

    private:
        std::vector<std::pair<std::string, std::string>> dynamic_table_;  ///< 动态字典表
        size_t dynamic_table_size_ = 0;         ///< 当前动态表条目数
        size_t max_dynamic_table_size_ = 4096;  ///< 动态表最大大小（字节）
    };

} // namespace crow
#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <cstring>
#include <algorithm>
#include <array>    // 必须加，用于 std::array
#include <utility>  // 必须加，用于 std::pair
#include <cstdint>  // 你已经有了，用于 uint32_t/uint8_t

namespace crow
{

    // 敏感头部列表（永不缓存）
    const std::unordered_set<std::string> sensitive_headers = {
        "cookie", "authorization", "proxy-authorization", "set-cookie"
    };

        
        // 静态表定义（与解码器完全共用）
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

// RFC 7541 Appendix B: Huffman Code Table - 标准编码表
// 格式: {code_value, bit_length}
// 代码值是左对齐的（高位在前），解码时需要右对齐比较
const std::array<std::pair<uint32_t, uint8_t>, 257> huffman_codes = {{
    // ==================== 0x00-0x1F (32个，索引0-31) ====================
    {0x1ff8, 13},      // 0x00
    {0x7fffd8, 23},    // 0x01
    {0xfffffe2, 28},   // 0x02
    {0xfffffe3, 28},   // 0x03
    {0xfffffe4, 28},   // 0x04
    {0xfffffe5, 28},   // 0x05
    {0xfffffe6, 28},   // 0x06
    {0xfffffe7, 28},   // 0x07
    {0xfffffe8, 28},   // 0x08
    {0xffffea, 24},    // 0x09
    {0x3ffffffc, 30},  // 0x0A
    {0xfffffe9, 28},   // 0x0B
    {0xfffffea, 28},   // 0x0C
    {0x3ffffffd, 30},  // 0x0D
    {0xfffffeb, 28},   // 0x0E
    {0xfffffec, 28},   // 0x0F
    {0xfffffed, 28},   // 0x10
    {0xfffffee, 28},   // 0x11
    {0xfffffef, 28},   // 0x12
    {0xffffff0, 28},   // 0x13
    {0xffffff1, 28},   // 0x14
    {0xffffff2, 28},   // 0x15
    {0x3fffffe, 30},   // 0x16
    {0xffffff3, 28},   // 0x17
    {0xffffff4, 28},   // 0x18
    {0xffffff5, 28},   // 0x19
    {0xffffff6, 28},   // 0x1A
    {0xffffff7, 28},   // 0x1B
    {0xffffff8, 28},   // 0x1C
    {0xffffff9, 28},   // 0x1D
    {0xffffffa, 28},   // 0x1E
    {0xffffffb, 28},   // 0x1F

    // ==================== 0x20-0x3F (32个，索引32-63) ====================
    {0x14, 6},         // 0x20 ' '
    {0x3f8, 10},       // 0x21 '!'
    {0x3f9, 10},       // 0x22 '"'
    {0xffa, 12},       // 0x23 '#'
    {0x1ff9, 13},      // 0x24 '$'
    {0x15, 6},         // 0x25 '%'
    {0xf8, 8},         // 0x26 '&'
    {0x7fa, 11},       // 0x27 '\''
    {0x3fa, 10},       // 0x28 '('
    {0x3fb, 10},       // 0x29 ')'
    {0xf9, 8},         // 0x2A '*'
    {0x7fb, 11},       // 0x2B '+'
    {0xfa, 8},         // 0x2C ','
    {0x16, 6},         // 0x2D '-'
    {0x17, 6},         // 0x2E '.'
    {0x18, 6},         // 0x2F '/'
    {0x0, 5},          // 0x30 '0'
    {0x1, 5},          // 0x31 '1'
    {0x2, 5},          // 0x32 '2'
    {0x19, 6},         // 0x33 '3'
    {0x1a, 6},         // 0x34 '4'
    {0x1b, 6},         // 0x35 '5'
    {0x1c, 6},         // 0x36 '6'
    {0x1d, 6},         // 0x37 '7'
    {0x1e, 6},         // 0x38 '8'
    {0x1f, 6},         // 0x39 '9'
    {0x5c, 7},         // 0x3A ':'
    {0xfb, 8},         // 0x3B ';'
    {0x7ffc, 15},      // 0x3C '<'
    {0x20, 6},         // 0x3D '='
    {0xffb, 12},       // 0x3E '>'
    {0x3fc, 10},       // 0x3F '?'

    // ==================== 0x40-0x5F (32个，索引64-95) ====================
    {0x1ffa, 13},      // 0x40 '@'
    {0x21, 6},         // 0x41 'A'
    {0x5d, 7},         // 0x42 'B'
    {0x5e, 7},         // 0x43 'C'
    {0x5f, 7},         // 0x44 'D'
    {0x60, 7},         // 0x45 'E'
    {0x61, 7},         // 0x46 'F'
    {0x62, 7},         // 0x47 'G'
    {0x63, 7},         // 0x48 'H'
    {0x64, 7},         // 0x49 'I'
    {0x65, 7},         // 0x4A 'J'
    {0x66, 7},         // 0x4B 'K'
    {0x67, 7},         // 0x4C 'L'
    {0x68, 7},         // 0x4D 'M'
    {0x69, 7},         // 0x4E 'N'
    {0x6a, 7},         // 0x4F 'O'
    {0x6b, 7},         // 0x50 'P'
    {0x6c, 7},         // 0x51 'Q'
    {0x6d, 7},         // 0x52 'R'
    {0x6e, 7},         // 0x53 'S'
    {0x6f, 7},         // 0x54 'T'
    {0x70, 7},         // 0x55 'U'
    {0x71, 7},         // 0x56 'V'
    {0x72, 7},         // 0x57 'W'
    {0xfc, 8},         // 0x58 'X'
    {0x73, 7},         // 0x59 'Y'
    {0xfd, 8},         // 0x5A 'Z'
    {0x1ffb, 13},      // 0x5B '['
    {0x7fff0, 19},     // 0x5C '\' (注意：nghttp2表中此项为{19, 0x7fff0u})
    {0x1ffc, 13},      // 0x5D ']' (注意：nghttp2表中此项为{13, 0x1ffcu})
    {0x3ffc, 14},      // 0x5E '^' (注意：nghttp2表中此项为{14, 0x3ffcu})
    {0x22, 6},         // 0x5F '_'

    // ==================== 0x60-0x7F (32个，索引96-127) ====================
    {0x7ffd, 15},      // 0x60 '`'
    {0x3, 5},          // 0x61 'a'
    {0x23, 6},         // 0x62 'b'
    {0x4, 5},          // 0x63 'c'
    {0x24, 6},         // 0x64 'd'
    {0x5, 5},          // 0x65 'e'
    {0x25, 6},         // 0x66 'f'
    {0x26, 6},         // 0x67 'g'
    {0x27, 6},         // 0x68 'h'
    {0x6, 5},          // 0x69 'i'
    {0x74, 7},         // 0x6A 'j'
    {0x75, 7},         // 0x6B 'k'
    {0x28, 6},         // 0x6C 'l'
    {0x29, 6},         // 0x6D 'm'
    {0x2a, 6},         // 0x6E 'n'
    {0x7, 5},          // 0x6F 'o'
    {0x2b, 6},         // 0x70 'p'
    {0x76, 7},         // 0x71 'q'
    {0x2c, 6},         // 0x72 'r'
    {0x8, 5},          // 0x73 's'
    {0x9, 5},          // 0x74 't'
    {0x2d, 6},         // 0x75 'u'
    {0x77, 7},         // 0x76 'v'
    {0x78, 7},         // 0x77 'w'
    {0x79, 7},         // 0x78 'x'
    {0x7a, 7},         // 0x79 'y'
    {0x7b, 7},         // 0x7A 'z'
    {0x7ffe, 15},      // 0x7B '{'
    {0x7fc, 11},       // 0x7C '|' (注意：nghttp2表中此项为{11, 0x7fcu})
    {0x3ffd, 14},      // 0x7D '}' (注意：nghttp2表中此项为{14, 0x3ffdu})
    {0x1ffd, 13},      // 0x7E '~' (注意：nghttp2表中此项为{13, 0x1ffdu})
    {0xffffffc, 28},   // 0x7F DEL (注意：nghttp2表中此项为{28, 0xffffffcu})

    // ==================== 0x80-0xFF (128个，索引128-255) ====================
    {0xfffe6, 20},     // 0x80
    {0x3fffd2, 22},    // 0x81
    {0xfffe7, 20},     // 0x82
    {0xfffe8, 20},     // 0x83
    {0x3fffd3, 22},    // 0x84
    {0x3fffd4, 22},    // 0x85
    {0x3fffd5, 22},    // 0x86
    {0x7fffd9, 23},    // 0x87
    {0x3fffd6, 22},    // 0x88
    {0x7fffda, 23},    // 0x89
    {0x7fffdb, 23},    // 0x8A
    {0x7fffdc, 23},    // 0x8B
    {0x7fffdd, 23},    // 0x8C
    {0x7fffde, 23},    // 0x8D
    {0xffffeb, 24},    // 0x8E
    {0x7fffdf, 23},    // 0x8F
    {0xffffec, 24},    // 0x90
    {0xffffed, 24},    // 0x91
    {0x3fffd7, 22},    // 0x92
    {0x7fffe0, 23},    // 0x93
    {0xffffee, 24},    // 0x94
    {0x7fffe1, 23},    // 0x95
    {0x7fffe2, 23},    // 0x96
    {0x7fffe3, 23},    // 0x97
    {0x7fffe4, 23},    // 0x98
    {0x1fffdc, 21},    // 0x99
    {0x3fffd8, 22},    // 0x9A
    {0x7fffe5, 23},    // 0x9B
    {0x3fffd9, 22},    // 0x9C
    {0x7fffe6, 23},    // 0x9D
    {0x7fffe7, 23},    // 0x9E
    {0xffffef, 24},    // 0x9F
    {0x3fffda, 22},    // 0xA0
    {0x1fffdd, 21},    // 0xA1
    {0xfffe9, 20},     // 0xA2
    {0x3fffdb, 22},    // 0xA3
    {0x3fffdc, 22},    // 0xA4
    {0x7fffe8, 23},    // 0xA5
    {0x7fffe9, 23},    // 0xA6
    {0x1fffde, 21},    // 0xA7
    {0x7fffea, 23},    // 0xA8
    {0x3fffdd, 22},    // 0xA9
    {0x3fffde, 22},    // 0xAA
    {0xfffff0, 24},    // 0xAB
    {0x1fffdf, 21},    // 0xAC
    {0x3fffdf, 22},    // 0xAD
    {0x7fffeb, 23},    // 0xAE
    {0x7fffec, 23},    // 0xAF
    {0x1fffe0, 21},    // 0xB0
    {0x1fffe1, 21},    // 0xB1
    {0x3fffe0, 22},    // 0xB2
    {0x1fffe2, 21},    // 0xB3
    {0x7fffed, 23},    // 0xB4
    {0x3fffe1, 22},    // 0xB5
    {0x7fffee, 23},    // 0xB6
    {0x7fffef, 23},    // 0xB7
    {0xfffea, 20},     // 0xB8
    {0x3fffe2, 22},    // 0xB9
    {0x3fffe3, 22},    // 0xBA
    {0x3fffe4, 22},    // 0xBB
    {0x7ffff0, 23},    // 0xBC
    {0x3fffe5, 22},    // 0xBD
    {0x3fffe6, 22},    // 0xBE
    {0x7ffff1, 23},    // 0xBF
    {0x3ffffe0, 26},   // 0xC0
    {0x3ffffe1, 26},   // 0xC1
    {0xfffeb, 20},     // 0xC2
    {0x7fff1, 19},     // 0xC3
    {0x3fffe7, 22},    // 0xC4
    {0x7ffff2, 23},    // 0xC5
    {0x3fffe8, 22},    // 0xC6
    {0x1ffffec, 25},   // 0xC7
    {0x3ffffe2, 26},   // 0xC8
    {0x3ffffe3, 26},   // 0xC9
    {0x3ffffe4, 26},   // 0xCA
    {0x7ffffde, 27},   // 0xCB
    {0x7ffffdf, 27},   // 0xCC
    {0x3ffffe5, 26},   // 0xCD
    {0xfffff1, 24},    // 0xCE
    {0x1ffffed, 25},   // 0xCF
    {0x7fff2, 19},     // 0xD0
    {0x1fffe3, 21},    // 0xD1
    {0x3ffffe6, 26},   // 0xD2
    {0x7ffffe0, 27},   // 0xD3
    {0x7ffffe1, 27},   // 0xD4
    {0x3ffffe7, 26},   // 0xD5
    {0x7ffffe2, 27},   // 0xD6
    {0xfffff2, 24},    // 0xD7
    {0x1fffe4, 21},    // 0xD8
    {0x1fffe5, 21},    // 0xD9
    {0x3ffffe8, 26},   // 0xDA
    {0x3ffffe9, 26},   // 0xDB
    {0xffffffd, 28},   // 0xDC
    {0x7ffffe3, 27},   // 0xDD
    {0x7ffffe4, 27},   // 0xDE
    {0x7ffffe5, 27},   // 0xDF
    {0xfffec, 20},     // 0xE0
    {0xfffff3, 24},    // 0xE1
    {0xfffed, 20},     // 0xE2
    {0x1fffe6, 21},    // 0xE3
    {0x3fffe9, 22},    // 0xE4
    {0x1fffe7, 21},    // 0xE5
    {0x1fffe8, 21},    // 0xE6
    {0x7ffff3, 23},    // 0xE7
    {0x3fffea, 22},    // 0xE8
    {0x3fffeb, 22},    // 0xE9
    {0x1ffffee, 25},   // 0xEA
    {0x1ffffef, 25},   // 0xEB
    {0xfffff4, 24},    // 0xEC
    {0xfffff5, 24},    // 0xED
    {0x3ffffea, 26},   // 0xEE
    {0x7ffff4, 23},    // 0xEF
    {0x3ffffeb, 26},   // 0xF0
    {0x7ffffe6, 27},   // 0xF1
    {0x3ffffec, 26},   // 0xF2
    {0x3ffffed, 26},   // 0xF3
    {0x7ffffe7, 27},   // 0xF4
    {0x7ffffe8, 27},   // 0xF5
    {0x7ffffe9, 27},   // 0xF6
    {0x7ffffea, 27},   // 0xF7
    {0x7ffffeb, 27},   // 0xF8
    {0xffffffe, 28},   // 0xF9
    {0x7ffffec, 27},   // 0xFA
    {0x7ffffed, 27},   // 0xFB
    {0x7ffffee, 27},   // 0xFC
    {0x7ffffef, 27},   // 0xFD
    {0x7fffff0, 27},   // 0xFE
    {0x3ffffee, 26},   // 0xFF

    // ==================== EOS (索引256) ====================
    {0x3fffffff, 30}   // 结束符
}};
/*
    每一个tcp连接里面有多个流，但是只有1个全局的静态表和哈夫曼表，这俩只读，无所谓，同时也维护了
       一个所有流共享的解码动态表（收到客户端请求解析时）和编码动态表（发给客户端消息时，
        但是现在的问题是，每一个流立面都有一个独立的解码器，那就代表这每一个流都有一个自己的解码动态表
        我认为这是不正确的。然而现在编码器只在session中有一个唯一单例，要是在发送中同时有好多不同流的帧
        都需要编码，那么编码动态表不会发生竞争乱套么？

        HTTP/2 协议明确规定：HPACK 的动态表（上下文）是严格与“TCP 连接（Connection）”绑定的
        ，而不是与“流（Stream）”绑定，更绝不能是全局共享的。

        1. 解码器被分配到了 Stream 中（完全错误）

            在 Http2Stream.h 中，每个流持有一个独立的 HpackDecoder decoder_;。
            灾难后果：客户端发来的 Stream 1 请求把某个头部加入到了动态表里；
            接着发 Stream 3，客户端认为服务端动态表里已经有这个记录了，所以直接发了一个简单的数字索引。
            但是你服务端的 Stream 3 的解码器是个全新的空表，根本找不到这个索引！此时解码会立刻崩溃。

        2. 编码器使用了全局 static 单例（极度危险）

            在 Hpack.h 中，居然使用了 static HpackEncoder encoder; 作为全局单例返回。
            灾难后果：这不仅是同一个连接的所有流在共享，而是所有 TCP 连接、所有用户都在共享同一个动态表！
            A 用户的隐私头部（假设未标记敏感）被编码后塞进动态表，
            B 用户连接时可能会因为索引碰撞导致发生严重的数据泄露和内存覆盖。

        3. 并发编码导致的“状态与发送顺序错位”竞争（正如你所担忧的）

            如果两个流并行处理完业务，同时调用编码器发送 HEADERS 帧，由于没有保护：

                线程 A 编码了 Stream 1 的头部（动态表更新）。

                线程 B 编码了 Stream 2 的头部（动态表更新）。

                致命乱序：如果 线程 B 的帧先进入了 TCP 发送队列，而客户端先收到了 Stream 2 的帧，
                客户端试图用动态表去解码，但此时客户端的表里还没同步 Stream 1 带来的状态变更！
                状态瞬间错乱，客户端会报出 COMPRESSION_ERROR 并强制断开连接。

        🛠️ 解决与重构方案

            核心原则：

                一个 Session (TCP连接) = 独立且唯一的一对 HpackEncoder 和 HpackDecoder。

                绝对不能用全局 static 单例，必须作为 Session 的成员变量。

                “头部编码”与“帧入队”必须加锁保证是强绑定的原子操作，确保帧的发包顺序与动态表的更新顺序绝对一致。



你真的非常严谨！思考深度完全达到了底层协议开发者的水平。

关于你的这两个疑问，我们逐一拆解。这里面隐藏着 网络 I/O 读写模型的本质区别。
疑问一：是不是忘了初始化 Session 里面的编解码器？

答案是：不需要显式初始化，C++ 会帮我们自动完成。

在之前的错误代码中，由于编码器是全局单例，Session 里存的是一个引用 (HpackEncoder& hpack_encoder_;)，引用必须在构造函数的初始化列表中初始化。

重构之后，我们把它改成了普通的对象成员变量：
code C++

private:
    HpackEncoder hpack_encoder_; // 变成普通对象，不再是引用
    HpackDecoder hpack_decoder_; // 变成普通对象

在 C++ 中，当 Session 被实例化时，这两个对象会自动调用它们自己的默认构造函数（HpackEncoder() 和 HpackDecoder()）。
在它们的默认构造函数中，内部的 dynamic_table_ 会被自动初始化为空的 std::vector，dynamic_table_size_ 初始化为 0。

这完美符合 HTTP/2 标准：每个新建立的连接，双方的动态表都必须是从零开始的空表。
疑问二：多个流同时进行解码操作，Session 唯一的解码动态表会不会乱套？

答案是：绝对不会乱套，而且解码器（Decoder）连锁都不需要加！

为什么发送端（Encoder）需要加锁防并发，而接收端（Decoder）完全不需要？这就要说到 TCP 协议的特性 和 Asio 异步读取的单链条设计 了。
1. TCP 保证了数据的绝对串行到达

HTTP/2 是跑在一个 TCP 连接上的。虽然逻辑上有无数个流（Stream 1, Stream 3, Stream 5...），
但它们在底层的网线上，是被切成一个个 Frame（帧），排着队一条线发过来的。

即使客户端是多线程并发发送，客户端的底层也会把这些帧排好序变成二进制流。到达服务器网卡时，
顺序是绝对固定的（比如先到 Stream 1 的 HEADERS 帧，紧接着到 Stream 3 的 HEADERS 帧）。

2. Asio 的读取模型是“单向链条”

看看你代码里读取帧的逻辑（do_http2_read_frame）：

    发起 async_read 读取一段数据。

    读到数据后，进入回调函数。

    解析出帧头 -> 解析出负载 -> 调用 HpackDecoder 解码（更新动态表）。

    当前这一个帧完全处理完之后。

    再次调用 do_http2_read_frame 发起下一次读取。

这是一个 “读完上一个 -> 处理上一个 -> 再读下一个” 的线性闭环（也就是常说的 Implicit Strand）。

哪怕你的 Asio 跑在 100 个线程的线程池里，对于同一个 TCP 连接，永远不可能出现两个线程在同一微秒去解析两段不同的帧。
因为下一次读取动作，必须等上一次回调执行完才会触发。

3. 编解码的非对称性（核心差异）

正是因为这个原因，HTTP/2 在同一个连接中，读与写的并发场景是完全不对称的：

    【解码（读）- 绝对安全】：
    收数据是被动的。TCP 保证了先发先到，Asio 保证了按序读取。客户端是按什么顺序把 HEADERS 塞进 TCP 的，你这边就会以一模一样的顺序一行一行去解码。动态表的状态变化与客户端严格一致，天然不会有并发竞争。

    【编码（写）- 极度危险】：
    发数据是主动的。你的服务器收到请求后，交给了业务代码（可能是连接池、数据库查询、磁盘 I/O）。不同 Stream 的业务耗时完全不同！
    Stream 1 查库花了 500ms，Stream 3 命中缓存花了 5ms。
    此时，Stream 1 和 Stream 3 的业务线程可能在同一个瞬间组装好了响应，同时调用 send_http2_response 向下发。如果没有那把 hpack_encode_mutex_ 锁，这两个线程就会同时操作同一个编码动态表，直接导致内存越界或状态错乱。

总结

    初始化： C++ 类的机制已经确保了 HpackEncoder 和 HpackDecoder 对象随着 Session 创建时处于完美的初始状态。

    解码并发： 网络数据的接收是线性的（同一连接内），解码是串行的，所以全局唯一的解码动态表非常安全。

    编码并发： 业务逻辑处理是并行的，所以主动发送时的全局唯一编码动态表必须加锁（我们昨天已经加上了）。

你的直觉非常好，能联想到接收端会不会也有并发问题，说明你已经开始从“多线程生命周期”的角度去审视整个网络框架了！
*/
/*

        1. 静态表
            ✅ 全球统一、内置在协议里
            ✅ 浏览器 / 服务器出厂就一模一样
            ✅ 无需传输、无需同步
        2. 动态表
            ✅ 每个连接独立，两端各存一份副本
            ✅ 不传输表内容，靠协议规则自动同步
            ✅ 发送方添加 → 接收方自动复制添加
            ✅ 满了一起删最旧的，永远一致

        阶段 1：连接建立

            客户端：动态表 = 空
            服务端：动态表 = 空
            静态表：完全一致
            协商：双方约定动态表最大大小 4096 字节

        阶段 2：客户端发送请求（编码）
        客户端要发头部：host: www.baidu.com

            客户端编码器选择 带索引名称的字面值（0x40）
            客户端把这条头部添加到自己的动态表
            压缩后发送二进制数据给服务端

        阶段 3：服务端接收请求（解码）
        服务端收到二进制数据：

            解码器识别出是 0x40 类型（带索引名称，需要加动态表）
            解码出 host: www.baidu.com
            服务端立刻把这条头部添加到自己的动态表
            ✅ 此时：客户端动态表 = 服务端动态表（完全同步）

        阶段 4：服务端回复响应
        服务端要返回 host: www.baidu.com：

            直接查自己的动态表，拿到索引
            发送索引给客户端
            客户端查自己的动态表，直接还原头部

        阶段 5：动态表满了
        两端都按照 LRU（删最旧的） 规则清理，自动同步，不会出错。
    */

    /**
     *
     *五、最终极简总结（背会这 3 句）

        一个连接 = 2 个独立动态表
        → 不是重复，是分工不同
        两个表内容完全不一样
        → 一个存请求头，一个存响应头
        绝对不能全局共享
        → 连接隔离 = 唯一正确的设计

        同一个服务端连接里的 2 个动态表，分工是天壤之别：
        1. 请求动态表（解码器用）
        只存：客户端发给服务端的 请求头比如：

            :method: GET
            host: xxx.com
            cookie: 123
            user-agent: chrome

        2. 响应动态表（编码器用）
        只存：服务端发给客户端的 响应头比如：

            :status: 200
            server: nginx
            content-type: text/html
            set-cookie: sess=456


     */


/**
 * HPACK 解码器 (RFC 7541)
 * 支持静态表 (62个条目) 和动态表
 *HPACK 核心：静态表（预定义常用头部）+ 动态表（会话缓存自定义头部）+ 变长编码，
 *用索引代替完整字符串传输头部，实现压缩。
 */
    
 //HPACK 解码器（核心，解析压缩后的头部二进制数据）
class HpackDecoder {
public:
    HpackDecoder() = default;

    // 解码整个头部块，主解码函数，提供公开接口
    /*
        data：压缩后的二进制头部数据指针
        length：数据长度
        headers：输出参数，存储解码后的原始头部键值对
    */
    bool decode(const uint8_t* data, size_t length,
        std::unordered_map<std::string, std::string>& headers) {
        const uint8_t* ptr = data;
        size_t remaining = length;
        //循环调用 decode_field 解析每一个头部字段，直到数据读完
        while (remaining > 0) {
            if (!decode_field(ptr, remaining, headers)) {
                return false;
            }
        }
        return true;
    }
    
    // 动态表最大大小
    void set_dynamic_table_size(size_t size) { max_dynamic_table_size_ = size; }
    size_t get_dynamic_table_size() const { return dynamic_table_.size(); }
    
    // 重置动态表
    void reset_dynamic_table() { 
        dynamic_table_.clear(); 
        dynamic_table_size_ = 0; 
    }
    
private:
    // 解析单个头部字段
    /*
        HPACK 最核心逻辑，通过首字节的位掩码判断头部字段类型，分 4 种类型解析
            首字节掩码	       类型	                说明
        0x80(1xxxxxxx)	索引头部字段	        直接用索引查静态 / 动态表
        0x40(01xxxxxx)	带索引名称的字面值	     名称用索引，值为原始字符串
        0x00(0000xxxx)	字面值（不加入动态表）	  名称 / 值都是字符串，不缓存
        0x10(0001xxxx)	字面值（永不加入动态表）   敏感头部（如 Cookie），不缓存
    */
    bool decode_field(const uint8_t*& data, size_t& remaining,
        std::unordered_map<std::string, std::string>& headers) {
        if (remaining == 0) return false;
    
        uint8_t first_byte = data[0];//拿到第一个字节
        
        // 1. 索引头部字段 (6.1)，first_byte & 0x80 （1000 0000）确保第一个位一定是1
        /*
            只发一个数字（索引），不发任何字符串对方拿到数字，
            直接查「静态表 + 动态表」，瞬间得到完整的 name: value。
            你发：2     对方查表：索引 2 = :method: GET
        */
        if ((first_byte & 0x80) != 0) {
            //获取索引
            uint64_t index = read_integer(data, remaining, 7);
            std::string name, value;
            //查找具体内容
            if (get_indexed_field(index, name, value)) {
                headers[name] = value;
                return true;
            }
            return false;
        }   
    
        // 2. 字面值头部字段 (6.2)
        std::string name, value; 
        
        // 2.1 带索引名称的字面值 (6.2.1)，最常用
        // first_byte & 0xC0（1100 0000）确保第一位一定不是1, 并且第二位一定是1
        /*
            头部名字用索引（省流量），头部值发字符串（新内容）解析完后，
            自动记到动态表里，下次直接发索引。
            名字：索引 38 = host（发索引，省流量）
            值：www.baidu.com（发字符串）
            组合：host: www.baidu.com
        */
        if ((first_byte & 0xC0) == 0x40) {
            // 读取整数：前缀6位（RFC规定），得到【头部名称的索引】
            uint64_t index = read_integer(data, remaining, 6);
            if (!get_indexed_field(index, name, value)) {
                //如果动态表里面没有的话，如果有的话就直接拿到了，
                //然后更新data和remaning，这样就能正确找到提取value
                name = read_string(data, remaining);
            }
            //获得后面的字符串的值
            value = read_string(data, remaining);
            //存进headers跟动态表中
            headers[name] = value;
            add_to_dynamic_table(name, value);
            return true;
        }

        // 2.2 字面值，不添加到动态表 (6.2.2)
        // first_byte & 0xF0 （1111 0000）确保前四位一定是全0
        /*
            名字和值全都发原始字符串，不缓存一次性使用的头部，用完就扔，没必要记下来。
            临时头部：temp: 123
            只用一次，下次不会再发 → 不缓存，省内存
        */
        if ((first_byte & 0xF0) == 0x00) {
            uint64_t index = read_integer(data, remaining, 4);
            if (!get_indexed_field(index, name, value)) {
                name = read_string(data, remaining);
            }
            value = read_string(data, remaining);
            
            headers[name] = value;
            return true;
        }
        
        // 2.3 字面值，永不添加到动态表 (6.2.3)，
        //first_byte & 0xF0（1111 0000）确保前4为位一定是0001的形式
        /*
            名字和值全都发原始字符串，永远不缓存专门给敏感信息用，绝对不记录，防止泄露。
            Cookie: 我的登录凭证
            Token: 我的密钥
            ❌ 绝对不能存到动态表，否则会泄露隐私
        */
        if ((first_byte & 0xF0) == 0x10) {
            uint64_t index = read_integer(data, remaining, 4);
            if (!get_indexed_field(index, name, value)) {
                name = read_string(data, remaining);
            }
            value = read_string(data, remaining);
            
            headers[name] = value;
            return true;
        }
        
        return false;
    
    }
    
    // 读取整数 (RFC 7541 Section 5.1)
    /*
        HTTP/2 为了省带宽，不用固定 4 字节的 int，而是用变长整数：小数字 1 字节，大数字多字节
        返回 64 位无符号整数，处理二进制流，解析变长编码整数。
    */
    uint64_t read_integer(const uint8_t*& data, size_t& remaining,
        uint8_t prefix_bits) {
        if (remaining == 0) return 0;

        // prefix_bits=7 → mask= 0111 1111（只取第一个字节的低 7 位）
        uint8_t mask = (1 << prefix_bits) - 1;
        //提取第一个字节的前缀有效位，作为整数的初始值。高位是类型标识，不能读
        uint64_t value = data[0] & mask;
        
        if (value == mask) {
            // 多字节整数，如果 初始值 = 掩码最大值 → 说明数字太大，需要继续读后续字节
            // 检查是否有后续字节
            if (remaining < 2) return 0;
            //m = 移位位数，每读一个字节，左移 7 位（HPACK 规定每个后续字节只存 7 位有效数据）
            uint64_t m = 0;
            size_t bytes_read = 1;//已经读了1 个字节（第一个字节），记录已读长度。

            //循环读后续字节，不超过剩余数据长度
            while (bytes_read < remaining) {
                //HPACK 整数最多 5 个字节，超过直接返回 0（避免内存溢出）。
                if (bytes_read > 5) return 0; // 防止溢出
                
                uint8_t b = data[bytes_read]; //获得对应字节
                value += (b & 0x7F) * (1ULL << m); // b & 0x7F只取7为有效数字
                m += 7;
                
                bytes_read++;
                //字节最高位 = 0 → 整数读完，退出循环。最高位 = 1 → 还有下一个字节，继续读
                if ((b & 0x80) == 0) break;
            }
            //指针后移「已读字节数」，剩余长度扣减「已读字节数」
            data += bytes_read;
            remaining -= bytes_read;
            return value;
        } else {
            // 否则 → 单字节整数，直接返回
            data++;
            remaining--;
            return value;
        }
    }
    
    // 读取字符串 (RFC 7541 Section 5.2)
    //HPACK 里的字符串格式固定：1 字节（ 标志位 + 变长长度 ）+ 字符串内容
    //HPACK 字符串没有单独的标志字节，第一个字节的 8 位被拆分：最高 1 位 = 是不是压缩，低 7 位 = 字符串多长
    std::string read_string(const uint8_t*& data, size_t& remaining) {
            if (remaining == 0) return "";
            //判断：字符串是否用了哈夫曼压缩
            /*
                字符串的第一个字节最高位 = 哈夫曼标志位
                0x80 = 二进制 10000000
                运算结果为 true → 哈夫曼编码字符串（压缩过）
                运算结果为 false → 普通明文字符串（没压缩）
            */
            bool huffman = (data[0] & 0x80) != 0;
            /*
                调用我们之前学的 read_integer 函数
                前缀 7 位（协议强制规定），读取字符串的字节长度
                重点：执行完这行，data 指针已经自动跳过了「长度字段」，指向字符串内容了！
            */
            uint64_t length = read_integer(data, remaining, 7);
            
            if (length > remaining) return "";
            
            std::string result;
            if (huffman) {
                // Huffman 解码 (简化实现，实际需要完整哈夫曼表)
                result = huffman_decode(data, length);
            } else {
                // 直接将 data 指向的二进制数据，转换成字符串，长度是我们刚才读的 length。
                result.assign(reinterpret_cast<const char*>(data), length);
            }
            
            data += length;
            remaining -= length;
            return result;
        }
        
    // 查找索引 (静态表 + 动态表)
    bool get_indexed_field(uint64_t index, 
        std::string& name, std::string& value) {
            if (index == 0) return false;
        
            // 静态表 (1-61)
            if (index <= static_table.size() - 1) {
                name = static_table[index].first;
                value = static_table[index].second;
                return true;
            }
            
            // 动态表 (62+)
            size_t dynamic_index = index - static_table.size() + 1;
            if (dynamic_index > 0 && dynamic_index <= dynamic_table_.size()) {
                const auto& entry = dynamic_table_[dynamic_table_.size() - dynamic_index];
                name = entry.first;
                value = entry.second;
                return true;
            }
            
            return false;
        }
        
    // 添加到动态表
    void add_to_dynamic_table(const std::string& name, const std::string& value) {
        //// 计算本条目的总占用大小：名字长度 + 值长度 + 32字节固定开销
        size_t entry_size = name.size() + value.size() + 32; // RFC 7541 Section 4.1
        
        // 确保动态表大小不超过限制
        while (!dynamic_table_.empty() && 
            (dynamic_table_size_ + entry_size) > max_dynamic_table_size_) {
            const auto& oldest = dynamic_table_.back();
            size_t oldest_size = oldest.first.size() + oldest.second.size() + 32;
            dynamic_table_size_ -= oldest_size;
            dynamic_table_.pop_back();
        }
            
        if (entry_size <= max_dynamic_table_size_) {
            dynamic_table_.insert(dynamic_table_.begin(), { name, value });
            dynamic_table_size_ += entry_size;
        }
            
    }

    // HPACK 哈夫曼解码实现（RFC7541 标准）- 正确版本
    std::string huffman_decode(const uint8_t* data, size_t length) {
        std::string result;
        // 使用64位缓冲区，足够容纳最长32位编码
        uint64_t bit_buffer = 0;
        int bit_count = 0;

        for (size_t i = 0; i < length; ++i) {
            // 将新字节加入缓冲区高位（大端序）
            bit_buffer = (bit_buffer << 8) | data[i];
            bit_count += 8;

            // 尝试解码，当剩余位数足够最小编码时继续
            while (bit_count >= 5) {
                bool found = false;

                // 提取当前缓冲区高位的模式进行匹配
                // 按编码长度从短到长尝试（5到30位）
                int max_len = std::min(bit_count, 32);
                for (int len = 5; len <= max_len; ++len) {
                    // 提取高len位
                    uint32_t code = (bit_buffer >> (bit_count - len)) & ((1U << len) - 1);

                    // 在编码表中查找匹配
                    for (int c = 0; c < 256; ++c) {
                        if (huffman_codes[c].second == len && huffman_codes[c].first == code) {
                            result += static_cast<char>(c);
                            // 消费掉这len位
                            bit_count -= len;
                            // 清除已消费的位，保留剩余位在低位
                            bit_buffer &= ((1ULL << bit_count) - 1);
                            found = true;
                            break;
                        }
                    }
                    if (found) break;
                }

                if (!found) break; // 当前位不够解码，等待更多数据
            }
        }

        return result;
    }
private:
    // 动态表 (最近添加的在前面)，存储会话级自定义头部，新元素插在头部，旧元素在尾部
    std::vector<std::pair<std::string, std::string>> dynamic_table_;
    size_t dynamic_table_size_ = 0; //当前动态表总大小
    size_t max_dynamic_table_size_ = 4096; // 默认 4KB
    
};

/**
 * HPACK 编码器 (基础实现)，将原始头部编码为压缩二进制
 */
class HpackEncoder {
public:
    HpackEncoder() = default;

    // 编码单个头部字段
    std::vector<uint8_t> encode(const std::string& name, const std::string& value, bool is_sensitive = false) {
        std::vector<uint8_t> output;
        uint64_t index = 0;
        bool full_match = false;
        
        // 选择最优编码方式
        auto method = choose_encoding(name, value, index, full_match);
        
        if (full_match) {
            // 1. 完全索引匹配 (最优压缩 0x80)
            write_integer(output, index, 7, 0x80);
        } else {
            if (index != 0) {
                // 2. 名称索引匹配 (0x40: 加入动态表 | 敏感则0x10)
                uint8_t prefix = is_sensitive ? 0x10 : 0x40;
                uint8_t prefix_bits = is_sensitive ? 4 : 6;
                
                write_integer(output, index, prefix_bits, prefix);
                // 哈夫曼编码值
                write_string(output, value, true);
                
                // 非敏感头部：添加到动态表（和解码器同步）
                if (!is_sensitive && prefix == 0x40) {
                    add_to_dynamic_table(name, value);
                }
            } else {
                // 3. 纯字面量 (0x00普通 / 0x10敏感)
                uint8_t prefix = is_sensitive ? 0x10 : 0x00;
                write_integer(output, 0, 4, prefix);
                // 哈夫曼编码名称和值
                write_string(output, name, true);
                write_string(output, value, true);
            }
        }
        
        return output;
    }
    
    // 编码整个头部映射
    std::vector<uint8_t> encode(const std::unordered_map<std::string, std::string>& headers) {
        std::vector<uint8_t> output;

        for (const auto& pair : headers) {
            bool sensitive = sensitive_headers.count(pair.first) > 0;
            auto data = encode(pair.first, pair.second, sensitive);
            output.insert(output.end(), data.begin(), data.end());
        }
        return output;
    }
    
    void set_dynamic_table_size(size_t size) { max_dynamic_table_size_ = size; }
    
private:

      // 查找最佳编码方式
    enum class EncodingMethod {
        INDEXED,            // 索引表示
        LITERAL_WITH_INDEX, // 带索引名称的字面值
        LITERAL             // 完全字面值
    };

    // 智能选择编码方式（核心优化）
    EncodingMethod choose_encoding(const std::string& name, const std::string& value,
        uint64_t& out_index, bool& out_full_match) {
        
        out_full_match = false;
        out_index = 0;

        // 1. 优先查：完整头部匹配(静态表+动态表) → 索引编码
        uint64_t full_idx = find_full_match(name, value);
        if (full_idx != 0) {
            out_index = full_idx;
            out_full_match = true;
            return EncodingMethod::INDEXED;
        }

        // 2. 查：头部名称匹配 → 带索引名称编码
        uint64_t name_idx = find_name_match(name);
        if (name_idx != 0) {
            out_index = name_idx;
            return EncodingMethod::LITERAL_WITH_INDEX;
        }

        // 3. 无匹配 → 纯字面量
        return EncodingMethod::LITERAL;
    }

    // 查找完整匹配的索引(name+value)
    uint64_t find_full_match(const std::string& name, const std::string& value) {
        // 查静态表
        for (size_t i = 1; i < static_table.size(); ++i) {
            if (static_table[i].first == name && static_table[i].second == value) {
                return i;
            }
        }
        // 查动态表
        for (size_t i = 0; i < dynamic_table_.size(); ++i) {
            if (dynamic_table_[i].first == name && dynamic_table_[i].second == value) {
                return static_table.size() + i;
            }
        }
        return 0;
    }

    // 查找名称匹配的索引
    uint64_t find_name_match(const std::string& name) {
        // 查静态表
        for (size_t i = 1; i < static_table.size(); ++i) {
            if (static_table[i].first == name) {
                return i;
            }
        }
        // 查动态表
        for (size_t i = 0; i < dynamic_table_.size(); ++i) {
            if (dynamic_table_[i].first == name) {
                return static_table.size() + i;
            }
        }
        return 0; //两个都没有那就返回0,使用字面量编码
    }

    // 写入整数（和解码器完全对应）
    void write_integer(std::vector<uint8_t>& output, uint64_t value, 
        uint8_t prefix_bits, uint8_t first_byte) {
        uint8_t mask = (1 << prefix_bits) - 1;

        if (value < mask) {
            output.push_back(first_byte | static_cast<uint8_t>(value));
        } else {
            output.push_back(first_byte | mask);
            value -= mask;

            while (value >= 128) {
                output.push_back(static_cast<uint8_t>(value % 128) | 0x80);
                value /= 128;
            }
            output.push_back(static_cast<uint8_t>(value));
        }
    }

    // 写入字符串（支持哈夫曼）
    /*
        所有 HPACK 字符串（不管是明文还是哈夫曼压缩），都必须长这样：

        [ 1字节头部：标志位 + 长度 ]  +  [ 字符串内容字节 ]

    */
    void write_string(std::vector<uint8_t>& output, const std::string& str, bool huffman) {
        if (huffman) {
            auto huff_data = huffman_encode(str);
            //首先把编码长度写进去，然后在吧编码存进去
            write_integer(output, huff_data.size(), 7, 0x80);
            output.insert(output.end(), huff_data.begin(), huff_data.end());
        } else {
            write_integer(output, str.size(), 7, 0x00);
            output.insert(output.end(), str.begin(), str.end());
        }
    }

    // HPACK RFC7541 标准哈夫曼编码（完整实现）
    std::vector<uint8_t> huffman_encode(const std::string& str) {
        std::vector<uint8_t> result;
        uint64_t bit_buf = 0;
        int bit_count = 0;

        for (uint8_t c : str) {
            const auto& code = huffman_codes[c];
            uint32_t bits = code.first;
            int len = code.second;

            // 将编码加入缓冲区高位
            bit_buf = (bit_buf << len) | bits;
            bit_count += len;

            // 提取完整字节
            while (bit_count >= 8) {
                bit_count -= 8;
                result.push_back(static_cast<uint8_t>((bit_buf >> bit_count) & 0xFF));
            }
        }

        // 填充剩余位（EOS符号的一部分）
        if (bit_count > 0) {
            // 获取EOS编码的高位来填充
            uint32_t eos_code = huffman_codes[256].first;  // EOS
            int eos_len = huffman_codes[256].second;       // 32 bits

            // 取EOS的高位来填充
            int fill_bits = 8 - bit_count;
            uint32_t fill_mask = (1U << fill_bits) - 1;
            uint32_t fill = (eos_code >> (eos_len - fill_bits)) & fill_mask;

            bit_buf = (bit_buf << fill_bits) | fill;
            result.push_back(static_cast<uint8_t>(bit_buf & 0xFF));
        }

        return result;
    }

    // 动态表管理（和解码器完全一致）
    void add_to_dynamic_table(const std::string& name, const std::string& value) {
        size_t entry_size = name.size() + value.size() + 32;

        while (!dynamic_table_.empty() && 
            (dynamic_table_size_ + entry_size) > max_dynamic_table_size_) {
            const auto& oldest = dynamic_table_.back();
            size_t oldest_size = oldest.first.size() + oldest.second.size() + 32;
            dynamic_table_size_ -= oldest_size;
            dynamic_table_.pop_back();
        }

        if (entry_size <= max_dynamic_table_size_) {
            dynamic_table_.insert(dynamic_table_.begin(), { name, value });
            dynamic_table_size_ += entry_size;
        }
    }

  
    
    // 动态表（与解码器规则完全一致）
    std::vector<std::pair<std::string, std::string>> dynamic_table_;
    size_t dynamic_table_size_ = 0;
    size_t max_dynamic_table_size_ = 4096;


};

// 全局 HPACK 编解码器工厂，全局单例工厂（提供唯一的编解码器实例）
// class Hpack {
// public:
//     static HpackDecoder& get_decoder() {
//         static HpackDecoder decoder;
//         return decoder;
//     }
    
//     static HpackEncoder& get_encoder() {
//         static HpackEncoder encoder;
//         return encoder;
//     }
// };

} // namespace crow
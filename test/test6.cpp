#include "../include/App.h"
#include <iostream>
#include <unordered_set>
#include <mutex>

// 全局：保存所有在线的 WebSocket 连接
std::unordered_set<crow::ConnectionPtr> all_users;
std::mutex mtx; // 因为我们的框架是多线程的，操作全服用户列表必须加锁！

int main() {
    crow::App app(4);
    app.ssl_file("../server.crt", "../server.key");
    app.set_static_dir("/static", "../static_file");

    // 🌟 WebSocket 多人聊天室业务逻辑！
    app.ws_route("/chat")
        .on_open([](crow::ConnectionPtr conn) {
            std::lock_guard<std::mutex> lock(mtx);
            all_users.insert(conn);
            std::cout << "[System] 新用户上线！当前在线人数: " << all_users.size() << std::endl;
            
            // 给全服发个广播
            for (auto& user : all_users) {
                user->send_ws_string("系统广播: 有新同志加入了聊天室！");
            }
        })
        .on_message([](crow::ConnectionPtr conn, const std::string& msg) {
            std::lock_guard<std::mutex> lock(mtx);
            // 收到消息，遍历全服所有人，广播出去！
            for (auto& user : all_users) {
                // 不管是谁，都给他发这条消息！
                user->send_ws_string("匿名用户: " + msg);
            }
        })
        .on_close([](crow::ConnectionPtr conn) {
            std::lock_guard<std::mutex> lock(mtx);
            all_users.erase(conn); // 将断开的人移除
            std::cout << "[System] 用户下线。当前在线人数: " << all_users.size() << std::endl;
        });

    app.port(8443).run();
    return 0;
}
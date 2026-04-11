#pragma once
#include<vector>
#include"Response.h"
#include"Request.h"
#include<memory>
#include<boost/container_hash/hash.hpp>

namespace crow
{
    class Session;//前向声明
    using ConnectionPtr = std::shared_ptr<Session>;

    struct WebSocketRule {
        std::function<void(ConnectionPtr)> open_handler;
        std::function<void(ConnectionPtr, const std::string&)> message_handler;
        std::function<void(ConnectionPtr)> close_handler;

        WebSocketRule& on_open(std::function<void(ConnectionPtr)> f) { 
            open_handler = std::move(f); return *this;
        }
        WebSocketRule& on_message(std::function<void(ConnectionPtr, const std::string&)> f) {
            message_handler = std::move(f); return *this;
        }
        WebSocketRule& on_close(std::function<void(ConnectionPtr)> f) {
            close_handler = std::move(f); return *this;
        }
    };

    using HandlerFunc = std::function<void(Request&, Response&)>;

    struct TrieNode {
        std::string segment;
        bool is_dynamic = false;
        std::string dynamic_type;
        std::string dynamic_name;
        HandlerFunc handler = nullptr;
        std::vector<std::unique_ptr<TrieNode>> childern;
    };

    class Route {
    public:
        Route();

        //注册路由，添加规则
        void add_route(HttpMethod method, const std::string& path, HandlerFunc func);

        //根据路由匹配处理函数
        HandlerFunc match(Request& req);

        // WebSocket 路由接口
        WebSocketRule& ws_route(const std::string& path);
        WebSocketRule* match_ws(const std::string& path);

    private:
        std::unordered_map<HttpMethod, std::unique_ptr<TrieNode>> routes_;
        std::unordered_map<std::string, WebSocketRule> ws_routes_;

        //路由切割函数
        std::vector<std::string> split_path(const std::string& path);

        //递归参数匹配
        HandlerFunc match_one(TrieNode* cur, std::vector<std::string>& segments, int idex, Request& req);
    };
}

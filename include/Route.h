/**
 * @file Route.h
 * @brief 路由管理器
 * 
 * 该文件定义了路由系统的核心组件，包括路由树节点、路由匹配算法、
 * WebSocket 路由规则等。使用前缀树（Trie）数据结构实现高效的路由匹配。
 */

#pragma once
#include <vector>
#include "Response.h"
#include "Request.h"
#include <memory>
#include <boost/container_hash/hash.hpp>

namespace crow
{
    class Session;  // 前向声明
    using ConnectionPtr = std::shared_ptr<Session>;

    /**
     * @brief WebSocket 路由规则
     * 
     * 定义 WebSocket 连接的回调函数，包括连接建立、消息接收和连接关闭事件。
     */
    struct WebSocketRule {
        std::function<void(ConnectionPtr)> open_handler;          ///< 连接建立时的回调
        std::function<void(ConnectionPtr, const std::string&)> message_handler;  ///< 收到消息时的回调
        std::function<void(ConnectionPtr)> close_handler;         ///< 连接关闭时的回调

        /**
         * @brief 设置连接建立回调
         * @param f 回调函数
         * @return 返回自身引用，支持链式调用
         */
        WebSocketRule& on_open(std::function<void(ConnectionPtr)> f) { 
            open_handler = std::move(f); return *this;
        }

        /**
         * @brief 设置消息接收回调
         * @param f 回调函数，参数为连接指针和消息内容
         * @return 返回自身引用，支持链式调用
         */
        WebSocketRule& on_message(std::function<void(ConnectionPtr, const std::string&)> f) {
            message_handler = std::move(f); return *this;
        }

        /**
         * @brief 设置连接关闭回调
         * @param f 回调函数
         * @return 返回自身引用，支持链式调用
         */
        WebSocketRule& on_close(std::function<void(ConnectionPtr)> f) {
            close_handler = std::move(f); return *this;
        }
    };

    /**
     * @brief HTTP 请求处理器函数类型
     * 
     * 接收 Request 和 Response 对象引用，用于处理 HTTP 请求并构建响应。
     */
    using HandlerFunc = std::function<void(Request&, Response&)>;

    /**
     * @brief 路由树节点
     * 
     * 前缀树的节点结构，用于存储路由路径段和对应的处理器函数。
     */
    struct TrieNode {
        std::string segment;                          ///< 当前路径段
        bool is_dynamic = false;                      ///< 是否为动态路径段（如 <int:id>）
        std::string dynamic_type;                     ///< 动态参数类型（int/string/path）
        std::string dynamic_name;                     ///< 动态参数名称
        HandlerFunc handler = nullptr;                ///< 当前路径对应的处理器函数
        std::vector<std::unique_ptr<TrieNode>> childern;  ///< 子节点列表
    };

    /**
     * @brief 路由管理器类
     * 
     * 负责注册、管理和匹配 HTTP 路由，支持静态路由和动态路由（参数匹配）。
     */
    class Route {
    public:
        /**
         * @brief 构造函数
         * 
         * 初始化 GET、POST、HEAD 方法的路由树。
         */
        Route();

        /**
         * @brief 注册路由规则
         * 
         * 将 HTTP 方法、路径和处理器函数关联起来。
         * @param method HTTP 方法
         * @param path 路由路径（支持动态参数如 /users/<int:id>）
         * @param func 处理函数
         */
        void add_route(HttpMethod method, const std::string& path, HandlerFunc func);

        /**
         * @brief 根据请求匹配处理器函数
         * 
         * 解析请求路径，在路由树中查找对应的处理器函数。
         * @param req HTTP 请求对象
         * @return 匹配到的处理器函数，未匹配返回 nullptr
         */
        HandlerFunc match(Request& req);

        /**
         * @brief 获取 WebSocket 路由规则
         * 
         * 如果路径不存在则创建新规则，支持链式配置回调函数。
         * @param path WebSocket 路由路径
         * @return WebSocketRule 引用
         */
        WebSocketRule& ws_route(const std::string& path);

        /**
         * @brief 匹配 WebSocket 路由
         * 
         * 根据路径查找 WebSocket 路由规则。
         * @param path 请求路径
         * @return 匹配到的规则指针，未匹配返回 nullptr
         */
        WebSocketRule* match_ws(const std::string& path);

    private:
        std::unordered_map<HttpMethod, std::unique_ptr<TrieNode>> routes_;  ///< 各 HTTP 方法的路由树
        std::unordered_map<std::string, WebSocketRule> ws_routes_;          ///< WebSocket 路由映射

        /**
         * @brief 分割路径为段
         * 
         * 将路径按 '/' 分割，返回段列表。
         * @param path 完整路径
         * @return 路径段列表
         */
        std::vector<std::string> split_path(const std::string& path);

        /**
         * @brief 递归匹配路由
         * 
         * 在路由树中递归查找匹配的处理器函数。
         * @param cur 当前节点
         * @param segments 路径段列表
         * @param index 当前匹配索引
         * @param req 请求对象（用于存储路径参数）
         * @return 匹配到的处理器函数
         */
        HandlerFunc match_one(TrieNode* cur, std::vector<std::string>& segments, int index, Request& req);
    };
}
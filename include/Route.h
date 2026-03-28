#pragma once
#include<vector>
#include"Response.h"
#include"Request.h"
#include<memory>
#include<boost/container_hash/hash.hpp>

namespace crow
{
    class Session;//前向声明
    //每一个聊天室中的连接都是一个会话session，也就是说每一个连接都是session类型的
    using ConnectionPtr = std::shared_ptr<Session>; //给WebSocket起一个别名

    //定义WebSocket回调规则类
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

    //路由处理函数类型
    using HandlerFunc = std::function<void(Request&, Response&)>;


    //设计字典树来储存路由规则，从而来实现动态匹配
    struct TrieNode {
        std::string segment; //当前路径段，比如 "user" 或则 ”<int>“
        bool is_dynamic = false; //是否是动态节点
        //比如user/<int:user_id>/<string/user_name>这种情况
        std::string dynamic_type; //动态参数节点的类型
        std::string dynamic_name; //动态参数节点的名字
        HandlerFunc handler = nullptr; //在每个路由终点年，绑定一个处理函数
        std::vector<std::unique_ptr<TrieNode>> childern; //子结点
    };

    //路由处理类
    class Route {
    public:
        Route() {
            //为每一个不同的http方法各初始化一个根节点
            routes_[HttpMethod::GET] = std::make_unique<TrieNode>();
            routes_[HttpMethod::POST] = std::make_unique<TrieNode>();
            routes_[HttpMethod::HEAD] = std::make_unique<TrieNode>();
        }

        //注册路由，添加规则,例如add_route(GET, "/user/<int>/info", func)
        void add_route(HttpMethod method, const std::string& path, HandlerFunc func) {
            std::vector<std::string> segments = split_path(path);
            //取出当前方法的根节点,因为unique_ptr不能复制，所以只能在在找到个指针出来
            //在实现字典树时，根节点仅仅是在在族作为数据的入口，不存储数据，所以要开始就在其子节点数组中寻找下一个节点
            TrieNode* cur = routes_[method].get();
            //判断是当前路径所记否存在，比如 "user" 是否存在
            for (const std::string& seg : segments) {
                TrieNode* next_node = nullptr;
                //查找下个路径
                for (auto& c : cur->childern) {
                    if (c->segment == seg) {
                        next_node = c.get();
                        break;
                    }
                }
                //如果没有下一个路径就要重新添加
                if (!next_node) {
                    auto new_node = std::make_unique<TrieNode>();
                    new_node->segment = seg;
                    //这里就可以说明这个加入的路径将将即节点是动态类型的，比如<int:user_id>
                    if (seg.front() == '<' && seg.back() == '>') {
                        new_node->is_dynamic = true;//定义为动态节点
                        //去除两边的<>,得到int:user_id
                        std::string inner = seg.substr(1, seg.size() - 2);
                        //找到冒号的位置，分离类型和名称
                        std::size_t pos = inner.find(':');
                        //如果没有：的情况，默认名字就是类型
                        if (pos == std::string::npos) {
                            new_node->dynamic_type = inner;
                            new_node->dynamic_name = inner;
                        } else {
                            new_node->dynamic_type = inner.substr(0, pos);
                            new_node->dynamic_name = inner.substr(pos + 1);
                        }
                    }
                    next_node = new_node.get();
                    //移动，因为unique_ptr不能拷贝，同时使用普通指针容易内存泄漏
                    cur->childern.push_back(std::move(new_node));
                }
                cur = next_node;
            }
            //在路由最后绑定处理函数
            cur->handler = std::move(func);
        }

        //根据路由匹配处理函数，比如路由是 "/api/user/123" 同时还要判断里面的数据是不是动态路由生成的
        HandlerFunc match(Request& req) {
            //如果没有这个方法对应路由规则，直接返回nullptr
            auto it = routes_.find(req.method);
            if (it == routes_.end())return nullptr;
            //否则提取参数然后进行参数匹配
            auto segments = split_path(req.path);
            //从参数匹配
            return match_one(it->second.get(), segments, 0, req);
        }

        // 🌟 3. 在 Route 类里新增 WebSocket 的注册和匹配接口
        //这里直接，返会了ws的规则类，所以可以直接后面连续调用wa规则类里面的方法设置回调函数
        WebSocketRule& ws_route(const std::string& path) {
            return ws_routes_[path];
        }

        //根据ws的路径来匹配正确的规则类，从而调用正确的回调函数
        WebSocketRule* match_ws(const std::string& path) {
            auto it = ws_routes_.find(path);
            if (it != ws_routes_.end()) return &(it->second);
            return nullptr;
        }

    private:
        // using RouteKey = std::pair<HttpMethod, std::string>;
        // std::unordered_map<RouteKey, HandlerFunc,boost::hash<RouteKey>> routes_;
        //重构routes_，使得每个方法对应一个字典树
        std::unordered_map<HttpMethod, std::unique_ptr<TrieNode>> routes_;

        // 🌟 4. 保存 WebSocket 路由规则
        std::unordered_map<std::string, WebSocketRule> ws_routes_;

        //路由切割函数，将路由/user/<int>/info切割成为 "user" "<int>" "info"
        std::vector<std::string> split_path(const std::string& path){
            std::vector<std::string> res;
            std::istringstream iss(path);
            std::string temp;
            while (std::getline(iss, temp, '/')) {
                if (!temp.empty()) {
                    res.push_back(temp);
                }
            }
            return res;
        }

        //递归参数匹配
        HandlerFunc match_one(TrieNode* cur, std::vector<std::string>& segments, int idex, Request& req) {
            //递归结束条件，当前匹配好的url长度跟传入的长度一样，就返回匹配的处理函数
            if (idex == segments.size()) {
                return cur->handler;
            }
            //的那个前要处理的部分
            const std::string& cur_seg = segments[idex];

            for (auto& c : cur->childern) {
                bool ismatch = false;
                //首先判断是不是动态路由的情况
                if (c->is_dynamic) {
                    //全是数字的动态路由
                    if (c->dynamic_type == "int") {
                        //检查当前的url是否全部都是数字
                        if (cur_seg.find_first_not_of("0123456789") == std::string::npos) {
                            ismatch = true;
                            req.path_params[c->dynamic_name] = cur_seg;
                        }
                    } else if (c->dynamic_type == "string") {
                        ismatch = true;
                        req.path_params[c->dynamic_name] = cur_seg;
                    } else if (c->dynamic_type == "path") {
                        //增加<path:name>的贪婪匹配
                        ismatch = true;
                        std::string path_val = cur_seg;
                        //将该路径后面的所有数据进行拼接，比如GET /static/css/style.css
                        // /static路径下的所有内容都是静态文件，所以后面的节点的dynamic_type全是path类型
                        // 所以要使用统配的方法
                        for (int i = idex + 1;i < segments.size();++i) {
                            path_val += segments[i];
                        }
                        req.path_params[c->dynamic_name] = path_val;
                        if (c->handler) return c->handler;
                        else return nullptr;
                    }

                } else {
                    //不是动态路由的情况
                    if (c->segment == cur_seg) {
                        //匹配成功
                        ismatch = true;
                    }
                }

                if (ismatch) {
                    //如果能继续往下匹配的情况
                    HandlerFunc func = match_one(c.get(), segments, idex + 1, req);
                    //如果匹配的的到了就返回
                    if (func) return func;
                    //如果最后没有，那么就要将之前插入req.path_pagrams中的数据删除调
                    req.path_params.erase(c->dynamic_name);
                }
            }
            //所有的都不行
            return nullptr;

        }
    };
}
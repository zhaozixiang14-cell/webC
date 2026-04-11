#include "../include/Route.h"
#include <sstream>

namespace crow {

/**
 * @brief 构造函数，为每个 HTTP 方法初始化根节点
 */
Route::Route() {
    routes_[HttpMethod::GET] = std::make_unique<TrieNode>();
    routes_[HttpMethod::POST] = std::make_unique<TrieNode>();
    routes_[HttpMethod::HEAD] = std::make_unique<TrieNode>();
}

/**
     * @brief 注册路由，添加规则
     * 
     * 例如：add_route(HttpMethod::GET, "/user/<int>/info", func)
     * 支持动态路由参数：<int>、<string>、<path>
     * 
     * @param method HTTP 方法
     * @param path 路由路径
     * @param func 处理函数
     */
void Route::add_route(HttpMethod method, const std::string& path, HandlerFunc func) {
    std::vector<std::string> segments = split_path(path);
    TrieNode* cur = routes_[method].get();

    // 遍历路径段，构建 Trie 树
    // 如果路径段不存在，创建新节点
    for (const std::string& seg : segments) {
        TrieNode* next_node = nullptr;
        for (auto& c : cur->childern) {
            if (c->segment == seg) {
                next_node = c.get();
                break;
            }
        }
        
        if (!next_node) {
            auto new_node = std::make_unique<TrieNode>();
            new_node->segment = seg;
            
            if (seg.front() == '<' && seg.back() == '>') {
                new_node->is_dynamic = true;
                std::string inner = seg.substr(1, seg.size() - 2);
                std::size_t pos = inner.find(':');
                if (pos == std::string::npos) {
                    new_node->dynamic_type = inner;
                    new_node->dynamic_name = inner;
                } else {
                    new_node->dynamic_type = inner.substr(0, pos);
                    new_node->dynamic_name = inner.substr(pos + 1);
                }
            }
            next_node = new_node.get();
            cur->childern.push_back(std::move(new_node));
        }
        cur = next_node;
    }
    cur->handler = std::move(func);
}

/**
 * @brief 根据路由匹配处理函数
 * 
 * 例如路由是 "/api/user/123"，同时还要判断里面的数据是否是动态路由参数
 * 
 * @param req 请求对象
 * @return 匹配到的处理函数，未匹配返回 nullptr
 */
HandlerFunc Route::match(Request& req) {
    auto it = routes_.find(req.method);
    if (it == routes_.end()) return nullptr;
    
    auto segments = split_path(req.path);
    return match_one(it->second.get(), segments, 0, req);
}

/**
 * @brief 注册 WebSocket 路由规则
 * 
 * 返回 WebSocketRule 引用，可以链式调用设置回调函数
 * 
 * @param path WebSocket 路由路径
 * @return WebSocketRule 引用
 */
WebSocketRule& Route::ws_route(const std::string& path) {
    return ws_routes_[path];
}

/**
 * @brief 根据路径匹配 WebSocket 路由规则
 * 
 * @param path 请求路径
 * @return 匹配到的 WebSocketRule 指针，未匹配返回 nullptr
 */
WebSocketRule* Route::match_ws(const std::string& path) {
    auto it = ws_routes_.find(path);
    if (it != ws_routes_.end()) return &(it->second);
    return nullptr;
}

/**
 * @brief 路由路径切割函数
 * 
 * 将路由路径切割成段，例如 "/user/<int>/info" 切割为 ["user", "<int>", "info"]
 * 
 * @param path 路由路径
 * @return 路径段列表
 */
std::vector<std::string> Route::split_path(const std::string& path) {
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

/**
 * @brief 递归匹配路由（私有方法）
 * 
 * 递归遍历 Trie 树，支持三种动态路由类型：
 * - int: 匹配纯数字
 * - string: 匹配任意字符串
 * - path: 贪婪匹配，匹配剩余所有路径段
 * 
 * @param cur 当前 Trie 节点
 * @param segments 路径段列表
 * @param idex 当前匹配的索引
 * @param req 请求对象（用于存储路径参数）
 * @return 匹配到的处理函数，未匹配返回 nullptr
 */
HandlerFunc Route::match_one(TrieNode* cur, std::vector<std::string>& segments, int idex, Request& req) {
    if (idex == segments.size()) {
        return cur->handler;
    }
    
    const std::string& cur_seg = segments[idex];
    
    for (auto& c : cur->childern) {
        bool ismatch = false;
        
        if (c->is_dynamic) {
            if (c->dynamic_type == "int") {
                if (cur_seg.find_first_not_of("0123456789") == std::string::npos) {
                    ismatch = true;
                    req.path_params[c->dynamic_name] = cur_seg;
                }
            } else if (c->dynamic_type == "string") {
                ismatch = true;
                req.path_params[c->dynamic_name] = cur_seg;
            } else if (c->dynamic_type == "path") {
                ismatch = true;
                std::string path_val = cur_seg;
                for (int i = idex + 1; i < segments.size(); ++i) {
                    path_val += "/" + segments[i];
                }
                req.path_params[c->dynamic_name] = path_val;
                if (c->handler) return c->handler;
                else return nullptr;
            }
        } else {
            if (c->segment == cur_seg) {
                ismatch = true;
            }
        }
        
        if (ismatch) {
            HandlerFunc func = match_one(c.get(), segments, idex + 1, req);
            if (func)
              return func;
            //匹配不成功的话，递归删除之前添加进去的字段
            req.path_params.erase(c->dynamic_name);
        }
    }
    
    return nullptr;
}

} // namespace crow
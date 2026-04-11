#include "../include/Route.h"
#include <sstream>

namespace crow {

Route::Route() {
    routes_[HttpMethod::GET] = std::make_unique<TrieNode>();
    routes_[HttpMethod::POST] = std::make_unique<TrieNode>();
    routes_[HttpMethod::HEAD] = std::make_unique<TrieNode>();
}

void Route::add_route(HttpMethod method, const std::string& path, HandlerFunc func) {
    std::vector<std::string> segments = split_path(path);
    TrieNode* cur = routes_[method].get();
    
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

HandlerFunc Route::match(Request& req) {
    auto it = routes_.find(req.method);
    if (it == routes_.end()) return nullptr;
    
    auto segments = split_path(req.path);
    return match_one(it->second.get(), segments, 0, req);
}

WebSocketRule& Route::ws_route(const std::string& path) {
    return ws_routes_[path];
}

WebSocketRule* Route::match_ws(const std::string& path) {
    auto it = ws_routes_.find(path);
    if (it != ws_routes_.end()) return &(it->second);
    return nullptr;
}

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
                    path_val += segments[i];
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
            if (func) return func;
            req.path_params.erase(c->dynamic_name);
        }
    }
    
    return nullptr;
}

} // namespace crow
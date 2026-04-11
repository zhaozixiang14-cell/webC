#pragma once
#include <string>
#include<vector>
#include "Route.h"


//l蓝图类，用来保存那些公共前缀

namespace crow
{

    class Blueprint {

    public:
        // 初始化时指定这个蓝图的基础路由前缀，比如 "/api/user"
        Blueprint(std::string prefix) :prefix_(prefix) {}
        
        //用于存储路由记录
        struct RouteRecord {
            HttpMethod method;
            std::string path;
            HandlerFunc func;
        };

        //注册get路由
        void add_get_route(const std::string& path, HandlerFunc func) {
            routes_.push_back({ HttpMethod::GET, path, std::move(func) });
        }

        //注册POST路由
        void add_post_route(const std::string& path, HandlerFunc func) {
            routes_.push_back({ HttpMethod::POST, path, std::move(func) });
        }

        //提供外部调用数据的接口
        const std::string& get_prefix() const{
            return prefix_;
        }

        const std::vector<RouteRecord>& routes() const {
            return routes_;
        }

    private:
        std::string prefix_;
        std::vector<RouteRecord> routes_;

    };
}
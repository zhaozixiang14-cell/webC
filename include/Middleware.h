#pragma once
#include"Request.h"
#include"Response.h"

//定义中间类的所有接口，所有的中间类都需要继承实现
namespace crow
{
    class IMiddleware {
    public:
        virtual ~IMiddleware() = default;

        //在执行核心路由函数之前执行
        //返回true表示继续执行其他中间件或则核心路由函数（路由匹配之后的处理逻辑）
        //返会false则表示不通过，比如用户没有权限等等，直接返回
        virtual bool before_handle(Request& req, Response& res) {
            return true;
        }

        //执行handle处理逻辑之后的操作，用于继续修改响应或则打日志等操作
        virtual void after_handle(Request& req, Response& res) {

        }
    };

}
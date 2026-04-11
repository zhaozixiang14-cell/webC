#pragma once
#include"../Middleware.h"

namespace crow{

    //拦截器中间件
    class AuthMiddleware :public IMiddleware {

    public:
        bool before_handle(Request& req, Response& res) override {

            //我们假设网站密码是123456
            auto it = req.path_params.find("password");

            if (it != req.path_params.end() && it->second == "123456") {
                return true;

            }

            //鉴定不通过的情况

            res.status = HttpStatus::BAD_REQUEST;
            res.body = "possword error";

            std::cout << "=========[INFO] 鉴权失败==========\n";

            return false;
        }
        
    };

}
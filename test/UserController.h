#pragma once
#include "../include/Blueprint.h"
#include "../include/Request.h"
#include "../include/Response.h"
#include "../include/json.hpp"
#include <string>

/**
 * 用户管理控制器
 * 负责处理与用户相关的所有路由
 */
class UserController {
public:
    /**
     * 用户登录处理
     * POST /user/login
     */
    static void login(crow::Request& req, crow::Response& res) {
        auto json = req.get_json();
        if (!json || !json.contains("username") || !json.contains("password")) {
            res.status = crow::HttpStatus::BAD_REQUEST;
            res.headers["Content-Type"] = "application/json";
            res.write_json({
                {"code", 400},
                {"error", "Missing username or password"}
            });
            return;
        }

        if (json["username"] == "admin" &&
            json["password"] == "123456") {

            res.status = crow::HttpStatus::OK;
            res.write_json({
                {"code", 200},
                {"msg", "登录成功"},
                {"redirect_url", "/static/dashboard.html"}
            });
        } else {
            res.status = crow::HttpStatus::BAD_REQUEST;
            res.write_json({
                {"code", 400},
                {"error", "用户名或密码错误"}
            });
        }
    }

    /**
     * 获取用户信息
     * GET /user/info
     */
    static void get_info(crow::Request& req, crow::Response& res) {
        res.body = "zzx";
    }

    /**
     * 注册用户相关路由
     */
    static crow::Blueprint get_blueprint() {
        crow::Blueprint bp("/user");

        bp.add_post_route("/login", &UserController::login);
        bp.add_get_route("/info", &UserController::get_info);

        return bp;
    }
};
#include "../include/App.h"
#include "../include/Middleware/LoggerMiddleWare.h"
#include <iostream>

int main() {
    crow::App app(4);

    // 1. 挂载前端静态页面目录
    app.set_static_dir("/static", "../static_file");

    app.use_middleware<crow::LoggerMiddleware>();

    // 2. 根目录重定向到静态首页
    app.add_get_route("/",[](crow::Request& req, crow::Response& res){
        res.status = crow::HttpStatus::OK;
        res.headers["Content-Type"] = "text/html; charset=utf-8";
        // 返回一个链接，点击跳到我们刚才写的网页
        res.body = "<h1>服务器运行正常！</h1><a href='/static/index.html'>点击进入登录系统</a>";
    });

    // 🌟 3. 重头戏：处理前端发来的 JSON 登录请求
    app.add_post_route("/api/login",[](crow::Request& req, crow::Response& res) {
        
        // 解析前端发过来的 JSON
        crow::json req_data = req.get_json();
        
        // 准备一个 JSON 用来回传给前端
        crow::json res_data;

        // 检查用户名和密码
        if (req_data.contains("username") && req_data.contains("password")) {
            std::string user = req_data["username"];
            std::string pass = req_data["password"];

            if (user == "admin" && pass == "123456") {
                // 登录成功，状态码保持 200 OK
                res.status = crow::HttpStatus::OK; 
                
                res_data["code"] = 200;
                res_data["message"] = "登录成功";
                res_data["token"] = "jwt_token_xxxx_12345";
                
                // 【核心】：在 JSON 里附带要跳转的目标地址
                res_data["redirect_url"] = "/static/logo55.png"; 
            } else {
                // 密码错误
                res.status = crow::HttpStatus::BAD_REQUEST; // 400 状态码
                res_data["code"] = 400;
                res_data["error"] = "用户名或密码错误";
            }
            
        } else {
            // 格式不对
            res.status = crow::HttpStatus::BAD_REQUEST;
            res_data["code"] = 400;
            res_data["error"] = "缺少用户名或密码字段";
        }

        // 一键把处理好的 JSON 响应给浏览器！
        res.write_json(res_data);
    });

    app.port(8080).run();
    return 0;
}
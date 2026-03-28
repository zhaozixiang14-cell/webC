#include"../include/App.h"
#include"UserController.h"
#include"../include/Middleware/LoggerMiddleWare.h"


int main(){

    crow::App app;

    app.set_static_dir("/static", "../static_file");

    app.use_middleware<crow::LoggerMiddleware>();

    crow::Blueprint user_bp = user::get_user_bp();
    app.register_blueprint(user_bp);

    app.add_get_route("/", [](crow::Request& req, crow::Response& res) {
            res.status = crow::HttpStatus::OK;
            res.headers["Content-Type"] = "text/html; charset=utf-8";
            // 返回一个链接，点击跳到我们刚才写的网页
            res.body = "<h1>服务器运行正常！</h1><a href='/static/index.html'>点击进入登录系统</a>";
            }
    );

    app.port(8080).run();
}
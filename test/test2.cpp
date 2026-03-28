#include "../include/App.h"

int main() {

    crow::App app;

    //添加静态内容
    app.set_static_dir("/static", "../static_file");

    //加入个重定向，使得根目录/自动跳转到登录页面

    app.add_get_route("/", [](crow::Request& req,crow::Response& res ){
        res.status = crow::HttpStatus::OK;

        res.headers["Content-Type"] = "text/html;charset=utf-8";

        std::string s = "<h1>欢迎来到 my_crow 框架!</h1>";
        s += "<img src='/static/logo55.png' /> ";
        s += "<br> <a href = '/static/index.html' > 点击查看完整静态网页 </a>";

        res.body = s;

        }
    );

    app.port(8080).run();
}

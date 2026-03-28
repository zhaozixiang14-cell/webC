#include "../include/App.h"
#include "UserController.h"
#include "../include/Middleware/LoggerMiddleWare.h"

int main() {

    crow::App app;

    app.ssl_file("/home/zzx/ASIO/server.crt", "/home/zzx/ASIO/server.key");

    app.set_static_dir("/static", "../static_file");

    app.use_middleware<crow::LoggerMiddleware>();

    crow::Blueprint user_bp = UserController::get_blueprint();
    app.register_blueprint(user_bp);

    app.add_get_route("/", [](crow::Request& req, crow::Response& res) {
        res.status = crow::HttpStatus::OK;
        res.headers["content-type"] = "text/html; charset=utf-8";
        res.body = "<h1>服务器运行正常！</h1><a href='/static/upload.html'>点击进入登录系统</a>";
    });

    app.add_post_route("/upload", [](crow::Request& req, crow::Response& res) {
        if (req.files.find("avatar") != req.files.end()) {
            auto& file = req.files["avatar"];

            std::string path = "../user/info" + file.filename;
            if (file.save_to(path)) {
                res.status = crow::HttpStatus::OK;
                res.write_json({
                    {"code", 200}, {"msg", "文件上传成功"}, {"file_size", file.data.size()}
                });
            } else {
                res.write_json({{"code", 500}, {"msg", "服务器保存文件失败"}});
            }
        } else {
            res.status = crow::HttpStatus::BAD_REQUEST;
            res.write_json({{"code", 400}, {"msg", "没有找到上传的文件"}});
        }
    });

    app.port(8080).run();
}
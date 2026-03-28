#include "../include/App.h"
#include <string>
#include "../include/Middleware/AuthMiddleware.h"
#include "../include/Middleware/LoggerMiddleWare.h"

int main() {
    crow::App app;

    //注册中间件，最外层的先注册
    app.use_middleware<crow::LoggerMiddleware>().use_middleware<crow::AuthMiddleware>();

    //测试动态路由
    app.add_get_route("/hello",
        [](crow::Request& req, crow::Response& res) {
            
            res.body = "hellp";
            // res.headers["connection"] = "close";
            res.headers["Content-Type"] = "text/plain";
        }
    );


    app.add_get_route("/<string:password>",
        [](crow::Request& req, crow::Response& res) {
            std::ostringstream oss;
            for (const auto& [k, v] : req.query_params) {
                oss << k << ":" << v << "\n";
            }
            res.body = "hello word  alive\n" + oss.str();
            //res.headers["connection"] = "close";
            res.headers["Content-Type"] = "text/plain";
        }
    );



    app.port(8080).run();

}
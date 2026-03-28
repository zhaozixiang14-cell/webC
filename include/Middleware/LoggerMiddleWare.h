#pragma once

#include "../Middleware.h"
#include <chrono>

namespace crow
{

    class LoggerMiddleware : public IMiddleware{

    public:
        bool before_handle(Request& req, Response& res) override {
            //记录下来请求到达的时间
            req.context["start_time"] = std::chrono::high_resolution_clock::now();
            std::cout << "==================[INFO] 收到请求================ \n"<<req.to_string();;
            
            //放行
            return true;
        }


        void after_handle(Request& req, Response& res) override {
            //取出到来时间
            auto start_time = std::any_cast<std::chrono::high_resolution_clock::time_point>(req.context["start_time"]);

            auto end_time = std::chrono::high_resolution_clock::now();

            auto time = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);

            std::cout << "===============[INFO] 请求处理完毕==============\n"
                << res.to_string() << "\n耗时: " << time.count() << "微妙\n";
        }
    };

}
#pragma once
#include <vector>
#include <asio.hpp>
#include <memory>
#include <thread>
#include <atomic>
#include <algorithm>

namespace crow
{
    class workPool {
    public:
        workPool(int nums);
        
        //线程池初始化
        void init();

        //根据线程中任务数量的多少获取工作线程
        asio::io_context& get_work_thread();

        //将对应事件循环中任务减去1
        void remove_task(asio::io_context* io);

        //线程池优雅关闭
        void stop();

    private:
        //工作线程数量
        int work_thread_nums;
        //io_context线程池
        std::vector<std::unique_ptr<asio::io_context>>  io_contexts_;
        //工作线程池
        std::vector<std::thread> workthreads;
        //每个工作线程中的任务数量
        std::vector<std::unique_ptr<std::atomic<int>>> task_nums;

        //加入守卫
        using WorkGuard = asio::executor_work_guard<asio::io_context::executor_type>;
        std::vector<WorkGuard> work_guards_; // 工作守卫容器

    };
}

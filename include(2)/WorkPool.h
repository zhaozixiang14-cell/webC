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
        workPool(int nums) :work_thread_nums(nums) {
            work_guards_.reserve(nums); // 预留空间
            io_contexts_.reserve(nums);
            task_nums.reserve(nums);
            //初始化
            for (int i = 0;i < nums;++i) {
                auto io = std::make_unique<asio::io_context>();
                // 【核心修复】：为每个 io_context 绑定 work_guard
                work_guards_.emplace_back(asio::make_work_guard(*io));
                
                io_contexts_.emplace_back(std::move(io));
                task_nums.emplace_back(std::make_unique<std::atomic<int>>(0));
            }
        }
        //线程池初始化
        void init() {
            for (int i=0;i < work_thread_nums;++i) {
                workthreads.emplace_back([this, i]() {
                    //这里当io_context中没有任务会迅速返回，所以这里刚刚创建就没有了
                    io_contexts_[i]->run(); //启动每一个io_context事件循环，也就是工作线程
                    }
                );
            }
            SPDLOG_INFO("[WORKPOLL]  {}个工作线程池初始化完成",work_thread_nums);
        }

        //根据线程中任务数量的多少获取工作线程
        asio::io_context& get_work_thread() {
            int id = 0;
            int mintask = task_nums[id]->load();
            for (int i = 1;i < work_thread_nums;++i) {
                if (task_nums[i]->load() < mintask) {
                    id = i;
                    mintask = task_nums[i]->load();
                }
            }
            task_nums[id]->fetch_add(1);
            SPDLOG_INFO("[WORKPOLL]    工作线程 {} 接受任务", id);
            return *io_contexts_[id];
        }

        //将对应事件循环中任务减去1
        void remove_task(asio::io_context* io) {
            for (int i = 0;i < work_thread_nums;++i) {
                if (io_contexts_[i].get() == io) {
                    task_nums[i]->fetch_sub(1);
                    SPDLOG_INFO("[WORKPOLL]    工作线程 {} 已完成任务", i);
                    break;
                }
            }
        }

        //线程池优雅关闭
        void stop() {
            // 【核心修复】：关闭前先释放 work_guard，允许任务执行完后结束 run()
            work_guards_.clear(); 
            //关闭所有事件循环
            for (auto& io : io_contexts_) {
                io->stop();
            }
            //所有工作线程阻塞执行
            for (auto& t : workthreads) {
                if (t.joinable()) {
                    t.join();
                }
            }
            SPDLOG_INFO("[WORKPOLL]   工作线程池成功关闭");
        }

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
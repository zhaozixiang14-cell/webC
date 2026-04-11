#include "../include/WorkPool.h"
#include "../include/Logger.h"
            
namespace crow {

workPool::workPool(int nums) : work_thread_nums(nums) {
    work_guards_.reserve(nums);
    io_contexts_.reserve(nums);
    task_nums.reserve(nums);
    
    for (int i = 0; i < nums; ++i) {
        auto io = std::make_unique<asio::io_context>();
        work_guards_.emplace_back(asio::make_work_guard(*io));
        io_contexts_.emplace_back(std::move(io));
        task_nums.emplace_back(std::make_unique<std::atomic<int>>(0));
    }
}

void workPool::init() {
    for (int i = 0; i < work_thread_nums; ++i) {
        workthreads.emplace_back([this, i]() {
            io_contexts_[i]->run();
        });
    }
    SPDLOG_INFO("[WORKPOLL]  {}个工作线程池初始化完成", work_thread_nums);
}

asio::io_context& workPool::get_work_thread() {
    int id = 0;
    int mintask = task_nums[id]->load();
    for (int i = 1; i < work_thread_nums; ++i) {
        if (task_nums[i]->load() < mintask) {
            id = i;
            mintask = task_nums[i]->load();
        }
    }
    task_nums[id]->fetch_add(1);
    SPDLOG_INFO("[WORKPOLL]    工作线程 {} 接受任务", id);
    return *io_contexts_[id];
}

void workPool::remove_task(asio::io_context* io) {
    for (int i = 0; i < work_thread_nums; ++i) {
        if (io_contexts_[i].get() == io) {
            task_nums[i]->fetch_sub(1);
            SPDLOG_INFO("[WORKPOLL]    工作线程 {} 已完成任务", i);
            break;
        }
    }
}

void workPool::stop() {
    work_guards_.clear();
    for (auto& io : io_contexts_) {
        io->stop();
    }
    for (auto& t : workthreads) {
        if (t.joinable()) {
            t.join();
        }
    }
    SPDLOG_INFO("[WORKPOLL]   工作线程池成功关闭");
}

} // namespace crow
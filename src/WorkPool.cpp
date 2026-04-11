#include "../include/WorkPool.h"
#include "../include/Logger.h"
            
namespace crow {

/**
 * @brief 构造函数，初始化工作线程池
 * 
 * @param nums 工作线程数量
 */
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

/**
 * @brief 启动工作线程池
 * 
 * 为每个 io_context 创建工作线程并启动事件循环
 */
void workPool::init() {
    for (int i = 0; i < work_thread_nums; ++i) {
        workthreads.emplace_back([this, i]() {
            io_contexts_[i]->run();
        });
    }
    SPDLOG_INFO("[WORKPOLL]  {}个工作线程池初始化完成", work_thread_nums);
}

/**
 * @brief 获取任务最少的工作线程（负载均衡）
 * 
 * 使用简单的轮询策略，选择当前任务数最少的工作线程
 * 
 * @return 选中的 io_context 引用
 */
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

/**
 * @brief 任务完成后减少计数
 * 
 * 当工作线程完成一个任务时调用，减少对应线程的任务计数
 * 
 * @param io 完成任务的 io_context 指针
 */
void workPool::remove_task(asio::io_context* io) {
    for (int i = 0; i < work_thread_nums; ++i) {
        if (io_contexts_[i].get() == io) {
            task_nums[i]->fetch_sub(1);
            SPDLOG_INFO("[WORKPOLL]    工作线程 {} 已完成任务", i);
            break;
        }
    }
}

/**
 * @brief 优雅关闭工作线程池
 * 
 * 1. 释放 work_guard，允许 io_context.run() 在任务完成后退出
 * 2. 停止所有 io_context 事件循环
 * 3. 等待所有工作线程退出
 */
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
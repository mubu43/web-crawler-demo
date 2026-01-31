/**
 * @file thread_pool.cpp
 * @brief Thread pool implementation
 * 
 * This file implements the ThreadPool class which manages a fixed number
 * of worker threads that execute submitted tasks.
 * 
 * KEY IMPLEMENTATION DETAILS:
 * 
 * 1. Worker Thread Loop:
 *    Each worker runs in an infinite loop, waiting for tasks via condition
 *    variable. When a task is available, it's dequeued and executed.
 * 
 * 2. Synchronization:
 *    - queue_mutex_ protects the task queue
 *    - condition_ wakes workers when tasks are added
 *    - completion_cv_ signals when all tasks are done
 * 
 * 3. Shutdown:
 *    Setting stop_=true and notifying all workers causes them to exit
 *    their loops after completing current tasks.
 */

#include "thread_pool.hpp"
#include <iostream>

namespace crawler {

ThreadPool::ThreadPool(size_t num_threads) {
    if (num_threads == 0) {
        throw std::invalid_argument("Thread pool size must be > 0");
    }
    
    // Create worker threads
    workers_.reserve(num_threads);
    for (size_t i = 0; i < num_threads; ++i) {
        workers_.emplace_back(&ThreadPool::worker_thread, this);
    }
}

ThreadPool::~ThreadPool() {
    // Signal stop
    {
        std::unique_lock<std::mutex> lock(queue_mutex_);
        stop_ = true;
    }
    
    // Wake all workers
    condition_.notify_all();
    
    // Wait for all workers to finish
    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

void ThreadPool::execute(std::function<void()> task) {
    {
        std::unique_lock<std::mutex> lock(queue_mutex_);
        
        if (stop_) {
            throw std::runtime_error("Cannot submit to stopped thread pool");
        }
        
        tasks_.emplace(std::move(task));
    }
    
    condition_.notify_one();
}

size_t ThreadPool::pending_tasks() const {
    std::unique_lock<std::mutex> lock(queue_mutex_);
    return tasks_.size();
}

void ThreadPool::wait_all() {
    std::unique_lock<std::mutex> lock(queue_mutex_);
    completion_cv_.wait(lock, [this]() {
        return tasks_.empty() && active_tasks_ == 0;
    });
}

void ThreadPool::worker_thread() {
    while (true) {
        std::function<void()> task;
        
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            
            // Wait for a task or stop signal
            condition_.wait(lock, [this]() {
                return stop_ || !tasks_.empty();
            });
            
            // Exit if stopped and no tasks remain
            if (stop_ && tasks_.empty()) {
                return;
            }
            
            // Get next task
            task = std::move(tasks_.front());
            tasks_.pop();
            ++active_tasks_;
        }
        
        // Execute task outside the lock
        try {
            task();
        } catch (const std::exception& e) {
            std::cerr << "Task threw exception: " << e.what() << std::endl;
        } catch (...) {
            std::cerr << "Task threw unknown exception" << std::endl;
        }
        
        // Mark task as complete
        --active_tasks_;
        completion_cv_.notify_all();
    }
}

} // namespace crawler

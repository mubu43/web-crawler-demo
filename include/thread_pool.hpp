#ifndef THREAD_POOL_HPP
#define THREAD_POOL_HPP

/**
 * @file thread_pool.hpp
 * @brief Thread pool implementation for concurrent task execution
 * 
 * This module provides a generic thread pool that manages worker threads
 * and distributes tasks among them. It uses std::thread, std::mutex, and
 * std::condition_variable for synchronization.
 * 
 * DESIGN DECISIONS:
 * - Uses a task queue protected by mutex for thread-safe task submission
 * - Condition variable for efficient waiting (no busy-waiting/polling)
 * - RAII pattern ensures proper thread cleanup on destruction
 * - Supports both fire-and-forget tasks and futures for result retrieval
 */

#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <functional>
#include <future>
#include <atomic>
#include <memory>
#include <stdexcept>

namespace crawler {

/**
 * @class ThreadPool
 * @brief A fixed-size thread pool for executing tasks concurrently
 * 
 * The thread pool maintains a set of worker threads that wait for tasks
 * to be submitted. When a task is submitted, one of the waiting threads
 * picks it up and executes it. This avoids the overhead of creating
 * new threads for each task.
 * 
 * Thread Safety: All public methods are thread-safe.
 * 
 * Example usage:
 * @code
 * ThreadPool pool(4);  // Create pool with 4 threads
 * auto future = pool.submit([]() { return 42; });
 * int result = future.get();  // Blocks until task completes
 * @endcode
 */
class ThreadPool {
public:
    /**
     * @brief Construct a thread pool with the specified number of threads
     * @param num_threads Number of worker threads to create
     * @throws std::invalid_argument if num_threads is 0
     * 
     * Worker threads are created immediately and begin waiting for tasks.
     */
    explicit ThreadPool(size_t num_threads);
    
    /**
     * @brief Destructor - stops all threads gracefully
     * 
     * Sets the stop flag and wakes all waiting threads. Waits for all
     * threads to complete their current task before returning.
     */
    ~ThreadPool();
    
    // Non-copyable and non-movable
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;
    
    /**
     * @brief Submit a task for execution
     * @tparam F Callable type
     * @tparam Args Argument types
     * @param f The callable to execute
     * @param args Arguments to pass to the callable
     * @return std::future for the task's return value
     * @throws std::runtime_error if the pool is stopped
     * 
     * The task is added to the queue and will be executed by the next
     * available worker thread. The returned future can be used to wait
     * for completion and retrieve the result.
     */
    template<typename F, typename... Args>
    auto submit(F&& f, Args&&... args) 
        -> std::future<typename std::invoke_result_t<F, Args...>>;
    
    /**
     * @brief Submit a task without waiting for result
     * @param task The task to execute
     * 
     * Fire-and-forget task submission. Useful when you don't need the result.
     */
    void execute(std::function<void()> task);
    
    /**
     * @brief Get the number of worker threads
     */
    size_t size() const { return workers_.size(); }
    
    /**
     * @brief Get the number of pending tasks
     */
    size_t pending_tasks() const;
    
    /**
     * @brief Check if the pool is running
     */
    bool is_running() const { return !stop_; }
    
    /**
     * @brief Wait for all tasks to complete
     */
    void wait_all();

private:
    /**
     * @brief Worker thread function
     * 
     * Each worker runs this function in a loop, waiting for tasks
     * and executing them until the pool is stopped.
     */
    void worker_thread();
    
    std::vector<std::thread> workers_;          ///< Worker threads
    std::queue<std::function<void()>> tasks_;   ///< Task queue
    
    mutable std::mutex queue_mutex_;            ///< Protects task queue
    std::condition_variable condition_;          ///< For worker notification
    std::condition_variable completion_cv_;      ///< For wait_all()
    
    std::atomic<bool> stop_{false};             ///< Stop flag
    std::atomic<size_t> active_tasks_{0};       ///< Currently executing tasks
};

// Template implementation must be in header
template<typename F, typename... Args>
auto ThreadPool::submit(F&& f, Args&&... args) 
    -> std::future<typename std::invoke_result_t<F, Args...>> 
{
    using return_type = typename std::invoke_result_t<F, Args...>;
    
    auto task = std::make_shared<std::packaged_task<return_type()>>(
        std::bind(std::forward<F>(f), std::forward<Args>(args)...)
    );
    
    std::future<return_type> future = task->get_future();
    
    {
        std::unique_lock<std::mutex> lock(queue_mutex_);
        
        if (stop_) {
            throw std::runtime_error("Cannot submit to stopped thread pool");
        }
        
        tasks_.emplace([task]() { (*task)(); });
    }
    
    condition_.notify_one();
    return future;
}

} // namespace crawler

#endif // THREAD_POOL_HPP

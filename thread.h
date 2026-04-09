/*
  Stockfish 4PC - Thread Header
  Adapted from Stockfish to act as a clean C++17 thread pool 
  prior to the implementation of the full Search framework.
*/

#ifndef THREAD_H_INCLUDED
#define THREAD_H_INCLUDED

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "position.h"

namespace Stockfish {

// Forward declarations for future search integration
namespace Search {
    struct LimitsType;
}

class Thread {
   public:
    explicit Thread(size_t n);
    virtual ~Thread();

    void idle_loop();
    void start_searching();
    void run_custom_job(std::function<void()> f);
    void wait_for_search_finished();

    size_t id() const { return idx; }

    std::function<void()> jobFunc;

   private:
    std::mutex              mutex;
    std::condition_variable cv;
    size_t                  idx;
    bool                    exit = false, searching = true;
    std::thread             stdThread;
};

class ThreadPool {
   public:
    ThreadPool();
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&)      = delete;

    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool& operator=(ThreadPool&&)      = delete;

    // Will be fully implemented when search is added
    // void start_thinking(Position& pos, StateListPtr& states, Search::LimitsType limits);

    void   run_on_thread(size_t threadId, std::function<void()> f);
    void   wait_on_thread(size_t threadId);
    size_t num_threads() const;
    void   clear();
    void   set(size_t requested);

    Thread* main_thread() const { return threads.front().get(); }
    void    start_searching();
    void    wait_for_search_finished() const;

    std::atomic_bool stop, increaseDepth;

    auto cbegin() const noexcept { return threads.cbegin(); }
    auto begin() noexcept { return threads.begin(); }
    auto end() noexcept { return threads.end(); }
    auto cend() const noexcept { return threads.cend(); }
    auto size() const noexcept { return threads.size(); }
    auto empty() const noexcept { return threads.empty(); }

   private:
    std::vector<std::unique_ptr<Thread>> threads;
};

// Global ThreadPool instance
extern ThreadPool Threads;

}  // namespace Stockfish

#endif  // THREAD_H_INCLUDED
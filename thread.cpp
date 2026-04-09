/*
  Stockfish 4PC - Thread Implementation
*/

#include "thread.h"

#include <algorithm>
#include <cassert>

namespace Stockfish {

// Instantiate the global thread pool
ThreadPool Threads;

// Constructor launches the thread and waits until it goes to sleep
// in idle_loop(). Note that 'searching' and 'exit' are pre-set.
Thread::Thread(size_t n) : idx(n) {
    stdThread = std::thread(&Thread::idle_loop, this);
    wait_for_search_finished();
}

// Destructor wakes up the thread in idle_loop() and waits
// for its termination. Thread should be already waiting.
Thread::~Thread() {
    assert(!searching);
    exit = true;
    start_searching();
    stdThread.join();
}

// Wakes up the thread that will start the search
void Thread::start_searching() {
    std::unique_lock<std::mutex> lk(mutex);
    searching = true;
    cv.notify_one();
}

// Blocks on the condition variable until the thread has finished searching
void Thread::wait_for_search_finished() {
    std::unique_lock<std::mutex> lk(mutex);
    cv.wait(lk, [&] { return !searching; });
}

// Launching a custom function in the thread
void Thread::run_custom_job(std::function<void()> f) {
    {
        std::unique_lock<std::mutex> lk(mutex);
        cv.wait(lk, [&] { return !searching; });
        jobFunc   = std::move(f);
        searching = true;
    }
    cv.notify_one();
}

// Thread gets parked here, blocked on the condition variable
// when the thread has no work to do.
void Thread::idle_loop() {
    while (true) {
        std::unique_lock<std::mutex> lk(mutex);
        searching = false;
        cv.notify_one();  // Wake up anyone waiting for search finished
        cv.wait(lk, [&] { return searching; });

        if (exit)
            return;

        std::function<void()> job = std::move(jobFunc);
        jobFunc                   = nullptr;

        lk.unlock();

        if (job)
            job();
    }
}

ThreadPool::ThreadPool() {
    set(1); // Ensure at least the main thread is created on startup
}

ThreadPool::~ThreadPool() {
    if (threads.size() > 0) {
        main_thread()->wait_for_search_finished();
        threads.clear();
    }
}

// Creates/destroys threads to match the requested number.
void ThreadPool::set(size_t requested) {
    if (threads.size() > 0) {
        main_thread()->wait_for_search_finished();
        threads.clear();
    }

    if (requested > 0) {
        while (threads.size() < requested) {
            threads.emplace_back(std::make_unique<Thread>(threads.size()));
        }
        clear();
        main_thread()->wait_for_search_finished();
    }
}

// Resets internal states (can be expanded once search is added)
void ThreadPool::clear() {
    if (threads.empty())
        return;

    for (auto&& th : threads)
        th->wait_for_search_finished();
}

void ThreadPool::run_on_thread(size_t threadId, std::function<void()> f) {
    assert(threads.size() > threadId);
    threads[threadId]->run_custom_job(std::move(f));
}

void ThreadPool::wait_on_thread(size_t threadId) {
    assert(threads.size() > threadId);
    threads[threadId]->wait_for_search_finished();
}

size_t ThreadPool::num_threads() const { return threads.size(); }

// Start non-main threads.
void ThreadPool::start_searching() {
    for (auto&& th : threads)
        if (th != threads.front())
            th->start_searching();
}

// Wait for non-main threads
void ThreadPool::wait_for_search_finished() const {
    for (auto&& th : threads)
        if (th != threads.front())
            th->wait_for_search_finished();
}

}  // namespace Stockfish
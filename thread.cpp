#include "thread.h"

#include <algorithm>
#include <cassert>
#include <vector>

#include "movegen.h"
#include "search.h"
#include "types.h"
#include "uci.h"

namespace Stockfish {

// Constructor launches the thread and waits until it goes to sleep
// in idle_loop(). Note that 'searching' and 'exit' should be already set.
Thread::Thread(Search::SharedState&                    sharedState,
               std::unique_ptr<Search::ISearchManager> sm,
               size_t                                  n) :
    idx(n),
    stdThread(&Thread::idle_loop, this) {

    wait_for_search_finished();

    // The Official Stockfish Way:
    // We capture 'sm' by reference. Because wait_for_search_finished() is called
    // immediately after run_custom_job, we guarantee that this scope remains
    // active and 'sm' is not destroyed until the worker thread has safely moved it.
    run_custom_job([this, &sharedState, &sm, n]() {
        this->worker = std::make_unique<Search::Worker>(sharedState, std::move(sm), n);
    });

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
    assert(worker != nullptr);
    run_custom_job([this]() { worker->start_searching(); });
}

// Clears the histories for the thread worker (usually before a new game)
void Thread::clear_worker() {
    assert(worker != nullptr);
    run_custom_job([this]() { worker->clear(); });
}

// Blocks on the condition variable until the thread has finished searching
void Thread::wait_for_search_finished() {
    std::unique_lock<std::mutex> lk(mutex);
    cv.wait(lk, [&] { return !searching; });
}

// Launching a function in the thread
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

Search::SearchManager* ThreadPool::main_manager() { return main_thread()->worker->main_manager(); }

uint64_t ThreadPool::nodes_searched() const { return accumulate(&Search::Worker::nodes); }

// Creates/destroys threads to match the requested number.
// Created and launched threads will immediately go to sleep in idle_loop.
void ThreadPool::set(size_t requested, 
                     Search::SharedState& sharedState,
                     const Search::SearchManager::UpdateContext& updateContext) {

    if (threads.size() > 0) {  // destroy any existing thread(s)
        main_thread()->wait_for_search_finished();
        threads.clear();
    }

    if (requested > 0) {  // create new thread(s)
        while (threads.size() < requested) {
            const size_t threadId = threads.size();
            auto manager = threadId == 0
                               ? std::unique_ptr<Search::ISearchManager>(std::make_unique<Search::SearchManager>(updateContext))
                               : std::make_unique<Search::NullSearchManager>();

            threads.emplace_back(std::make_unique<Thread>(sharedState, std::move(manager), threadId));
        }
        clear();
        main_thread()->wait_for_search_finished();
    }
}

// Sets threadPool data to initial values
void ThreadPool::clear() {
    if (threads.size() == 0)
        return;

    for (auto&& th : threads)
        th->clear_worker();

    for (auto&& th : threads)
        th->wait_for_search_finished();

    // These two affect the time taken on the first move of a game:
    main_manager()->bestPreviousAverageScore = VALUE_INFINITE;
    main_manager()->previousTimeReduction    = 0.85;

    main_manager()->callsCnt           = 0;
    main_manager()->bestPreviousScore  = VALUE_INFINITE;
    main_manager()->originalTimeAdjust = -1;
    main_manager()->tm.clear();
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

// Wakes up main thread waiting in idle_loop() and returns immediately.
// Main thread will wake up other threads and start the search.
void ThreadPool::start_thinking(Position& pos, StateListPtr& states, Search::LimitsType limits) {
    main_thread()->wait_for_search_finished();

    main_manager()->stopOnPonderhit = stop = false;
    main_manager()->ponder                 = limits.ponderMode;

    increaseDepth = true;

    Search::RootMoves rootMoves;
    const auto        legalmoves = MoveList<LEGAL>(pos);

    for (const auto& uciMove : limits.searchmoves) {
        auto move = UCIEngine::to_move(pos, uciMove);
        if (std::find(legalmoves.begin(), legalmoves.end(), move) != legalmoves.end())
            rootMoves.emplace_back(move);
    }

    if (rootMoves.empty())
        for (const auto& m : legalmoves)
            rootMoves.emplace_back(m);

    // After ownership transfer 'states' becomes empty
    if (states.get())
        setupStates = std::move(states);

    for (auto&& th : threads) {
        th->run_custom_job([&, tptr = th.get()]() {
            tptr->worker->limits = limits;
            tptr->worker->nodes = tptr->worker->bestMoveChanges = 0;
            tptr->worker->nmpMinPly                                                = 0;
            tptr->worker->rootDepth = tptr->worker->completedDepth = 0;
            tptr->worker->rootMoves                              = rootMoves;
            tptr->worker->rootPos.set(pos.fen(), &tptr->worker->rootState);
            tptr->worker->rootState = setupStates->back();
        });
    }

    for (auto&& th : threads)
        th->wait_for_search_finished();

    main_thread()->start_searching();
}

Thread* ThreadPool::get_best_thread() const {
    Thread* bestThread = threads.front().get();
    Value   maxScore   = -VALUE_INFINITE;

    // Find the thread with the highest score
    for (auto&& th : threads) {
        if (th->worker->rootMoves[0].score > maxScore) {
            maxScore = th->worker->rootMoves[0].score;
            bestThread = th.get();
        }
    }

    return bestThread;
}

// Start non-main threads.
// Will be invoked by main thread after it has started searching.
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
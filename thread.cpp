/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Thread Implementation
*/

#include "thread.h"

#include <algorithm>
#include <cassert>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "movegen.h"
#include "search.h"
#include "types.h"
#include "uci.h"

namespace Stockfish {

namespace {

#if defined(__APPLE__) || defined(__ANDROID__)

constexpr size_t SearchThreadStackSize = 8 * 1024 * 1024;

pthread_t start_search_thread(Thread* thread) {
    pthread_attr_t attributes;
    int            error = pthread_attr_init(&attributes);

    if (error)
        throw std::system_error(error, std::generic_category(), "pthread_attr_init");

    error = pthread_attr_setstacksize(&attributes, SearchThreadStackSize);
    if (error)
    {
        pthread_attr_destroy(&attributes);
        throw std::system_error(error, std::generic_category(), "pthread_attr_setstacksize");
    }

    pthread_t handle;
    error = pthread_create(
      &handle, &attributes,
      [](void* context) -> void* {
          static_cast<Thread*>(context)->idle_loop();
          return nullptr;
      },
      thread);

    const int destroyError = pthread_attr_destroy(&attributes);
    if (error)
        throw std::system_error(error, std::generic_category(), "pthread_create");
    assert(destroyError == 0);
    (void) destroyError;

    return handle;
}

#endif

}  // namespace

// Constructor launches the thread and waits until it goes to sleep
// in idle_loop(). Note that 'searching' and 'exit' should be already set.
Thread::Thread(Search::SharedState&                    sharedState,
               std::unique_ptr<Search::ISearchManager> sm,
               size_t                                  n) :
    idx(n),
#if defined(__APPLE__) || defined(__ANDROID__)
    nativeThread(start_search_thread(this)) {
#else
    stdThread(&Thread::idle_loop, this) {
#endif

    wait_for_search_finished();

    // We capture 'sm' by reference. Because wait_for_search_finished() is called
    // immediately after run_custom_job, we guarantee that this scope remains
    // active and 'sm' is not destroyed until the worker thread has safely moved it.
    run_custom_job([this, &sharedState, &sm, n]() {
        this->worker = make_unique_large_page<Search::Worker>(sharedState, std::move(sm), n);
    });

    wait_for_search_finished();
}

// Destructor wakes up the thread in idle_loop() and waits
// for its termination. Thread should be already waiting.
Thread::~Thread() {

    assert(!searching);

    exit = true;
    start_searching();
#if defined(__APPLE__) || defined(__ANDROID__)
    const int error = pthread_join(nativeThread, nullptr);
    assert(error == 0);
    (void) error;
#else
    stdThread.join();
#endif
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
    while (true)
    {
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
void ThreadPool::set(Search::SharedState&                        sharedState,
                     const Search::SearchManager::UpdateContext& updateContext) {

    if (threads.size() > 0)  // destroy any existing thread(s)
    {
        main_thread()->wait_for_search_finished();
        threads.clear();
    }

    const size_t requested = sharedState.options["Threads"];

    if (requested > 0)  // create new thread(s)
    {
        while (threads.size() < requested)
        {
            const size_t threadId = threads.size();
            auto manager = threadId == 0
                               ? std::unique_ptr<Search::ISearchManager>(
                                     std::make_unique<Search::SearchManager>(updateContext))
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

void ThreadPool::execute_with_workers(const std::function<void(Thread&)>& worker) {
    for (auto&& th : threads)
        th->run_custom_job([worker, tptr = th.get()]() { worker(*tptr); });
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
void ThreadPool::start_thinking(const OptionsMap& options, Position& pos, StateListPtr& states, Search::LimitsType limits) {

    // Silence unused parameter warning
    (void)options;

    main_thread()->wait_for_search_finished();

    main_manager()->stopOnPonderhit = stop = false;
    main_manager()->ponder                 = limits.ponderMode;

    increaseDepth = true;

    Search::RootMoves rootMoves;
    const auto        legalmoves = MoveList<LEGAL>(pos);

    for (const auto& uciMove : limits.searchmoves)
    {
        auto move = UCIEngine::to_move(pos, uciMove);

        if (std::find(legalmoves.begin(), legalmoves.end(), move) != legalmoves.end())
            rootMoves.emplace_back(move);
    }

    if (rootMoves.empty())
        for (const auto& m : legalmoves)
            rootMoves.emplace_back(m);

    // After ownership transfer 'states' becomes empty, so if we stop the search
    // and call 'go' again without setting a new position states.get() == nullptr.
    assert(states.get() || setupStates.get());

    if (states.get())
        setupStates = std::move(states); // Ownership transfer, states is now empty

    // We use Position::set() to set root position across threads. But there are
    // some StateInfo fields (previous, pliesFromNull, capturedPiece) that cannot
    // be deduced from a fen string, so set() clears them and they are set from
    // setupStates->back() later. The rootState is per thread, earlier states are
    // shared since they are read-only.
    for (auto&& th : threads)
    {
        // Capture tptr by value to avoid data races as the loop advances
        th->run_custom_job([&, tptr = th.get()]() {
            tptr->worker->limits = limits;
            tptr->worker->nodes = tptr->worker->bestMoveChanges = 0;
            tptr->worker->nmpMinPly                             = 0;
            tptr->worker->rootDepth = tptr->worker->completedDepth = 0;
            tptr->worker->rootMoves                             = rootMoves;
            tptr->worker->rootPos.set(pos.fen(), &tptr->worker->rootState);
            tptr->worker->rootState = setupStates->back();
            tptr->worker->rootPos.set_game_ply(pos.game_ply());
        });
    }

    for (auto&& th : threads)
        th->wait_for_search_finished();

    main_thread()->start_searching();
}

Thread* ThreadPool::get_best_thread() const {

    Thread* bestThread = threads.front().get();
    Value   minScore   = VALUE_NONE;

    std::unordered_map<Move, int64_t, Move::MoveHash> votes(
      2 * std::min(size(), bestThread->worker->rootMoves.size()));

    // Find the minimum score of all threads
    for (auto&& th : threads)
        minScore = std::min(minScore, th->worker->rootMoves[0].score);

    // Vote according to score and depth, and select the best thread
    auto thread_voting_value = [minScore](Thread* th) {
        return (th->worker->rootMoves[0].score - minScore + 14) * int(th->worker->completedDepth);
    };

    for (auto&& th : threads)
        votes[th->worker->rootMoves[0].pv[0]] += thread_voting_value(th.get());

    auto has_bound = [](const Thread* th) {
        return th->worker->rootMoves[0].scoreLowerbound || th->worker->rootMoves[0].scoreUpperbound;
    };

    for (auto&& th : threads)
    {
        const auto bestThreadScore = bestThread->worker->rootMoves[0].score;
        const auto newThreadScore  = th->worker->rootMoves[0].score;

        const auto& bestThreadPV = bestThread->worker->rootMoves[0].pv;
        const auto& newThreadPV  = th->worker->rootMoves[0].pv;

        const auto bestThreadMoveVote = votes[bestThreadPV[0]];
        const auto newThreadMoveVote  = votes[newThreadPV[0]];

        // Aborted (d1) searches may lead to inexact win (or loss) scores.
        const bool bestThreadDecisive = bestThreadScore != -VALUE_INFINITE
                                     && is_decisive(bestThreadScore) && !has_bound(bestThread);
        const bool newThreadDecisive =
          newThreadScore != -VALUE_INFINITE && is_decisive(newThreadScore) && !has_bound(th.get());

        // We make sure not to pick a thread with a truncated principal variation.
        const bool betterVotingValue =
          thread_voting_value(th.get()) * int(newThreadPV.size() > 2)
          > thread_voting_value(bestThread) * int(bestThreadPV.size() > 2);

        if (bestThreadDecisive)
        {
            assert((is_win(bestThreadScore) && is_win(newThreadScore))
                   || (is_loss(bestThreadScore) && is_loss(newThreadScore)));

            // Make sure we pick the shortest mate / TB conversion.
            if (newThreadDecisive && std::abs(newThreadScore) > std::abs(bestThreadScore))
                bestThread = th.get();
        }
        else if (newThreadDecisive
                 || (!is_loss(newThreadScore)
                     && (newThreadMoveVote > bestThreadMoveVote
                         || (newThreadMoveVote == bestThreadMoveVote && betterVotingValue))))
            bestThread = th.get();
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

// Wait for all threads to finish the jobs started by execute_with_workers()
void ThreadPool::wait_for_workers_finished() const {

    for (auto&& th : threads)
        th->wait_for_search_finished();
}

}  // namespace Stockfish
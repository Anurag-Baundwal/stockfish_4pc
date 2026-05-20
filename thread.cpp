/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Copyright (C) 2004-2026 The Stockfish developers (see AUTHORS file)

  Stockfish is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  Stockfish is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "thread.h"

#include <algorithm>
#include <cassert>
#include <unordered_map>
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
        });
    }

    for (auto&& th : threads)
        th->wait_for_search_finished();

    main_thread()->start_searching();
}

// Selects the best thread using a voting mechanism derived from the Berserk engine.
// This approach evaluates thread candidates by comparing relative score margins,
// which prevents incorrect evaluations during extreme variance and forced mate scenarios.
Thread* ThreadPool::get_best_thread() const {

    Thread* bestThread = threads.front().get();
    Value   minScore   = VALUE_NONE;

    std::unordered_map<Move, int64_t, Move::MoveHash> votes(
      2 * std::min(size(), bestThread->worker->rootMoves.size()));

    // Establish a baseline by finding the minimum valid score among all active threads.
    for (auto&& th : threads)
    {
        Value score = th->worker->rootMoves[0].score;
        if (score != VALUE_NONE && score != VALUE_INFINITE && score != -VALUE_INFINITE)
        {
            if (minScore == VALUE_NONE || score < minScore)
                minScore = score;
        }
    }

    // Return immediately if all searches were aborted before completing depth 1.
    if (minScore == VALUE_NONE)
        return bestThread;

    // Calculate the weight of a thread's vote. The lowest-scoring thread receives zero weight.
    auto thread_voting_value = [minScore](Thread* th) {
        return (th->worker->rootMoves[0].score - minScore) * int(th->worker->completedDepth);
    };

    // Accumulate votes for the root moves.
    for (auto&& th : threads)
    {
        Value score = th->worker->rootMoves[0].score;
        if (score != VALUE_NONE && score != VALUE_INFINITE && score != -VALUE_INFINITE)
            votes[th->worker->rootMoves[0].pv[0]] += thread_voting_value(th.get());
    }

    // Identify the best thread by comparing scores, vote totals, and principal variation depth.
    for (auto&& th : threads)
    {
        if (th.get() == threads.front().get())
            continue;

        const auto newThreadScore = th->worker->rootMoves[0].score;

        // Ignore threads with invalid or incomplete scores.
        if (newThreadScore == VALUE_NONE || newThreadScore == VALUE_INFINITE || newThreadScore == -VALUE_INFINITE)
            continue;

        const auto bestThreadScore = bestThread->worker->rootMoves[0].score;

        // Always replace a candidate if its underlying score is invalid.
        if (bestThreadScore == VALUE_NONE || bestThreadScore == VALUE_INFINITE || bestThreadScore == -VALUE_INFINITE)
        {
            bestThread = th.get();
            continue;
        }

        const auto& bestThreadPV = bestThread->worker->rootMoves[0].pv;
        const auto& newThreadPV  = th->worker->rootMoves[0].pv;

        const auto bestThreadMoveVote = votes[bestThreadPV[0]];
        const auto newThreadMoveVote  = votes[newThreadPV[0]];

        // For decisive evaluations, strictly prefer the path that maximizes the score
        // (i.e., the shortest path to victory or the longest path to defeat).
        if (is_decisive(bestThreadScore))
        {
            if (newThreadScore > bestThreadScore)
                bestThread = th.get();
        }
        // For non-decisive evaluations, prefer moves that avoid forced losses and have
        // accumulated the highest vote weight. In case of a tie, prioritize the thread
        // with the deeper principal variation to avoid truncated PVs.
        else if (!is_loss(newThreadScore) &&
                 (newThreadMoveVote > bestThreadMoveVote ||
                  (newThreadMoveVote == bestThreadMoveVote &&
                   (thread_voting_value(th.get()) * int(newThreadPV.size() > 2)) >
                   (thread_voting_value(bestThread) * int(bestThreadPV.size() > 2)))))
        {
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
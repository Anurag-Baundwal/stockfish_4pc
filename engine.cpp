/*
  Stockfish 4PC - Engine Implementation
*/

#include "engine.h"

#include <iostream>

#include "perft.h"
#include "uci.h"

namespace Stockfish {

constexpr auto StartFEN =
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-"
    "x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/"
    "x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/"
    "x,x,x,8,x,x,x/"
    "bR,bP,10,gP,gR/"
    "bN,bP,10,gP,gN/"
    "bB,bP,10,gP,gB/"
    "bQ,bP,10,gP,gK/"
    "bK,bP,10,gP,gQ/"
    "bB,bP,10,gP,gB/"
    "bN,bP,10,gP,gN/"
    "bR,bP,10,gP,gR/"
    "x,x,x,8,x,x,x/"
    "x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/"
    "x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x";

constexpr int MaxHashMB  = 33554432;
constexpr int MaxThreads = 1024;

Engine::Engine() :
    states(new std::deque<StateInfo>(1)) {

    pos.set(StartFEN, &states->back());

    // Initialize dummy callbacks to prevent null crashes before UCI maps them
    updateContext.onUpdateNoMoves = [](const Search::InfoShort&){};
    updateContext.onUpdateFull    = [](const Search::InfoFull&){};
    updateContext.onIter          = [](const Search::InfoIteration&){};
    updateContext.onBestmove      = [](std::string_view, std::string_view){};

    // Register Options & Callbacks
    options.add("Threads", Option(1, 1, MaxThreads, [this](const Option&) {
        resize_threads();
        size_t n = threads.num_threads();
        return std::make_optional<std::string>("Using " + std::to_string(n) + (n == 1 ? " thread" : " threads"));
    }));

    options.add("Hash", Option(16, 1, MaxHashMB, [this](const Option& o) {
        set_tt_size(o);
        int mb = o; // Triggers the implicit cast to int
        return std::make_optional<std::string>("Using " + std::to_string(mb) + " MB for hash table");
    }));

    options.add("Clear Hash", Option([this](const Option&) {
        search_clear();
        return std::make_optional<std::string>("Transposition table cleared");
    }));

    options.add("Ponder", Option(false));

    options.add("MultiPV", Option(1, 1, MAX_MOVES));

    options.add("Move Overhead", Option(10, 0, 5000));

    options.add("nodestime", Option(0, 0, 10000));

    size_t numThreads = options["Threads"];
    size_t numBuckets = (numThreads + 7) / 8;
    for (size_t i = 0; i < numBuckets; ++i) {
        sharedHistories.push_back(std::make_unique<SharedHistories>());
    }

    // Initialize the ThreadPool with initial option values
    Search::SharedState sharedState(options, threads, tt, sharedHistories);
    threads.set(sharedState, updateContext);

    set_tt_size(options["Hash"]);
}

Engine::~Engine() {
    wait_for_search_finished();
}

std::uint64_t Engine::perft(int depth) {
    return Benchmark::perft<true>(pos, depth);
}

void Engine::go(Search::LimitsType& limits) {
    threads.stop = true;
    wait_for_search_finished();
    threads.start_thinking(options, pos, states, limits);
}

void Engine::stop() {
    threads.stop = true;
}

void Engine::wait_for_search_finished() {
    if (threads.num_threads() > 0)
        threads.main_thread()->wait_for_search_finished();
}

void Engine::set_position(const std::string& fen, const std::vector<std::string>& moves) {
    wait_for_search_finished(); // Must not modify state while searching
    
    // Drop the old state and create a new one
    states = StateListPtr(new std::deque<StateInfo>(1));

    pos.set(fen, &states->back());

    for (const auto& moveStr : moves) {
        Move m = UCIEngine::to_move(pos, moveStr);

        if (m == Move::none()) {
            std::cout << "info string Illegal move ignored: '"
                      << moveStr << "'\n";
            break;
        }

        states->emplace_back();
        pos.do_move(m, states->back());
    }
}

// modifiers

void Engine::resize_threads() {
    wait_for_search_finished();
    
    size_t numThreads = options["Threads"];
    size_t numBuckets = (numThreads + 7) / 8; // 1 bucket per 8 threads
    sharedHistories.clear();
    for (size_t i = 0; i < numBuckets; ++i) {
        sharedHistories.push_back(std::make_unique<SharedHistories>());
    }

    Search::SharedState sharedState(options, threads, tt, sharedHistories);
    threads.set(sharedState, updateContext);
    
    // Re-clear TT with new thread count to optimize parallel memory alignment
    set_tt_size(options["Hash"]); 
}

void Engine::set_tt_size(size_t mb) {
    wait_for_search_finished();
    tt.resize(mb, threads); // Parallel Memory Clearing
}

void Engine::search_clear() {
    wait_for_search_finished();
    tt.clear(threads);
    threads.clear();
}

// Callbacks

void Engine::set_on_update_no_moves(std::function<void(const Search::InfoShort&)>&& f) { 
    updateContext.onUpdateNoMoves = std::move(f); 
}
void Engine::set_on_update_full(std::function<void(const Search::InfoFull&)>&& f) { 
    updateContext.onUpdateFull = std::move(f); 
}
void Engine::set_on_iter(std::function<void(const Search::InfoIteration&)>&& f) { 
    updateContext.onIter = std::move(f); 
}
void Engine::set_on_bestmove(std::function<void(std::string_view, std::string_view)>&& f) { 
    updateContext.onBestmove = std::move(f); 
}

} // namespace Stockfish
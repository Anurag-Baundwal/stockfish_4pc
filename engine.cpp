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

Engine::Engine() :
    states(new std::deque<StateInfo>(1)) {

    pos.set(StartFEN, &states->back());

    // Initialize dummy callbacks to prevent null crashes before UCI maps them
    updateContext.onUpdateNoMoves = [](const Search::InfoShort&){};
    updateContext.onUpdateFull    = [](const Search::InfoFull&){};
    updateContext.onIter          = [](const Search::InfoIteration&){};
    updateContext.onBestmove      = [](std::string_view, std::string_view){};

    // Initialize the ThreadPool with 1 thread by default
    Search::SharedState sharedState(threads, tt);
    threads.set(1, sharedState, updateContext);

    set_tt_size(hashSizeMB);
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
    threads.start_thinking(pos, states, limits);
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
            std::cerr << "info string Illegal/unknown move ignored: '"
                      << moveStr << "'\n";
            break;
        }

        states->emplace_back();
        pos.do_move(m, states->back());
    }
}

// modifiers

void Engine::set_threads(size_t num) {
    wait_for_search_finished();
    Search::SharedState sharedState(threads, tt);
    threads.set(num, sharedState, updateContext);
    
    // Re-clear TT with new thread count to optimize parallel memory alignment
    set_tt_size(hashSizeMB); 
}

void Engine::set_tt_size(size_t mb) {
    wait_for_search_finished();
    hashSizeMB = mb;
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
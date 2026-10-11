/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Engine Implementation
*/

#include "engine.h"

#include <iostream>
#include <thread>

#include "evaluate.h"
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
        return thread_allocation_information_as_string();
    }));

    options.add("Hash", Option(16, 1, MaxHashMB, [this](const Option& o) {
        set_tt_size(o);
        int mb = o; // Triggers the implicit cast to int
        return "Using " + std::to_string(mb) + " MB for hash table";
    }));

    options.add("Clear Hash", Option([this](const Option&) {
        search_clear();
        return std::string("Transposition table cleared");
    }));

    options.add("Ponder", Option(false));

    options.add("MultiPV", Option(1, 1, MAX_MOVES));

    options.add("Move Overhead", Option(10, 0, 5000));

    options.add("nodestime", Option(0, 0, 10000));

    // Initialize the ThreadPool with initial option values
    Search::SharedState sharedState(options, threads, tt, sharedHistory);
    threads.set(sharedState, updateContext);

    set_tt_size(options["Hash"]);
}

std::uint64_t Engine::perft(int depth) {
    return Benchmark::perft<true>(pos, depth);
}

void Engine::go(Search::LimitsType& limits) {
    threads.start_thinking(options, pos, states, limits);
}

void Engine::stop() {
    threads.stop = true;
}

void Engine::wait_for_search_finished() { 
    threads.main_thread()->wait_for_search_finished(); 
}

void Engine::set_position(const std::string& fen, const std::vector<std::string>& moves) {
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
    threads.wait_for_search_finished();
    Search::SharedState sharedState(options, threads, tt, sharedHistory);
    threads.set(sharedState, updateContext);
    
    // Re-clear TT with new thread count to optimize parallel memory alignment
    set_tt_size(options["Hash"]); 
}

void Engine::set_tt_size(size_t mb) {
    wait_for_search_finished();
    tt.resize(mb, threads); // Parallel Memory Clearing
}

void Engine::set_ponderhit(bool b) { threads.main_manager()->ponder = b; }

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

// utility functions

void Engine::trace_eval() const {
    StateListPtr trace_states(new std::deque<StateInfo>(1));
    Position     p;
    p.set(pos.fen(), &trace_states->back());
    
    sync_cout << "\n" << Eval::trace(p) << sync_endl;
}

const OptionsMap& Engine::get_options() const { return options; }
OptionsMap&       Engine::get_options()       { return options; }

std::string Engine::available_processors_information_as_string() const {
    unsigned int hw = std::thread::hardware_concurrency();
    std::string availProcs = (hw == 0) ? "unknown" : (hw == 1 ? "0" : "0-" + std::to_string(hw - 1));
    return "Available processors: " + availProcs;
}

std::string Engine::thread_allocation_information_as_string() const {
    size_t threadsSize = threads.num_threads();
    return "Using " + std::to_string(threadsSize) + (threadsSize == 1 ? " thread" : " threads");
}

} // namespace Stockfish
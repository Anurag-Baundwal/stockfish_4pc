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
    tt.resize(16);
}

std::uint64_t Engine::perft(int depth) {
    return Benchmark::perft<true>(pos, depth);
}

void Engine::set_position(const std::string& fen, const std::vector<std::string>& moves) {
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

void Engine::set_tt_size(size_t mb) {
    // Note: In multi-threaded Stockfish, we wait for search to finish here.
    tt.resize(mb);
}

void Engine::search_clear() {
    tt.clear();
}

} // namespace Stockfish
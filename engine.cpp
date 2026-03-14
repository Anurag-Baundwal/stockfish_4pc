/*
  Stockfish 4PC - Engine Implementation
*/

#include "engine.h"

#include <iostream>

#include "perft.h"
#include "uci.h"

namespace Stockfish {

constexpr auto Start4PCFEN =
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','','','')}-"
    "3,yR,yN,yB,yK,yQ,yB,yN,yR,3/"
    "3,yP,yP,yP,yP,yP,yP,yP,yP,3/"
    "14/"
    "bR,bP,10,gP,gR/"
    "bN,bP,10,gP,gN/"
    "bB,bP,10,gP,gB/"
    "bK,bP,10,gP,gQ/"
    "bQ,bP,10,gP,gK/"
    "bB,bP,10,gP,gB/"
    "bN,bP,10,gP,gN/"
    "bR,bP,10,gP,gR/"
    "14/"
    "3,rP,rP,rP,rP,rP,rP,rP,rP,3/"
    "3,rR,rN,rB,rQ,rK,rB,rN,rR,3";

Engine::Engine() : states(std::make_unique<std::deque<StateInfo>>()) {
    states->emplace_back();
    pos.set(Start4PCFEN, &states->back());
}

void Engine::set_position(const std::string& fen, const std::vector<std::string>& moves) {
    // Drop the old state and create a new one
    states = std::make_unique<std::deque<StateInfo>>();
    states->emplace_back();

    pos.set(fen, &states->back());

    for (const std::string& moveStr : moves) {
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

uint64_t Engine::perft(int depth) {
    return Benchmark::perft<true>(pos, depth);
}

} // namespace Stockfish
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

#include "uci.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "misc.h"
#include "movegen.h"
#include "types.h"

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

UCIEngine::UCIEngine(int argc, char* argv[]) : argc(argc), argv(argv) {
    // Bind UCI Output Callbacks
    engine.set_on_update_no_moves([](const Search::InfoShort& info) {
        // sync_cout << "info depth " << info.depth << sync_endl;
    });

    engine.set_on_update_full([](const Search::InfoFull& info) {
        // ... (Reserved for when Search is implemented)
    });

    engine.set_on_iter([](const Search::InfoIteration& info) {
        // ... (Reserved for when Search is implemented)
    });

    engine.set_on_bestmove([](std::string_view bestmove, std::string_view ponder) {
        sync_cout << "bestmove " << bestmove;
        if (!ponder.empty()) sync_cout << " ponder " << ponder;
        sync_cout << sync_endl;
    });
}

std::string UCIEngine::move(Move m) {
    if (m == Move::none()) return "(none)";
    if (m == Move::null()) return "0000";

    std::ostringstream ss;
    ss << m.from_sq() << m.to_sq();

    if (m.type_of() == PROMOTION)
        ss << " pnbrqk"[m.promotion_type()];

    return ss.str();
}

Move UCIEngine::to_move(const Position& pos, const std::string& str) {
    for (const auto& m : MoveList<LEGAL>(pos))
        if (str == move(m))
            return m;
    return Move::none();
}

void UCIEngine::position(std::istringstream& is) {
    std::string token, fen;

    is >> token;

    if (token == "startpos")
    {
        fen   = StartFEN;
        is >> token;
    }
    else if (token == "fen")
        while (is >> token && token != "moves")
            fen += token + " ";
    else
        return;

    std::vector<std::string> moves;
    while (is >> token)
        moves.push_back(token);

    engine.set_position(fen, moves);
}

void UCIEngine::go(std::istringstream& is) {
    std::string token;
    is >> token;

    if (token == "perft") {
        int depth = 1;
        is >> depth;

        auto start  = std::chrono::steady_clock::now();
        uint64_t nodes = engine.perft(depth);
        auto end    = std::chrono::steady_clock::now();

        std::chrono::duration<double> diff = end - start;
        double   seconds = diff.count();
        uint64_t nps     = (seconds > 0) ? static_cast<uint64_t>(nodes / seconds) : 0;

        sync_cout << "\nNodes searched: "         << nodes
                  << "\nTime taken: "             << seconds << "s"
                  << "\nNodes per second (NPS): " << nps
                  << sync_endl;
    }
    else {
        // Just trigger the newly integrated thread-pool searching logic.
        // We will do proper UCI limits parsing in the future.
        Search::LimitsType limits;
        limits.startTime = now(); // Mark search start point
        engine.go(limits);
    }
}

void UCIEngine::setoption(std::istringstream& is) {
    std::string token, name, value;

    is >> std::skipws >> token; 

    while (is >> token && token != "value") {
        name += (name.empty() ? "" : " ") + token;
    }

    while (is >> token) {
        value += (value.empty() ? "" : " ") + token;
    }

    if (name == "Hash") {
        try {
            int mb = std::stoi(value);
            mb = std::max(1, mb);
            engine.set_tt_size(mb);
        } catch (...) {}
    }
    else if (name == "Threads") {
        try {
            int threads = std::stoi(value);
            threads = std::max(1, threads);
            engine.set_threads(threads);
        } catch (...) {}
    }
    else if (name == "Clear Hash") {
        engine.search_clear();
    }
}

void UCIEngine::loop() {
    std::string cmd, token;

    for (int i = 1; i < argc; ++i)
        cmd += std::string(argv[i]) + " ";

    do {
        if (argc == 1 && !std::getline(std::cin, cmd))
            cmd = "quit";

        std::istringstream is(cmd);
        token.clear();
        is >> std::skipws >> token;

        if      (token == "quit" || token == "stop") { 
            engine.stop(); 
            if (token == "quit") break; 
        }
        else if (token == "uci") { 
            sync_cout << "id name Stockfish 4PC\n"
                      << "option name Hash type spin default 16 min 1 max 33554432\n"
                      << "option name Threads type spin default 1 min 1 max 1024\n"
                      << "option name Clear Hash type button\n"
                      << "uciok" << sync_endl; 
        }
        else if (token == "setoption")  { setoption(is); }
        else if (token == "isready")    { sync_cout << "readyok" << sync_endl; }
        else if (token == "ucinewgame") { engine.search_clear(); }
        else if (token == "position")   { position(is); }
        else if (token == "go")         { go(is); }
        else if (token == "d")          { sync_cout << engine.position() << sync_endl; }
        else if (!token.empty() && token[0] != '#')
            sync_cout << "Unknown command: '" << cmd << "'" << sync_endl;

    } while (token != "quit" && argc == 1); 
}

} // namespace Stockfish
/*
  Stockfish 4PC - UCI Implementation
*/

#include "uci.h"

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

UCIEngine::UCIEngine(int argc, char* argv[]) : argc(argc), argv(argv) {}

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
        is >> token;  // Consume the "moves" token, if any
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
        sync_cout << "info string 'go " << token << "' not yet implemented" << sync_endl;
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

        if      (token == "quit" || token == "stop") { break; }
        else if (token == "uci")      { sync_cout << "id name Stockfish 4PC\nuciok" << sync_endl; }
        else if (token == "isready")  { sync_cout << "readyok" << sync_endl; }
        else if (token == "position") { position(is); }
        else if (token == "go")       { go(is); }
        else if (token == "d")        { sync_cout << engine.position() << sync_endl; }
        else if (!token.empty() && token[0] != '#')
            sync_cout << "Unknown command: '" << cmd << "'" << sync_endl;

    } while (token != "quit" && argc == 1); // The command-line arguments are one-shot
}

} // namespace Stockfish
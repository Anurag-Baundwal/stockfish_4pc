/*
  Stockfish 4PC - UCI Implementation
*/

#include "uci.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "misc.h"
#include "movegen.h"
#include "position.h"
#include "types.h"
#include "ucioption.h"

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
    // Bind UCI Option Output Callback
    engine.get_options().add_info_listener([](const std::optional<std::string>& str) {
        if (str.has_value())
        {
            std::istringstream ss(*str);
            std::string        line;
            while (std::getline(ss, line))
            {
                if (!line.empty())
                    sync_cout << "info string " << line << sync_endl;
            }
        }
    });

    // Bind UCI Output Callbacks
    engine.set_on_update_no_moves([](const Search::InfoShort& info) {
        sync_cout << "info depth " << info.depth 
                  << " score " << format_score(mg_value(info.score)) << sync_endl;
    });

    engine.set_on_update_full([](const Search::InfoFull& info) {
        sync_cout << "info depth " << info.depth
                  << " seldepth " << info.selDepth
                  << " multipv " << info.multiPV
                  << " score " << format_score(mg_value(info.score))
                  << " nodes " << info.nodes
                  << " nps " << info.nps
                  << " hashfull " << info.hashfull
                  << " time " << info.timeMs
                  << " pv " << info.pv << sync_endl;
    });

    engine.set_on_iter([](const Search::InfoIteration& info) {
        sync_cout << "info depth " << info.depth 
                  << " currmove " << info.currmove 
                  << " currmovenumber " << info.currmovenumber << sync_endl;
    });

    engine.set_on_bestmove([](std::string_view bestmove, std::string_view ponder) {
        sync_cout << "bestmove " << bestmove;
        if (!ponder.empty())
            std::cout << " ponder " << ponder;
        std::cout << sync_endl;
    });
}

std::string UCIEngine::format_score(Value v) {
    std::stringstream ss;
    if (std::abs(v) >= VALUE_MATE_IN_MAX_PLY)
    {
        // Distance to mate calculation
        int mate_dist = (v > 0 ? VALUE_MATE - v + 1 : -VALUE_MATE - v) / 2;
        ss << "mate " << mate_dist;
    }
    else
    {
        // Convert internal value to standard centipawns (1 Pawn = PawnValueMg)
        ss << "cp " << (v * 100 / PawnValueMg);
    }
    return ss.str();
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
    const std::string fullCommand = is.str();

    std::string token, fen;

    is >> token;

    if (token == "startpos")
    {
        fen = StartFEN;
        is >> token;
    }
    else if (token == "fen")
    {
        while (is >> token && token != "moves")
            fen += token + " ";
    }
    else
        return;

    std::vector<std::string> moves;
    while (is >> token)
        moves.push_back(token);

    auto err = engine.set_position(fen, moves);
    if (err.has_value())
    {
        terminate_on_critical_error(fullCommand, err->what());
    }
}

Search::LimitsType UCIEngine::parse_limits(std::istringstream& is) {
    Search::LimitsType limits;
    std::string        token;
    
    limits.startTime = now(); // Mark search start point

    while (is >> token)
    {
        if (token == "searchmoves")
        {
            while (is >> token)
                limits.searchmoves.push_back(token);
        }
        else if (token == "wtime" || token == "rtime")
            is >> limits.time[RED];
        else if (token == "btime")
            is >> limits.time[BLUE];
        else if (token == "ytime")
            is >> limits.time[YELLOW];
        else if (token == "gtime")
            is >> limits.time[GREEN];
        else if (token == "winc" || token == "rinc")
            is >> limits.inc[RED];
        else if (token == "binc")
            is >> limits.inc[BLUE];
        else if (token == "yinc")
            is >> limits.inc[YELLOW];
        else if (token == "ginc")
            is >> limits.inc[GREEN];
        else if (token == "movestogo")
            is >> limits.movestogo;
        else if (token == "depth")
            is >> limits.depth;
        else if (token == "nodes")
            is >> limits.nodes;
        else if (token == "movetime")
            is >> limits.movetime;
        else if (token == "mate")
            is >> limits.mate;
        else if (token == "perft")
            is >> limits.perft;
        else if (token == "infinite")
            limits.infinite = 1;
        else if (token == "ponder")
            limits.ponderMode = true;
    }

    return limits;
}

void UCIEngine::go(std::istringstream& is) {
    
    Search::LimitsType limits = parse_limits(is);

    if (limits.perft)
        perft(limits);
    else
        engine.go(limits);
}

std::uint64_t UCIEngine::perft(const Search::LimitsType& limits) {

    auto start = std::chrono::steady_clock::now();
    uint64_t nodes = engine.perft(limits.perft);
    auto end = std::chrono::steady_clock::now();

    std::chrono::duration<double> diff = end - start;
    double   seconds = diff.count();
    uint64_t nps     = (seconds > 0) ? static_cast<uint64_t>(nodes / seconds) : 0;

    sync_cout << "\nNodes searched: "         << nodes
              << "\nTime taken: "             << seconds << "s"
              << "\nNodes per second (NPS): " << nps
              << sync_endl;

    return nodes;
}

void UCIEngine::setoption(std::istringstream& is) {
    engine.wait_for_search_finished();
    engine.get_options().setoption(is);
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

        if (token == "quit" || token == "stop")
        {
            engine.stop(); 
            if (token == "quit")
                break; 
        }
        else if (token == "uci")
        { 
            sync_cout << "id name Stockfish 4PC\n"
                      << engine.get_options()
                      << "uciok" << sync_endl; 
        }
        else if (token == "setoption")
            setoption(is);
        else if (token == "isready")
            sync_cout << "readyok" << sync_endl;
        else if (token == "ucinewgame")
            engine.search_clear();
        else if (token == "position")
            position(is);
        else if (token == "go")
            go(is);
        else if (token == "d")
            sync_cout << engine.position() << sync_endl;
        else if (!token.empty() && token[0] != '#')
            sync_cout << "Unknown command: '" << cmd << "'" << sync_endl;

    } while (token != "quit" && argc == 1); 
}

void UCIEngine::terminate_on_critical_error(const std::string& fullCommand,
                                            const std::string& message) {
    sync_cout << "info string CRITICAL ERROR: Command `" << fullCommand
              << "` failed. Reason: " << message << '\n'
              << sync_endl;
    std::exit(1);
}

} // namespace Stockfish
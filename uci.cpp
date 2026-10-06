/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  UCI Implementation
*/

#include "uci.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "benchmark.h"
#include "misc.h"
#include "movegen.h"
#include "position.h"
#include "types.h"
#include "ucioption.h"

#include "tools/training_data_generator.h"

namespace Stockfish {

constexpr auto BenchmarkCommand = "speedtest";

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

void UCIEngine::print_info_string(std::string_view str) {
    std::istringstream ss{std::string(str)};
    std::string        line;

    sync_cout_start();
    while (std::getline(ss, line))
    {
        if (!line.empty())
        {
            std::cout << "info string " << line << '\n';
        }
    }
    sync_cout_end();
}

UCIEngine::UCIEngine(int argc, char* argv[]) :
    engine(argc > 0 && argv[0] ? argv[0] : ""),
    argc(argc),
    argv(argv) {
    // Bind UCI Option Output Callback
    engine.get_options().add_info_listener([](const std::optional<std::string>& str) {
        if (str.has_value())
            print_info_string(*str);
    });

    init_search_update_listeners();
}

void UCIEngine::init_search_update_listeners() {
    engine.set_on_update_no_moves([](const auto& info) { on_update_no_moves(info); });
    engine.set_on_update_full([this](const auto& info) { on_update_full(info); });
    engine.set_on_iter([](const auto& info) { on_iter(info); });
    engine.set_on_bestmove([](const auto& bestmove, const auto& ponder) { on_bestmove(bestmove, ponder); });
    engine.set_on_verify_network([](const auto& str) { print_info_string(str); });
}

void UCIEngine::on_update_no_moves(const Search::InfoShort& info) {
    sync_cout << "info depth " << info.depth 
              << " score " << format_score(mg_value(info.score)) << sync_endl;
}

void UCIEngine::on_update_full(const Search::InfoFull& info) {
    std::stringstream ss;
    ss << "info depth " << info.depth
       << " seldepth " << info.selDepth
       << " multipv " << info.multiPV
       << " score " << format_score(mg_value(info.score));
    if (!info.bound.empty())
        ss << " " << info.bound;
    ss << " nodes " << info.nodes
       << " nps " << info.nps
       << " hashfull " << info.hashfull
       << " tbhits 0"
       << " time " << info.timeMs
       << " pv " << info.pv;
    
    sync_cout << ss.str() << sync_endl;
}

void UCIEngine::on_iter(const Search::InfoIteration& info) {
    std::stringstream ss;
    ss << "info depth " << info.depth 
       << " currmove " << info.currmove 
       << " currmovenumber " << info.currmovenumber;
    
    sync_cout << ss.str() << sync_endl;
}

void UCIEngine::on_bestmove(std::string_view bestmove, std::string_view ponder) {
    sync_cout << "bestmove " << bestmove;
    if (!ponder.empty())
        std::cout << " ponder " << ponder;
    std::cout << sync_endl;
}

std::string UCIEngine::format_score(Value v) {
    std::stringstream ss;
    if (std::abs(v) >= VALUE_MATE_IN_MAX_PLY)
    {
        // Convert plies to moves, rounding up for a winning mate score.
        int mate_dist = (v > 0 ? VALUE_MATE - v : -VALUE_MATE - v);
        mate_dist = (mate_dist > 0 ? mate_dist + 1 : mate_dist) / 2;
        ss << "mate " << mate_dist;
    }
    else
    {
        // Output raw internal score directly as centipawns
        ss << "cp " << int(v);
    }
    return ss.str();
}

std::string UCIEngine::move(Move m) {
    if (m == Move::none()) return "(none)";
    if (m == Move::null()) return "0000";

    std::ostringstream ss;
    ss << m.from_sq() << m.to_sq();

    if (m.is_promotion())
        ss << " pnbrqk"[m.promotion_type()];

    return ss.str();
}

std::string UCIEngine::move_to_lan(const Position& pos, Move m) {
    if (m == Move::none()) return "(none)";
    if (m == Move::null()) return "0000";

    Square from = m.from_sq();
    Square to   = m.to_sq();
    Color  us   = pos.side_to_move();

    if (m.type_of() == CASTLING) {
        Square r1, r2;
        if (us == RED) {
            r1 = make_square(FILE_D, RANK_1);
            r2 = make_square(FILE_K, RANK_1);
        } else if (us == BLUE) {
            r1 = make_square(FILE_A, RANK_4);
            r2 = make_square(FILE_A, RANK_11);
        } else if (us == YELLOW) {
            r1 = make_square(FILE_D, RANK_14);
            r2 = make_square(FILE_K, RANK_14);
        } else { // GREEN
            r1 = make_square(FILE_N, RANK_4);
            r2 = make_square(FILE_N, RANK_11);
        }

        auto dist_sq = [](Square a, Square b) {
            return std::max(std::abs(file_of(a) - file_of(b)), std::abs(rank_of(a) - rank_of(b)));
        };

        // In 4PC across all setups (Modern, Classic, BY, etc.), the Kingside rook
        // is always at distance 3 from the King's starting square, and Queenside rook is at distance 4.
        Square ks_rook = (dist_sq(from, r1) == 3) ? r1 : r2;

        bool is_ks = dist_sq(to, ks_rook) < dist_sq(from, ks_rook);
        return is_ks ? "O-O" : "O-O-O";
    }

    std::string lan;
    Piece pc = pos.piece_on(from);
    PieceType pt = type_of(pc);
    constexpr const char pieceChars[] = {' ', ' ', 'N', 'B', 'R', 'Q', 'K'};

    if (pt != PAWN && pt <= KING) {
        lan += pieceChars[pt];
    }

    lan += char('a' + file_of(from) - 1);
    lan += std::to_string(rank_of(from));

    bool is_capture = pos.capture(m);
    if (is_capture) {
        lan += 'x';
        Piece victim = (m.type_of() == EN_PASSANT) ? NO_PIECE : pos.piece_on(to);
        PieceType victim_pt = (m.type_of() == EN_PASSANT) ? PAWN : type_of(victim);
        if (victim_pt != PAWN && victim_pt != NO_PIECE_TYPE && victim_pt <= KING) {
            lan += pieceChars[victim_pt];
        }
    } else {
        lan += '-';
    }

    lan += char('a' + file_of(to) - 1);
    lan += std::to_string(rank_of(to));

    if (m.is_promotion()) {
        lan += '=';
        PieceType promo = m.promotion_type();
        if (promo >= KNIGHT && promo <= KING)
            lan += pieceChars[promo];
    }

    return lan;
}

std::string UCIEngine::to_lower(std::string str) {
    std::transform(str.begin(), str.end(), str.begin(), [](unsigned char c) { return std::tolower(c); });
    return str;
}

Move UCIEngine::to_move(const Position& pos, std::string str) {
    str = to_lower(str);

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

    engine.set_position(fen, moves);
}

Search::LimitsType UCIEngine::parse_limits(std::istream& is) {
    Search::LimitsType limits;
    std::string        token;
    
    limits.startTime = now(); // Mark search start point

    while (is >> token)
    {
        if (token == "searchmoves")
        {
            while (is >> token)
                limits.searchmoves.push_back(to_lower(token));
        }
        else if (token == "rtime")
            is >> limits.time[RED];
        else if (token == "btime")
            is >> limits.time[BLUE];
        else if (token == "ytime")
            is >> limits.time[YELLOW];
        else if (token == "gtime")
            is >> limits.time[GREEN];
        else if (token == "rinc")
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
        else if (token == "silent")
            limits.silent = true;
    }

    return limits;
}

void UCIEngine::go(std::istringstream& is) {
    
    Search::LimitsType limits = parse_limits(is);

    if (!limits.silent)
    {
        // Send info strings after the go command for old GUIs and python-chess.
        print_info_string(engine.available_processors_information_as_string());
        print_info_string(engine.thread_allocation_information_as_string());
    }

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

void UCIEngine::bench(std::istream& args) {
    std::string token;
    uint64_t    num, nodes = 0, cnt = 1;
    uint64_t    nodesSearched = 0;

    engine.set_on_update_full([&](const auto& i) {
        nodesSearched = i.nodes;
        on_update_full(i);
    });

    std::vector<std::string> list = Benchmark::setup_bench(engine.fen(), args);

    num = std::count_if(list.begin(), list.end(),
                   [](const std::string& s) { return s.find("go ") == 0 || s.find("eval") == 0; });

    TimePoint elapsed = now();

    for (const auto& cmd : list)
    {
        std::istringstream is(cmd);
        is >> std::skipws >> token;

        if (token == "go" || token == "eval")
        {
            std::cerr << "\nPosition: " << cnt++ << '/' << num << " (" << engine.fen() << ")" << std::endl;
            if (token == "go")
            {
                Search::LimitsType limits = parse_limits(is);

                if (limits.perft)
                    nodesSearched = perft(limits);
                else
                {
                    engine.go(limits);
                    engine.wait_for_search_finished();
                }

                nodes += nodesSearched;
                nodesSearched = 0;
            }
            else
                engine.trace_eval();
        }
        else if (token == "setoption")
            setoption(is);
        else if (token == "position")
            position(is);
        else if (token == "ucinewgame")
        {
            engine.search_clear();
            elapsed = now();
        }
    }

    elapsed = now() - elapsed + 1; // Ensure positivity to avoid a 'divide by zero'

    dbg_print();

    std::cerr << "\n==========================="
              << "\nTotal time (ms) : " << elapsed
              << "\nNodes searched  : " << nodes
              << "\nNodes/second    : " << 1000 * nodes / elapsed << std::endl;

    // Reset listener
    init_search_update_listeners();
}

void UCIEngine::benchmark(std::istream& args) {
    std::string token;
    uint64_t    nodes = 0, cnt = 1;
    uint64_t    nodesSearched = 0;

    engine.set_on_update_full([&](const Search::InfoFull& i) { nodesSearched = i.nodes; });
    engine.set_on_iter([](const auto&) {});
    engine.set_on_update_no_moves([](const auto&) {});
    engine.set_on_bestmove([](std::string_view, std::string_view) {});
    engine.set_on_verify_network([](const auto&) {});

    Benchmark::BenchmarkSetup setup = Benchmark::setup_benchmark(args);

    const auto numGoCommands = std::count_if(setup.commands.begin(), setup.commands.end(),
                                        [](const std::string& s) { return s.find("go ") == 0; });

    TimePoint totalTime = 0;

    auto ss = std::istringstream("name Threads value " + std::to_string(setup.threads));
    setoption(ss);
    ss = std::istringstream("name Hash value " + std::to_string(setup.ttSize));
    setoption(ss);

    // Warmup
    static constexpr int NUM_WARMUP_POSITIONS = 3;
    for (const auto& cmd : setup.commands)
    {
        std::istringstream is(cmd);
        is >> std::skipws >> token;

        if (token == "go")
        {
            std::cerr << "\rWarmup position " << cnt++ << '/' << NUM_WARMUP_POSITIONS;
            Search::LimitsType limits = parse_limits(is);

            engine.go(limits);
            engine.wait_for_search_finished();
        }
        else if (token == "position")
            position(is);
        else if (token == "ucinewgame")
            engine.search_clear();

        if (cnt > NUM_WARMUP_POSITIONS)
            break;
    }

    std::cerr << "\n";

    cnt   = 1;
    nodes = 0;

    int           numHashfullReadings = 0;
    constexpr int hashfullAges[]      = {0, 999};
    constexpr int hashfullAgeCount    = std::size(hashfullAges);
    int           totalHashfull[hashfullAgeCount] = {0};
    int           maxHashfull[hashfullAgeCount]   = {0};

    auto updateHashfullReadings = [&]() {
        numHashfullReadings += 1;
        for (int i = 0; i < hashfullAgeCount; ++i)
        {
            const int hashfull = engine.get_hashfull(hashfullAges[i]);
            maxHashfull[i]     = std::max(maxHashfull[i], hashfull);
            totalHashfull[i]  += hashfull;
        }
    };

    engine.search_clear();

    for (const auto& cmd : setup.commands)
    {
        std::istringstream is(cmd);
        is >> std::skipws >> token;

        if (token == "go")
        {
            std::cerr << "\rPosition " << cnt++ << '/' << numGoCommands;

            Search::LimitsType limits = parse_limits(is);

            nodesSearched     = 0;
            TimePoint elapsed = now();

            engine.go(limits);
            engine.wait_for_search_finished();

            totalTime += now() - elapsed;
            updateHashfullReadings();
            nodes += nodesSearched;
        }
        else if (token == "position")
            position(is);
        else if (token == "ucinewgame")
            engine.search_clear();
    }

    totalTime = std::max<TimePoint>(totalTime, 1);

    dbg_print();
    
    // Generate the available processor hardware concurrency string
    unsigned int hw = std::thread::hardware_concurrency();
    std::string availableProcessors = (hw == 0) ? "unknown" : (hw == 1 ? "0" : "0-" + std::to_string(hw - 1));

    std::cerr << "\n==========================="
              << "\nVersion                    : " << engine_version_info()
              << compiler_info()
              << "User invocation            : " << BenchmarkCommand << " " << setup.originalInvocation
              << "\nFilled invocation          : " << BenchmarkCommand << " " << setup.filledInvocation
              << "\nAvailable processors       : " << availableProcessors
              << "\nThread count               : " << setup.threads
              << "\nTT size [MiB]              : " << setup.ttSize
              << "\nHash max, avg [per mille]  : "
              << "\n    single search          : " << maxHashfull[0] << ", "
              << (numHashfullReadings ? totalHashfull[0] / numHashfullReadings : 0)
              << "\n    single game            : " << maxHashfull[1] << ", "
              << (numHashfullReadings ? totalHashfull[1] / numHashfullReadings : 0)
              << "\nTotal nodes searched       : " << nodes
              << "\nTotal search time [s]      : " << totalTime / 1000.0
              << "\nNodes/second               : " << 1000 * nodes / totalTime << std::endl;

    init_search_update_listeners();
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
        else if (token == "ponderhit")
            engine.set_ponderhit(false);
        else if (token == "uci")
        { 
            sync_cout << "id name " << engine_info(true) << "\n"
                      << engine.get_options() << sync_endl; 

            sync_cout << "uciok" << sync_endl;
        }
        else if (token == "setoption")
            setoption(is);
        else if (token == "isready")
            sync_cout << "readyok" << sync_endl;
        else if (token == "ucinewgame")
            engine.search_clear();
        else if (token == "position")
            position(is);
        else if (token == "seelist")
        {
            // Custom command to evaluate SEE for multiple moves sequentially.
            // Helps the Python wrapper identify piece sacrifices for Odds Mode.
            std::string move_str;
            while (is >> move_str) {
                Move m = to_move(engine.position(), move_str);
                int see_val = 0;
                if (m != Move::none()) {
                    // Binary search to find the exact SEE value
                    int low = -10000, high = 10000;
                    while (low < high) {
                        int mid = low + (high - low) / 2 + 1;
                        if (engine.position().see_ge(m, mid))
                            low = mid;
                        else
                            high = mid - 1;
                    }
                    see_val = low;
                }
                sync_cout << move_str << " see " << see_val << sync_endl;
            }
            sync_cout << "seelistok" << sync_endl;
        }
        else if (token == "format_pv")
        {
            // Translates a sequence of UCI moves into Long Algebraic Notation (LAN).
            // Uses a temporary clone of the current position so engine state is unaffected.
            Position tempPos;
            StateInfo st;
            tempPos.set(engine.fen(), &st);

            std::string move_str;
            std::vector<StateInfo> states(MAX_PLY);
            int ply = 0;
            std::string out;

            while (is >> move_str && ply < MAX_PLY) {
                // If a hash was passed explicitly in the move sequence, consume it and stop
                if (move_str == "#") {
                    out += "# ";
                    break;
                }

                Move m = to_move(tempPos, move_str);
                if (m == Move::none())
                    break;

                // 1. Check if this move delivers check BEFORE executing it
                bool gives_check = tempPos.gives_check(m);

                // 2. Format LAN notation
                std::string lan = move_to_lan(tempPos, m);
                if (gives_check)
                    lan += '+';

                // 3. Execute the move on the temporary board
                tempPos.do_move(m, states[ply++]);

                out += lan + " ";

                // In 4PC Teams, capturing a king ends the game immediately
                Value dummy;
                if (tempPos.is_immediate_game_end(dummy))
                    break;
            }

            // 4. Check if the resulting position is checkmate (#)
            // In 4PC Teams, checkmate occurs when:
            // a) The player to move has no legal moves and is in check, OR
            // b) A player's king is missing (king capture / immediate game end)
            Value dummy;
            if (move_str != "#" && (
                (tempPos.checkers() && MoveList<LEGAL>(tempPos).size() == 0) ||
                tempPos.is_immediate_game_end(dummy)
            )) {
                out += "# ";
            }

            if (!out.empty())
                out.pop_back();

            sync_cout << "pv_formatted " << out << sync_endl;
        }
        else if (token == "go")
            go(is);
        else if (token == "bench")
            bench(is);
        else if (token == BenchmarkCommand)
            benchmark(is);
        else if (token == "compiler")
            sync_cout << compiler_info() << sync_endl;
        else if (token == "eval")
            engine.trace_eval();
        else if (token == "d")
            sync_cout << engine.position() << sync_endl;
        else if (!token.empty() && token[0] != '#')
            sync_cout << "Unknown command: '" << cmd << "'" << sync_endl;
        else if (token == "generate_training_data" || token == "gensfen")
            Tools::generate_training_data(engine, is);
    } while (token != "quit" && argc == 1); 
}

} // namespace Stockfish

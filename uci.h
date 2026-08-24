/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  UCI Header
*/

#ifndef UCI_H_INCLUDED
#define UCI_H_INCLUDED

#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

#include "engine.h"
#include "types.h"

namespace Stockfish {

class Position;

class UCIEngine {
   public:
    UCIEngine(int argc, char* argv[]);

    void loop();

    static int         to_cp(Value v, const Position& pos);
    static std::string format_score(Value v, const Position& pos);
    static std::string wdl(Value v, const Position& pos);
    static std::string move(Move m);
    static Move        to_move(const Position& pos, std::string str);
    static std::string to_lower(std::string str);

    static Search::LimitsType parse_limits(std::istream& is);

    auto& engine_options() { return engine.get_options(); }

   private:
    Engine engine;
    int    argc;
    char** argv;

    static void print_info_string(std::string_view str);

    void position(std::istringstream& is);
    void go(std::istringstream& is);
    void setoption(std::istringstream& is);
    void bench(std::istream& args);
    void benchmark(std::istream& args);

    std::uint64_t perft(const Search::LimitsType& limits);

    void on_update_no_moves(const Search::InfoShort& info);
    void on_update_full(const Search::InfoFull& info, bool showWDL = false);
    static void on_iter(const Search::InfoIteration& info);
    static void on_bestmove(std::string_view bestmove, std::string_view ponder);

    void init_search_update_listeners();
};

} // namespace Stockfish

#endif // UCI_H_INCLUDED

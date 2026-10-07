/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  UCI Header
*/

#ifndef UCI_H_INCLUDED
#define UCI_H_INCLUDED

#include <sstream>
#include <string>
#include <string_view>

#include "engine.h"
#include "types.h"

namespace Stockfish {

class Position;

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

class UCIEngine {
   public:
    UCIEngine(int argc, char* argv[]);

    void loop();

    static std::string move(Move m);
    static std::string move_to_lan(const Position& pos, Move m);
    static Move        to_move(const Position& pos, std::string str);
    static std::string format_score(Value v);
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

    static void on_update_no_moves(const Search::InfoShort& info);
    static void on_update_full(const Search::InfoFull& info);
    static void on_iter(const Search::InfoIteration& info);
    static void on_bestmove(std::string_view bestmove, std::string_view ponder);

    void init_search_update_listeners();
};

} // namespace Stockfish

#endif // UCI_H_INCLUDED

/*
  Stockfish 4PC - Engine Header
*/

#ifndef ENGINE_H_INCLUDED
#define ENGINE_H_INCLUDED

#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "position.h"
#include "tt.h"
#include "types.h"

namespace Stockfish {

class Engine {
   public:
    Engine();

    // Cannot be movable due to components holding backreferences
    Engine(const Engine&)            = delete;
    Engine(Engine&&)                 = delete;
    Engine& operator=(const Engine&) = delete;
    Engine& operator=(Engine&&)      = delete;

    ~Engine() = default;

    std::uint64_t perft(int depth);

    // set a new position, moves are in UCI format
    void set_position(const std::string& fen, const std::vector<std::string>& moves);

    // modifiers

    void set_tt_size(size_t mb);
    void search_clear();

    // utility functions

    const Position& position() const { return pos; }
    Position&       position()       { return pos; }

    std::string fen() const { return pos.fen(); }
    int         get_hashfull() const { return tt.hashfull(); }
    
    // Provide TT access for the upcoming Search implementation
    TranspositionTable& get_tt() { return tt; }

   private:
    Position           pos;
    StateListPtr       states;
    TranspositionTable tt;
};

} // namespace Stockfish

#endif // ENGINE_H_INCLUDED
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
#include "types.h"

namespace Stockfish {

using StateListPtr = std::unique_ptr<std::deque<StateInfo>>;

class Engine {
   public:
    Engine();

    // set a new position, moves are in UCI format
    void set_position(const std::string& fen, const std::vector<std::string>& moves);

    uint64_t perft(int depth);

    const Position& position() const { return pos; }
    Position&       position()       { return pos; }

    std::string fen() const { return pos.fen(); }

   private:
    Position     pos;
    StateListPtr states;
};

} // namespace Stockfish

#endif // ENGINE_H_INCLUDED
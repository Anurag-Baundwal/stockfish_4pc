/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

#include <string>

#include "types.h"

namespace Stockfish {

class Position;

namespace Eval {

// A standard small bonus given to the side to move
constexpr Value Tempo = Value(28);

// Returns a string containing a detailed breakdown of the evaluation
std::string trace(const Position& pos);

// Main evaluation function
Value evaluate(const Position& pos);

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
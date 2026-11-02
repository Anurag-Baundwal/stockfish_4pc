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

namespace Pawns { class Table; }

namespace Eval {

// A standard small bonus given to the side to move
constexpr Value Tempo = Value(28);

// The search uses evaluate()'s value times SearchScale / 1000. As with the
// network on nnue, the search does better with smaller evaluations.
constexpr int SearchScale = 400;

// The value of a pawn in the search's evaluations, which UCI scores are
// given in hundredths of: PawnValueEg times SearchScale / 1000, rounded, so
// that the scores look as they did before the scaling.
constexpr int NormalizeToPawnValue = (PawnValueEg * SearchScale + 500) / 1000;

// Returns a string containing a detailed breakdown of the evaluation
std::string trace(const Position& pos);

// Main evaluation function
Value evaluate(const Position& pos, Pawns::Table& pawnsTable);

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
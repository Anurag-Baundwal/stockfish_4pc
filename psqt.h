/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Header
*/

#ifndef PSQT_H_INCLUDED
#define PSQT_H_INCLUDED

#include "types.h"

namespace Stockfish::PSQT {

// Piece-Square positional score lookup table.
// Material is evaluated separately in evaluate.cpp.
extern Score psq[PIECE_NB][SQUARE_NB];

// Initialize PSQT tables at engine startup
void init();

} // namespace Stockfish::PSQT

#endif // PSQT_H_INCLUDED
/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Header
*/

#ifndef PSQT_H_INCLUDED
#define PSQT_H_INCLUDED

#include "types.h"

namespace Stockfish::PSQT {

extern Score psq[PIECE_NB][SQUARE_NB];

// Exposed for Texel Tuning
extern Score Bonus[PIECE_TYPE_NB][14][7];
extern Score PBonus[14][14];

// Fill psqt array from a set of internally linked parameters
void init();

} // namespace Stockfish::PSQT

#endif // PSQT_H_INCLUDED
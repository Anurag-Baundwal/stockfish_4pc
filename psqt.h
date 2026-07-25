/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Header
*/

#ifndef PSQT_H_INCLUDED
#define PSQT_H_INCLUDED

#include "types.h"

namespace Stockfish::PSQT {

extern Score psq[PIECE_NB][SQUARE_NB];

// Tunable base bonus arrays exposed for Texel Tuning
extern Score KnightBonus[14][7];
extern Score BishopBonus[14][7];
extern Score RookBonus[14][7];
extern Score QueenBonus[14][7];
extern Score KingBonus[14][7];
extern Score PawnBonus[14][14];

// Fill psqt array from a set of internally linked parameters
void init();

} // namespace Stockfish::PSQT

#endif // PSQT_H_INCLUDED
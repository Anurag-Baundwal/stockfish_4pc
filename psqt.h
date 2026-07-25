/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Header
*/

#ifndef PSQT_H_INCLUDED
#define PSQT_H_INCLUDED

#include "types.h"

namespace Stockfish::PSQT {

// Piece-Square score lookup table signed from the Red/Yellow team perspective.
// Material value is evaluated separately in evaluate.cpp.
extern Score psq[PIECE_NB][SQUARE_NB];

// Initialize PSQT tables at engine startup
void init();

inline Score team_bonus(Piece pc, Square s) {
    return psq[pc][s];
}

inline Score color_bonus(Piece pc, Square s) {
    return team_of(color_of(pc)) == TEAM_RED_YELLOW ? psq[pc][s] : -psq[pc][s];
}

} // namespace Stockfish::PSQT

#endif // PSQT_H_INCLUDED
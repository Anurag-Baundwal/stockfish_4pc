/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Implementation
*/

#include "psqt.h"

#include <algorithm>

#include "bitboard.h"
#include "types.h"

namespace Stockfish {

namespace {

auto constexpr S = make_score;

// 'Bonus' contains Piece-Square parameters.
// Scores are explicit for files A to G, implicitly mirrored for H to N.
constexpr Score Bonus[][14][7] = {
  { }, // NO_PIECE_TYPE
  { }, // PAWN (handled separately via PBonus below)
  { // KNIGHT
    { S( -80, -73), S( -80, -73), S( -80, -73), S( -80, -73), S(-128,-134), S( -58, -66), S(-179, -94) },
    { S( -80, -43), S( -80, -43), S( -80, -43), S( -80, -43), S( -96,-118), S( -68, -51), S(-103, -70) },
    { S( -67, -19), S( -67, -19), S( -67, -19), S( -67, -19), S( -58, -97), S( -65, -36), S( -41, -46) },
    { S(  28, -27), S(  28, -27), S(  28, -27), S(  28, -27), S(  11, -43), S(  12, -23), S( -71, -15) },
    { S(  75, -35), S(  75, -35), S(  75, -35), S(  75, -35), S(  48,   2), S(  66, -13), S( -78,  19) },
    { S(   5, -42), S(   5, -42), S(   5, -42), S(   5, -42), S(   7,  27), S(  64,  -9), S( -30,  60) },
    { S( -56, -42), S( -56, -42), S( -56, -42), S( -56, -42), S( -21,  52), S(  50, -31), S(  13,  90) },
    { S(-107, -34), S(-107, -34), S(-107, -34), S(-107, -34), S( -30,  79), S(  19, -89), S(  47, 103) },
    { S(-121, -42), S(-121, -42), S(-121, -42), S(-121, -42), S( -29,  66), S(  20, -78), S(  82,  89) },
    { S(-109, -63), S(-109, -63), S(-109, -63), S(-109, -63), S( -20,  24), S(  45, -16), S( 118,  55) },
    { S( -98, -51), S( -98, -51), S( -98, -51), S( -98, -51), S( -16,  15), S(  19, -11), S(  93,   6) },
    { S( -87, -27), S( -87, -27), S( -87, -27), S( -87, -27), S( -15,  18), S( -27, -28), S(  43, -49) },
    { S(-124, -51), S(-124, -51), S(-124, -51), S(-124, -51), S( -61, -29), S( -65, -50), S( -22, -80) },
    { S(-169, -84), S(-169, -84), S(-169, -84), S(-169, -84), S(-115, -86), S(-102, -72), S( -90,-106) }
  },
  { // BISHOP
    { S(   8, -39), S(   8, -39), S(   8, -39), S(   8, -39), S(  -9, -34), S(  -4, -44), S( -13, -20) },
    { S(   6, -42), S(   6, -42), S(   6, -42), S(   6, -42), S(  -4, -33), S(   8,   7), S(  32, -18) },
    { S(   0, -43), S(   0, -43), S(   0, -43), S(   0, -43), S(   0, -30), S(  14,  46), S(  65, -18) },
    { S( -37, -40), S( -37, -40), S( -37, -40), S( -37, -40), S(   1, -20), S( -19,   9), S(  34, -31) },
    { S( -70, -30), S( -70, -30), S( -70, -30), S( -70, -30), S(  -1,  -8), S( -33, -18), S(   4, -29) },
    { S( -90,  -7), S( -90,  -7), S( -90,  -7), S( -90,  -7), S(  -8,   6), S(  -2, -19), S( -19,   8) },
    { S( -81,  11), S( -81,  11), S( -81,  11), S( -81,  11), S(  -4,  23), S(   8, -10), S(  -1,  26) },
    { S( -31,  22), S( -31,  22), S( -31,  22), S( -31,  22), S(  13,  42), S( -11,   9), S(  70,  18) },
    { S( -13,  15), S( -13,  15), S( -13,  15), S( -13,  15), S(  13,  42), S(   6,  -4), S(  91,  12) },
    { S( -18,  -7), S( -18,  -7), S( -18,  -7), S( -18,  -7), S(   0,  26), S(  50, -44), S(  74,   7) },
    { S( -17, -26), S( -17, -26), S( -17, -26), S( -17, -26), S( -28,  11), S(  35, -33), S(  28,  15) },
    { S( -14, -45), S( -14, -45), S( -14, -45), S( -14, -45), S( -62,  -5), S(  -2,  -2), S( -30,  28) },
    { S( -22, -48), S( -22, -48), S( -22, -48), S( -22, -48), S( -45, -34), S( -29, -14), S( -44,  13) },
    { S( -32, -47), S( -32, -47), S( -32, -47), S( -32, -47), S( -20, -65), S( -55, -32), S( -50,  -6) }
  },
  { }, // ROOK
  { }, // QUEEN
  { }  // KING
};

// Pawns keep Stockfish's asymmetric, unmirrored convention. Not tuned yet.
constexpr Score PBonus[14][14] = { };

} // namespace


namespace PSQT {

Score psq[PIECE_NB][SQUARE_NB];

// PSQT::init() initializes piece-square tables.
void init() {

    for (int pc = 0; pc < PIECE_NB; ++pc)
        for (int s = 0; s < SQUARE_NB; ++s)
            psq[pc][s] = SCORE_ZERO;

    for (int c = 0; c < COLOR_NB; ++c) {
        Color col = Color(c);

        for (int pt = PAWN; pt <= KING; ++pt) {
            PieceType pieceType = PieceType(pt);
            Piece pc = make_piece(col, pieceType);

            for (int s = 0; s < SQUARE_NB; ++s) {
                Square sq = Square(s);
                if (!is_ok(sq))
                    continue;

                int depth = int(relative_rank(col, sq));
                int file  = int(relative_file(col, sq));

                // Clamp indices to ensure safety, even though valid board squares 
                // shouldn't exceed these bounds.
                depth = std::clamp(depth, 0, 13);
                file  = std::clamp(file, 0, 13);

                int mirroredFile = std::min(file, 13 - file);

                psq[pc][sq] = pieceType == PAWN ? PBonus[depth][file]
                                                : Bonus[pieceType][depth][mirroredFile];
            }
        }
    }
}

} // namespace PSQT

} // namespace Stockfish

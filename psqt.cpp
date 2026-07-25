/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Implementation

  Initial parameters are adapted from Stockfish 15. The lookup coordinates
  are native to 4PC: relative advancement is rotated for each player, while the
  lateral coordinate follows that player's eight-file home sector.
*/

#include "psqt.h"

#include <algorithm>
#include <cassert>

#include "bitboard.h"
#include "types.h"

namespace Stockfish {

namespace {

constexpr int MG = 0;
constexpr int EG = 1;

#define S(mg, eg) make_score(mg, eg)

// Non-pawn tables use eight advancement anchors and four mirrored lateral buckets.
// Their 4PC lookup values are interpolated over all 14 board depths.
// KnightBonus includes tuned 4PC values (+30 ELO).
constexpr Score KnightBonus[8][4] = {
  { S( -80, -73), S(-128,-134), S( -58, -66), S(-179, -94) },
  { S( -80, -18), S( -68,-105), S( -76, -38), S( -37, -50) },
  { S(  95, -33), S(  60,  -5), S(  67, -14), S( -92,   7) },
  { S( -35, -46), S( -17,  41), S(  63,  -7), S(  -2,  84) },
  { S(-128, -30), S( -34,  90), S(   6,-113), S(  62, 109) },
  { S(-106, -69), S( -17,  12), S(  52,   2), S( 128,  45) },
  { S( -85, -23), S( -15,  19), S( -34, -31), S(  36, -57) },
  { S(-169, -84), S(-115, -86), S(-102, -72), S( -90,-106) }
};

// BishopBonus includes tuned 4PC values (+5 ELO).
constexpr Score BishopBonus[8][4] = {
  { S(   8, -39), S(  -9, -34), S(  -4, -44), S( -13, -20) },
  { S(   5, -44), S(   0, -32), S(  19,  51), S(  70, -16) },
  { S( -64, -37), S(   1, -12), S( -42, -18), S(  11, -40) },
  { S(-102,   6), S( -12,  14), S(  16, -19), S( -32,  29) },
  { S( -10,  27), S(  21,  51), S( -19,  18), S( 101,  15) },
  { S( -19, -13), S(  -4,  22), S(  62, -55), S(  69,   5) },
  { S( -14, -48), S( -67,  -7), S(  -7,   2), S( -38,  30) },
  { S( -32, -47), S( -20, -65), S( -55, -32), S( -50,  -6) }
};

constexpr Score RookBonus[8][4] = {
  { S(-31,  -9), S(-20, -13), S(-14, -10), S(-5,  -9) },
  { S(-21, -12), S(-13,  -9), S( -8,  -1), S( 6,  -2) },
  { S(-25,   6), S(-11,  -8), S( -1,  -2), S( 3,  -6) },
  { S(-13,  -6), S( -5,   1), S( -4,  -9), S(-6,   7) },
  { S(-27,  -5), S(-15,   8), S( -4,   7), S( 3,  -6) },
  { S(-22,   6), S( -2,   1), S(  6,  -7), S(12,  10) },
  { S( -2,   4), S( 12,   5), S( 16,  20), S(18,  -5) },
  { S(-17,  18), S(-19,   0), S( -1,  19), S( 9,  13) }
};

constexpr Score QueenBonus[8][4] = {
  { S( 3, -69), S(-5, -57), S(-5, -47), S( 4, -26) },
  { S(-3, -54), S( 5, -31), S( 8, -22), S(12,  -4) },
  { S(-3, -39), S( 6, -18), S(13,  -9), S( 7,   3) },
  { S( 4, -23), S( 5,  -3), S( 9,  13), S( 8,  24) },
  { S( 0, -29), S(14,  -6), S(12,   9), S( 5,  21) },
  { S(-4, -38), S(10, -18), S( 6, -11), S( 8,   1) },
  { S(-5, -50), S( 6, -27), S(10, -24), S( 8,  -8) },
  { S(-2, -74), S(-2, -52), S( 1, -43), S(-2, -34) }
};

constexpr Score KingBonus[8][4] = {
  { S(271,   1), S(327,  45), S(271,  85), S(198,  76) },
  { S(278,  53), S(303, 100), S(234, 133), S(179, 135) },
  { S(195,  88), S(258, 130), S(169, 169), S(120, 175) },
  { S(164, 103), S(190, 156), S(138, 172), S( 98, 172) },
  { S(154,  96), S(179, 166), S(105, 199), S( 70, 199) },
  { S(123,  92), S(145, 172), S( 81, 184), S( 31, 191) },
  { S( 88,  47), S(120, 121), S( 65, 116), S( 33, 131) },
  { S( 59,  11), S( 89,  59), S( 45,  73), S( -1,  78) }
};

// Pawn anchors retain Stockfish's asymmetric eight-file distribution. Ranks
// 1..6 are interpolated over 4PC's legal pawn depths 1..9; depths 0 and 10
// have zero bonuses because they are the back rank and promotion rank.
constexpr Score PawnBonus[6][8] = {
  { S(  2,  -8), S(  4,  -6), S( 11,   9), S( 18,   5), S( 16,  16), S( 21,   6), S(  9,  -6), S( -3, -18) },
  { S( -9,  -9), S(-15,  -7), S( 11, -10), S( 15,   5), S( 31,   2), S( 23,   3), S(  6,  -8), S(-20,  -5) },
  { S( -3,   7), S(-20,   1), S(  8,  -8), S( 19,  -2), S( 39, -14), S( 17, -13), S(  2, -11), S( -5,  -6) },
  { S( 11,  12), S( -4,   6), S(-11,   2), S(  2,  -6), S( 11,  -5), S(  0,  -4), S(-12,  14), S(  5,   9) },
  { S(  3,  27), S(-11,  18), S( -6,  19), S( 22,  29), S( -8,  30), S( -5,   9), S(-14,   8), S(-11,  14) },
  { S( -7,  -1), S(  6, -14), S( -2,  13), S(-11,  22), S(  4,  24), S(-14,  17), S( 10,   7), S( -9,   7) }
};

#undef S

using PieceTable = Score[8][4];

const PieceTable& table_for(PieceType pt) {
    switch (pt) {
        case KNIGHT: return KnightBonus;
        case BISHOP: return BishopBonus;
        case ROOK:   return RookBonus;
        case QUEEN:  return QueenBonus;
        case KING:   return KingBonus;
        default:     assert(false); return KnightBonus;
    }
}

// Return the canonical file in a player's D-K home sector. Rotating a square
// and advancing the color (Red -> Blue -> Yellow -> Green) preserves this value.
int relative_home_file(Color c, Square s) {
    switch (c) {
        case RED:    return int(file_of(s)) - int(FILE_D);
        case BLUE:   return int(RANK_11) - int(rank_of(s));
        case YELLOW: return int(FILE_K) - int(file_of(s));
        case GREEN:  return int(rank_of(s)) - int(RANK_4);
        default:     assert(false); return 0;
    }
}

int rounded_div(int value, int divisor) {
    return value >= 0 ? (value + divisor / 2) / divisor
                      : -((-value + divisor / 2) / divisor);
}

Score interpolate(Score first, Score second, int numerator, int denominator) {
    int mg = rounded_div(mg_value(first) * (denominator - numerator) + mg_value(second) * numerator, denominator);
    int eg = rounded_div(eg_value(first) * (denominator - numerator) + eg_value(second) * numerator, denominator);
    return make_score(mg, eg);
}

Score piece_parameter(const PieceTable& table, int depth, int file) {
    constexpr int LastSourceRank = 7;
    constexpr int LastBoardDepth = 13;

    const int scaled = depth * LastSourceRank;
    const int lower = scaled / LastBoardDepth;
    const int remainder = scaled % LastBoardDepth;
    const int upper = std::min(lower + 1, LastSourceRank);
    return interpolate(table[lower][file], table[upper][file], remainder, LastBoardDepth);
}

Score pawn_parameter(int depth, int file) {
    if (depth <= 0 || depth >= 10)
        return SCORE_ZERO;

    constexpr int FirstSourceRank = 1;
    constexpr int LastSourceRank = 6;
    constexpr int PawnDepthIntervals = 8;

    const int scaled = (depth - 1) * (LastSourceRank - FirstSourceRank);
    const int lower = FirstSourceRank + scaled / PawnDepthIntervals;
    const int remainder = scaled % PawnDepthIntervals;
    const int upper = std::min(lower + 1, LastSourceRank);
    return interpolate(PawnBonus[lower - FirstSourceRank][file],
                       PawnBonus[upper - FirstSourceRank][file],
                       remainder, PawnDepthIntervals);
}

#ifndef NDEBUG
Square rotate_clockwise(Square s) {
    return make_square(File(rank_of(s)), Rank(15 - int(file_of(s))));
}
#endif

} // namespace

namespace PSQT {

Score psq[PIECE_NB][SQUARE_NB];

void init() {
    for (int pc = 0; pc < PIECE_NB; ++pc)
        for (int s = 0; s < SQUARE_NB; ++s)
            psq[pc][s] = SCORE_ZERO;

    for (int c = 0; c < COLOR_NB; ++c) {
        for (int pt = PAWN; pt <= KING; ++pt) {
            for (int s = 0; s < SQUARE_NB; ++s) {
                const Square square = Square(s);
                if (!is_ok(square))
                    continue;

                const Color color = Color(c);
                const PieceType pieceType = PieceType(pt);
                const int depth = std::clamp(int(relative_rank(color, square)), 0, 13);
                const int homeFile = std::clamp(relative_home_file(color, square), 0, 7);

                Score value = SCORE_ZERO;
                if (pieceType == PAWN) {
                    value = pawn_parameter(depth, homeFile);
                } else {
                    const int mirroredFile = std::min(homeFile, 7 - homeFile);
                    value = piece_parameter(table_for(pieceType), depth, mirroredFile);
                }

                psq[make_piece(color, pieceType)][square]
                  = team_of(color) == TEAM_RED_YELLOW ? value : -value;
            }
        }
    }

#ifndef NDEBUG
    // Verify 90-degree rotational symmetry across all 4 players
    for (int s = 0; s < SQUARE_NB; ++s) {
        const Square square = Square(s);
        if (!is_ok(square))
            continue;

        Square current = square;
        for (int c = 0; c < COLOR_NB; ++c) {
            const Color color = Color(c);
            const Color next = Color((c + 1) % COLOR_NB);
            const Square rotated = rotate_clockwise(current);
            assert(is_ok(rotated));
            for (int pt = PAWN; pt <= KING; ++pt)
                assert(color_bonus(make_piece(color, PieceType(pt)), current)
                       == color_bonus(make_piece(next, PieceType(pt)), rotated));
            current = rotated;
        }
    }
#endif
}

} // namespace PSQT
} // namespace Stockfish
/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Implementation

  Parameters are adapted from Stockfish 15 (including tuned 4PC knight and bishop values).
  The lookup uses 2D Bilinear Interpolation to smoothly project Stockfish's 8x8 PSQT 
  anchors across all 14 ranks of depth and 14 files of width on the 4PC board.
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
  { S( -2,   4), S( 12,   5), S( 16, 20), S(18,  -5) },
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

// Pawn anchors retain Stockfish's asymmetric eight-file distribution.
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

// Return the 0..13 board file in the player's perspective.
// Rotating a square 90 deg clockwise and advancing the player (Red -> Blue -> Yellow -> Green)
// yields the exact same relative board file.
int relative_board_file(Color c, Square s) {
    switch (c) {
        case RED:    return int(file_of(s)) - int(FILE_A);
        case BLUE:   return int(RANK_14) - int(rank_of(s));
        case YELLOW: return int(FILE_N) - int(file_of(s));
        case GREEN:  return int(rank_of(s)) - int(RANK_1);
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

// 2D Bilinear Interpolation over Depth (0..13) and Width (0..13) for Non-Pawns
Score piece_parameter(const PieceTable& table, int depth, int boardFile) {
    constexpr int LastSourceRank = 7;
    constexpr int LastBoardDepth = 13;

    // 1. Depth Interpolation (0..13 depth ranks -> 0..7 source ranks)
    const int scaledDepth = depth * LastSourceRank;
    const int lowerRank = scaledDepth / LastBoardDepth;
    const int remainderRank = scaledDepth % LastBoardDepth;
    const int upperRank = std::min(lowerRank + 1, LastSourceRank);

    // 2. Lateral Mirroring & File Interpolation (0..13 board files -> 0..3 source files)
    const int mirroredFile = std::min(boardFile, 13 - boardFile); // 0..6
    constexpr int LastSourceFile = 3;
    constexpr int LastBoardFile = 6;

    const int scaledFile = mirroredFile * LastSourceFile;
    const int lowerFile = scaledFile / LastBoardFile;
    const int remainderFile = scaledFile % LastBoardFile;
    const int upperFile = std::min(lowerFile + 1, LastSourceFile);

    // Perform 2D bilinear interpolation
    Score s00 = table[lowerRank][lowerFile];
    Score s01 = table[lowerRank][upperFile];
    Score s10 = table[upperRank][lowerFile];
    Score s11 = table[upperRank][upperFile];

    Score s0 = interpolate(s00, s01, remainderFile, LastBoardFile);
    Score s1 = interpolate(s10, s11, remainderFile, LastBoardFile);

    return interpolate(s0, s1, remainderRank, LastBoardDepth);
}

// 2D Bilinear Interpolation over Depth (1..9) and Width (0..13) for Pawns
Score pawn_parameter(int depth, int boardFile) {
    if (depth <= 0 || depth >= 10)
        return SCORE_ZERO;

    constexpr int FirstSourceRank = 1;
    constexpr int LastSourceRank = 6;
    constexpr int PawnDepthIntervals = 8;

    // 1. Depth Interpolation
    const int scaledDepth = (depth - 1) * (LastSourceRank - FirstSourceRank);
    const int lowerRank = FirstSourceRank + scaledDepth / PawnDepthIntervals;
    const int remainderRank = scaledDepth % PawnDepthIntervals;
    const int upperRank = std::min(lowerRank + 1, LastSourceRank);

    // 2. Asymmetric File Interpolation (0..13 board files -> 0..7 source files)
    constexpr int LastSourceFile = 7;
    constexpr int LastBoardFile = 13;

    const int scaledFile = boardFile * LastSourceFile;
    const int lowerFile = scaledFile / LastBoardFile;
    const int remainderFile = scaledFile % LastBoardFile;
    const int upperFile = std::min(lowerFile + 1, LastSourceFile);

    Score s00 = PawnBonus[lowerRank - FirstSourceRank][lowerFile];
    Score s01 = PawnBonus[lowerRank - FirstSourceRank][upperFile];
    Score s10 = PawnBonus[upperRank - FirstSourceRank][lowerFile];
    Score s11 = PawnBonus[upperRank - FirstSourceRank][upperFile];

    Score s0 = interpolate(s00, s01, remainderFile, LastBoardFile);
    Score s1 = interpolate(s10, s11, remainderFile, LastBoardFile);

    return interpolate(s0, s1, remainderRank, PawnDepthIntervals);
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
                const int boardFile = std::clamp(relative_board_file(color, square), 0, 13);

                Score value = SCORE_ZERO;
                if (pieceType == PAWN) {
                    value = pawn_parameter(depth, boardFile);
                } else {
                    value = piece_parameter(table_for(pieceType), depth, boardFile);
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
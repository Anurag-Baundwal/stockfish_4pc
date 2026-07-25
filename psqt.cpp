/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Implementation
*/

#include "psqt.h"
#include "bitboard.h"
#include "types.h"
#include <algorithm>

namespace Stockfish {
namespace PSQT {

Score psq[PIECE_NB][SQUARE_NB];

namespace {

#define S(mg, eg) make_score(mg, eg)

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

constexpr Score BishopBonus[8][4] = {
  { S(   8, -39), S(  -9, -34), S(  -4, -44), S( -13, -20) },
  { S(   5, -44), S(   0, -32), S(  19,  51), S(  70, -16) },
  { S( -64, -37), S(   1, -12), S( -42, -18), S(  11, -40) },
  { S(-102,   6), S( -12,  14), S(  16, -19), S( -32,  29) },
  { S( -10,  27), S(  21,  51), S( -19,  18), S(101,  15) },
  { S( -19, -13), S(  -4,  22), S(  62, -55), S(  69,   5) },
  { S( -14, -48), S( -67,  -7), S(  -7,   2), S(-38,  30) },
  { S( -32, -47), S( -20, -65), S( -55, -32), S(-50,  -6) }
};

#undef S

int rounded_div(int value, int divisor) {
    return value >= 0 ? (value + divisor / 2) / divisor
                      : -((-value + divisor / 2) / divisor);
}

int interpolate(int first, int second, int numerator, int denominator) {
    return rounded_div(first * (denominator - numerator) + second * numerator, denominator);
}

Score interpolate_score(Score first, Score second, int numerator, int denominator) {
    return make_score(
        interpolate(mg_value(first), mg_value(second), numerator, denominator),
        interpolate(eg_value(first), eg_value(second), numerator, denominator)
    );
}

Score piece_parameter(PieceType pt, int depth, int file) {
    const Score (*table)[4] = nullptr;
    if (pt == KNIGHT) table = KnightBonus;
    else if (pt == BISHOP) table = BishopBonus;
    else return SCORE_ZERO; // Rooks, Queens, Kings implicitly stay 0

    constexpr int LastSourceRank = 7;
    constexpr int LastBoardDepth = 13;

    const int scaled = depth * LastSourceRank;
    const int lower = scaled / LastBoardDepth;
    const int remainder = scaled % LastBoardDepth;
    const int upper = std::min(lower + 1, LastSourceRank);
    
    return interpolate_score(table[lower][file], table[upper][file], remainder, LastBoardDepth);
}

} // namespace

void init() {
    // 1. Initialize entirely to 0 first
    for (int pc = 0; pc < PIECE_NB; ++pc) {
        for (int s = 0; s < SQUARE_NB; ++s) {
            psq[pc][s] = SCORE_ZERO;
        }
    }

    // 2. Map Coordinates via interpolation
    for (int c = RED; c <= GREEN; ++c) {
        Color col = Color(c);
        for (int pt = PAWN; pt <= KING; ++pt) {
            PieceType pieceType = PieceType(pt);
            Piece pc = make_piece(col, pieceType);

            for (int s = 0; s < SQUARE_NB; ++s) {
                Square sq = Square(s);
                if (!is_ok(sq)) continue;

                int r = std::clamp(int(relative_rank(col, sq)), 0, 13);
                int boardFile = relative_file(col, sq);
                
                // Boundary safety net for array mapping
                if (r < 0 || r >= 14 || boardFile < 0 || boardFile >= 14) continue;
                
                if (pieceType == KNIGHT || pieceType == BISHOP) {
                    // Map 14-file board to the home 8 files clamping the outer edges
                    int homeFile = std::clamp(boardFile - 3, 0, 7);
                    int mirrored_f = std::min(homeFile, 7 - homeFile);
                    
                    psq[pc][sq] = piece_parameter(pieceType, r, mirrored_f);
                }
            }
        }
    }
}

} // namespace PSQT
} // namespace Stockfish
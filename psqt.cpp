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
#define Z S(0, 0) // Zero padding for the 14x14 board outside the 8x8 region

// Non-pawn tables map to 14 depth ranks and 7 mirrored lateral files.
// Indices [3..10][3..6] contain the tuned central 8x8 values.
constexpr Score Bonus[PIECE_TYPE_NB][14][7] = {
    {}, // NO_PIECE
    {}, // PAWN
    // KNIGHT
    {
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, S(-80,-73),  S(-128,-134), S(-58,-66),   S(-179,-94) }, 
        { Z, Z, Z, S(-80,-18),  S(-68,-105),  S(-76,-38),   S(-37,-50)  },   
        { Z, Z, Z, S( 95,-33),  S( 60,-5),    S( 67,-14),   S(-92,7)    },     
        { Z, Z, Z, S(-35,-46),  S(-17,41),    S( 63,-7),    S(-2,84)    },     
        { Z, Z, Z, S(-128,-30), S(-34,90),    S( 6,-113),   S( 62,109)  },   
        { Z, Z, Z, S(-106,-69), S(-17,12),    S( 52,2),     S( 128,45)  },   
        { Z, Z, Z, S(-85,-23),  S(-15,19),    S(-34,-31),   S( 36,-57)  },   
        { Z, Z, Z, S(-169,-84), S(-115,-86),  S(-102,-72),  S(-90,-106) },  
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z }
    },
    // BISHOP
    {
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, S(  8,-39), S( -9,-34), S( -4,-44), S(-13,-20) },
        { Z, Z, Z, S(  5,-44), S(  0,-32), S( 19, 51), S( 70,-16) },
        { Z, Z, Z, S(-64,-37), S(  1,-12), S(-42,-18), S( 11,-40) },
        { Z, Z, Z, S(-102, 6), S(-12, 14), S( 16,-19), S(-32, 29) },
        { Z, Z, Z, S(-10, 27), S( 21, 51), S(-19, 18), S(101, 15) },
        { Z, Z, Z, S(-19,-13), S( -4, 22), S( 62,-55), S( 69,  5) },
        { Z, Z, Z, S(-14,-48), S(-67, -7), S( -7,  2), S(-38, 30) },
        { Z, Z, Z, S(-32,-47), S(-20,-65), S(-55,-32), S(-50, -6) },
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z },
        { Z, Z, Z, Z, Z, Z, Z }
    }
    // ROOK, QUEEN, and KING arrays are implicitly zero-initialized 
    // by C++ default initialization since they are omitted here.
};

// Pawns use a full 14x14 grid as their structures can be asymmetrical.
constexpr Score PBonus[14][14] = {
    // Implicitly zero-initialized (add values here later when tuning)
};

#undef Z
#undef S

} // namespace

void init() {
    // 1. Initialize empty
    for (int pc = 0; pc < PIECE_NB; ++pc) {
        for (int s = 0; s < SQUARE_NB; ++s) {
            psq[pc][s] = SCORE_ZERO;
        }
    }

    // 2. Map coordinates
    for (int c = RED; c <= GREEN; ++c) {
        Color col = Color(c);
        for (int pt = PAWN; pt <= KING; ++pt) {
            PieceType pieceType = PieceType(pt);
            Piece pc = make_piece(col, pieceType);

            for (int s = 0; s < SQUARE_NB; ++s) {
                Square sq = Square(s);
                if (!is_ok(sq)) continue;

                int r = relative_rank(col, sq);
                int f = relative_file(col, sq);
                
                // Boundary safety net for array mapping
                if (r < 0 || r >= 14 || f < 0 || f >= 14) continue;

                if (pieceType == PAWN) {
                    psq[pc][sq] = PBonus[r][f];
                } else {
                    int mirrored_f = std::min(f, 13 - f);
                    psq[pc][sq] = Bonus[pieceType][r][mirrored_f];
                }
            }
        }
    }
}

} // namespace PSQT

} // namespace Stockfish
/*
  Stockfish 4PC - Piece Square Tables
*/

#include "types.h"

namespace Stockfish {
namespace PSQT {

Score psq[PIECE_NB][SQUARE_NB];

// Knight piece-square table (16x16 mapping)
constexpr int nPstTable[256] = {
  -1, -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
  -1, -1,  -1,  -1, -67,  -4,  -5,  -3,  -3,  -5,  -4, -67,  -1,  -1,  -1,  -1,
  -1, -1,  -1,  -1, -16, -13,  -8,  -6,  -6,  -8, -13, -16,  -1,  -1,  -1,  -1,
  -1, -1,  -1,  -1,  -4,   6,   7,   9,   9,   7,   6,  -4,  -1,  -1,  -1,  -1,
  -1,-67, -16,  -4,  13,   9,   9,  11,  11,   9,   9,  13,  -4, -16, -67,  -1,
  -1, -4, -13,   6,   9,   7,   7,   4,   4,   7,   7,   9,   6, -13,  -4,  -1,
  -1, -5,  -8,   7,   9,   7,   5,   4,   4,   5,   7,   9,   7,  -8,  -5,  -1,
  -1, -3,  -6,   9,  11,   4,   4,   2,   2,   4,   4,  11,   9,  -6,  -3,  -1,
  -1, -3,  -6,   9,  11,   4,   4,   2,   2,   4,   4,  11,   9,  -6,  -3,  -1,
  -1, -5,  -8,   7,   9,   7,   5,   4,   4,   5,   7,   9,   7,  -8,  -5,  -1,
  -1, -4, -13,   6,   9,   7,   7,   4,   4,   7,   7,   9,   6, -13,  -4,  -1,
  -1,-67, -16,  -4,  13,   9,   9,  11,  11,   9,   9,  13,  -4, -16, -67,  -1,
  -1, -1,  -1,  -1,  -4,   6,   7,   9,   9,   7,   6,  -4,  -1,  -1,  -1,  -1,
  -1, -1,  -1,  -1, -16, -13,  -8,  -6,  -6,  -8, -13, -16,  -1,  -1,  -1,  -1,
  -1, -1,  -1,  -1, -67,  -4,  -5,  -3,  -3,  -5,  -4, -67,  -1,  -1,  -1,  -1,
  -1, -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1
};

void init() {
    for (int pc = 0; pc < PIECE_NB; ++pc) {
        for (int sq = 0; sq < SQUARE_NB; ++sq) {
            psq[pc][sq] = SCORE_ZERO;
        }
    }

    for (int c = 0; c < COLOR_NB; ++c) {
        Color col = Color(c);
        
        // The piece-square table evaluates the board from the perspective of the 
        // Red/Yellow team. For Blue/Green pieces, the values are negated.
        int sign = (team_of(col) == TEAM_RED_YELLOW) ? 1 : -1;

        for (int pt = PAWN; pt <= KING; ++pt) {
            PieceType piece_type = PieceType(pt);
            Piece pc = make_piece(col, piece_type);

            int mg = 0, eg = 0;
            if (piece_type == PAWN)   { mg = PawnValueMg;   eg = PawnValueEg; }
            if (piece_type == KNIGHT) { mg = KnightValueMg; eg = KnightValueEg; }
            if (piece_type == BISHOP) { mg = BishopValueMg; eg = BishopValueEg; }
            if (piece_type == ROOK)   { mg = RookValueMg;   eg = RookValueEg; }
            if (piece_type == QUEEN)  { mg = QueenValueMg;  eg = QueenValueEg; }

            for (int sq = 0; sq < SQUARE_NB; ++sq) {
                Square s = Square(sq);
                if (!is_ok(s)) continue;

                int pst_mg = 0;
                int pst_eg = 0;

                if (piece_type == KNIGHT) {
                    int r = rank_of(s);
                    int f = file_of(s);

                    // Map board ranks to table rows. Ranks are mapped top-down
                    // to match the visual layout of the nPstTable array.
                    int table_row = 15 - r;
                    int table_col = f;

                    pst_mg = nPstTable[table_row * 16 + table_col];
                    pst_eg = pst_mg;
                }

                // Combine base material and piece-square table bonuses
                psq[pc][s] = make_score((mg + pst_mg) * sign, (eg + pst_eg) * sign);
            }
        }
    }
}

} // namespace PSQT
} // namespace Stockfish
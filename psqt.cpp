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
  -1, -1,  -1,  -1, -55, -40, -30, -20, -20, -30, -40, -55,  -1,  -1,  -1,  -1, // Yellow Back
  -1, -1,  -1,  -1, -30, -15,   0,   5,   5,   0, -15, -30,  -1,  -1,  -1,  -1, // Yellow 2nd
  -1, -1,  -1,  -1,   5,  15,  25,  25,  25,  25,  15,   5,  -1,  -1,  -1,  -1, 

  // Mid-board: Blue/Green back ranks on the sides (Cols 1-3 and 12-14)
  -1, -55, -30,   5,  10,  15,  15,  15,  15,  15,  15,  10,   5, -30, -55,  -1, 
  -1, -40, -15,  15,  15,  20,  20,  20,  20,  20,  20,  15,  15, -15, -40,  -1, 
  -1, -30,   0,  25,  15,  20,  10,  10,  10,  10,  20,  15,  25,   0, -30,  -1, 
  -1, -20,   5,  25,  15,  20,  10,   5,   5,  10,  20,  15,  25,   5, -20,  -1, 
  -1, -20,   5,  25,  15,  20,  10,   5,   5,  10,  20,  15,  25,   5, -20,  -1, 
  -1, -30,   0,  25,  15,  20,  10,  10,  10,  10,  20,  15,  25,   0, -30,  -1, 
  -1, -40, -15,  15,  15,  20,  20,  20,  20,  20,  20,  15,  15, -15, -40,  -1, 
  -1, -55, -30,   5,  10,  15,  15,  15,  15,  15,  15,  10,   5, -30, -55,  -1, 

  -1, -1,  -1,  -1,   5,  15,  25,  25,  25,  25,  15,   5,  -1,  -1,  -1,  -1, 
  -1, -1,  -1,  -1, -30, -15,   0,   5,   5,   0, -15, -30,  -1,  -1,  -1,  -1, // Red 2nd
  -1, -1,  -1,  -1, -55, -40, -30, -20, -20, -30, -40, -55,  -1,  -1,  -1,  -1, // Red Back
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
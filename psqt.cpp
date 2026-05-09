/*
  Stockfish 4PC - Piece Square Tables
*/

#include "types.h"
#include <cmath>
#include <algorithm>

namespace Stockfish {
namespace PSQT {

Score psq[PIECE_NB][SQUARE_NB];

void init() {
    // 1. Initialize to zero
    for (int pc = 0; pc < PIECE_NB; ++pc) {
        for (int sq = 0; sq < SQUARE_NB; ++sq) {
            psq[pc][sq] = SCORE_ZERO;
        }
    }

    // 2. Programmatic PSQT Generation 
    // Adapting the mailbox engine rules to the 16x16 bitboard layout
    for (int c = 0; c < COLOR_NB; ++c) {
        Color col = Color(c);

        for (int pt = PAWN; pt <= KING; ++pt) {
            PieceType piece_type = PieceType(pt);
            Piece pc = make_piece(col, piece_type);
            
            bool is_major_minor = (piece_type == QUEEN || piece_type == ROOK || 
                                   piece_type == BISHOP || piece_type == KNIGHT);

            for (int sq = 0; sq < SQUARE_NB; ++sq) {
                Square s = Square(sq);
                if (!is_ok(s)) continue; // Skip invalid board corners

                File f = file_of(s);
                Rank r = rank_of(s);
                int table_value = 0;

                // --- MAJOR/MINOR PIECES ---
                if (is_major_minor) {
                    // Centrality preference
                    // 16x16 center is mathematically 7.5, 7.5
                    double center_dist = std::sqrt(std::pow(r - 7.5, 2) + std::pow(f - 7.5, 2));
                    table_value -= static_cast<int>(10.0 * center_dist);

                    // Preference for pieces on opponent team's back-3 ranks
                    if (col == RED || col == YELLOW) {
                        if (f <= 3 || f >= 12) table_value += 10;
                    } else { // BLUE or GREEN
                        if (r <= 3 || r >= 12) table_value += 10;
                    }
                }
                
                // --- PAWNS ---
                else if (piece_type == PAWN) {
                    // relative_rank handles distance from the player's start rank
                    // Returns 0 to 13 on the active board
                    int advancement = relative_rank(col, s); 
                    
                    int bonus = 2 * (advancement * advancement);
                    bonus += std::max(150 * (advancement - 5), 0);
                    
                    table_value += bonus;
                }

                // Pack both MG and EG into the Score type. 
                // Currently setting MG and EG exactly the same.
                // Later, you can differentiate them (e.g., King towards center in EG).
                psq[pc][s] = make_score(table_value, table_value);
            }
        }
    }
}

} // namespace PSQT
} // namespace Stockfish
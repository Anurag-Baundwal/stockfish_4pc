/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Piece-Square Table Implementation
*/

#include "psqt.h"

#include <algorithm>

#include "bitboard.h"
#include "types.h"
#include "tune.h" // Included for tuning

namespace Stockfish {

#define S(mg, eg) make_score(mg, eg)

namespace PSQT {

// Make these arrays non-const to allow SPSA/Texel tuning. 
// They are 14x7 since the lateral coordinate is mirrored.
Score KnightBonus[14][7] = {
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) }
};

Score BishopBonus[14][7] = {
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) }
};

Score RookBonus[14][7] = {
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) }
};

Score QueenBonus[14][7] = {
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) }
};

Score KingBonus[14][7] = {
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) }
};

// Pawn (asymmetric distribution requires the full 14 files)
Score PawnBonus[14][14] = { 
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) },
  { S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0), S(0,0) }
};

Score psq[PIECE_NB][SQUARE_NB];

// Helper to access the correct bonus array
Score get_bonus(PieceType pt, int depth, int file, int mirroredFile) {
    switch (pt) {
        case PAWN:   return PawnBonus[depth][file];
        case KNIGHT: return KnightBonus[depth][mirroredFile];
        case BISHOP: return BishopBonus[depth][mirroredFile];
        case ROOK:   return RookBonus[depth][mirroredFile];
        case QUEEN:  return QueenBonus[depth][mirroredFile];
        case KING:   return KingBonus[depth][mirroredFile];
        default:     return SCORE_ZERO;
    }
}

// PSQT::init() initializes piece-square tables. Called once at startup, and automatically 
// acts as a callback during SPSA tuning whenever a piece-square option value is modified.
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

                psq[pc][sq] = get_bonus(pieceType, depth, file, mirroredFile);
            }
        }
    }
}

} // namespace PSQT

// Register the arrays for SPSA tuning. The arrays are recursively unfolded by `tune.h`. 
// Because the arrays use `Score`, the macros will correctly register `...Mg` and `...Eg` UCI options.
TUNE(SetRange(-500, 500), PSQT::KnightBonus, PSQT::BishopBonus, PSQT::RookBonus, PSQT::QueenBonus, PSQT::KingBonus, PSQT::PawnBonus, PSQT::init);

#undef S

} // namespace Stockfish

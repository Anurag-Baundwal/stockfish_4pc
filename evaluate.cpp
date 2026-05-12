/*
  Stockfish 4PC - Evaluation Implementation
*/

#include "evaluate.h"
#include "position.h"
#include "types.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace Stockfish {

namespace Trace {

  enum Tracing { NO_TRACE, TRACE };
  enum Term { MATERIAL, MOBILITY, PAWN_ADV, TOTAL, TERM_NB };

  // Trace scores are stored as raw values per color
  Value scores[TERM_NB][COLOR_NB];

  static void add(int idx, Color c, Value s) {
      scores[idx][c] = s;
  }

  static double to_cp(Value v) { 
      return static_cast<double>(v) / PawnValueMg; 
  }

} // namespace Trace

using namespace Trace;

namespace {

  #define S(mg, eg) make_score(mg, eg)

  // MobilityBonus[PieceType-2][attacked] contains bonuses for middle and end game,
  // indexed by piece type and number of attacked squares in the mobility area.
  // Padded up to the limits of 8x8 chess. We safely cap the max limit for the 16x16 board.
  constexpr Score MobilityBonus[4][32] = {
    { S(-62,-81), S(-53,-56), S(-12,-30), S( -4,-14), S(  3,  8), S( 13, 15), // Knights
      S( 22, 23), S( 28, 27), S( 33, 33) },
    { S(-48,-59), S(-20,-23), S( 16, -3), S( 26, 13), S( 38, 24), S( 51, 42), // Bishops
      S( 55, 54), S( 63, 57), S( 63, 65), S( 68, 73), S( 81, 78), S( 81, 86),
      S( 91, 88), S( 98, 97) },
    { S(-58,-76), S(-27,-18), S(-15, 28), S(-10, 55), S( -5, 69), S( -2, 82), // Rooks
      S(  9,112), S( 16,118), S( 30,132), S( 29,142), S( 32,155), S( 38,165),
      S( 46,166), S( 48,169), S( 58,171) },
    { S(-39,-36), S(-21,-15), S(  3,  8), S(  3, 18), S( 14, 34), S( 22, 54), // Queens
      S( 28, 61), S( 41, 73), S( 43, 79), S( 48, 92), S( 56, 94), S( 60,104),
      S( 60,113), S( 66,120), S( 67,123), S( 70,126), S( 71,133), S( 73,136),
      S( 79,140), S( 88,143), S( 88,148), S( 99,166), S(102,170), S(102,175),
      S(106,184), S(109,191), S(113,206), S(116,212) }
  };

  // PawnAdvancementBonus[relative_rank] contains bonuses for pawn advancement.
  // In 4PC, pawns start at relative rank 1 and promote at relative rank 10.
  // This acts as a simplified 1D Piece-Square Table to encourage pushing pawns.
  constexpr Score PawnAdvancementBonus[16] = {
      S(  0,   0), // 0
      S(  0,   0), // 1 (Start rank)
      S(  3, -10), // 2
      S( 12,  -5), // 3
      S( 25,   0), // 4
      S( 35,   5), // 5
      S( 25,  10), // 6
      S( 15,  20), // 7
      S(  5,  30), // 8
      S( -5,  40), // 9 (1 step from promotion)
      S(  0,   0), // 10
      S(  0,   0), S(  0,   0), S(  0,   0), S(  0,   0), S(  0,   0)
  };

  inline Score mobility_bonus(PieceType pt, int mob) {
      // Cap the mobility to the maximum limit of the bonus table
      const int max_idx[] = {8, 13, 14, 27};
      return MobilityBonus[pt - KNIGHT][std::min(mob, max_idx[pt - KNIGHT])];
  }

  #undef S

  // Helper to shift a bitboard backward relative to the color's orientation
  inline Bitboard shift_down(Color c, const Bitboard& b) {
      switch(c) {
          case RED:    return shift<SOUTH>(b);
          case BLUE:   return shift<WEST>(b);
          case YELLOW: return shift<NORTH>(b);
          case GREEN:  return shift<EAST>(b);
          default:     return Bitboard::zero();
      }
  }

  // Evaluation class computes and stores attacks tables and other working data
  template<Tracing T>
  class Evaluation {

  public:
    Evaluation() = delete;
    explicit Evaluation(const Position& p) : pos(p) {
        // Initialize occupancy and pawn attacks
        occ = pos.pieces();
        for (int c = 0; c < COLOR_NB; ++c)
            pawnAttacks[c] = pos.attacks_by<PAWN>(Color(c));
    }
    Evaluation& operator=(const Evaluation&) = delete;
    
    Value value();

  private:
    const Position& pos;
    Bitboard occ;
    Bitboard pawnAttacks[COLOR_NB];
  };

  // Evaluation::value() is the main function of the class. It computes the various
  // parts of the evaluation and returns the value of the position.
  template<Tracing T>
  Value Evaluation<T>::value() {

    Score mobility[COLOR_NB] = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
    Score pawnAdv[COLOR_NB]  = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
    Bitboard mobilityArea[COLOR_NB];

    // Initialize mobility area bitboards for all colors
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Team enemies = ~team_of(us);
        
        Bitboard enemyPawnAttacks = (enemies == TEAM_RED_YELLOW) 
                                    ? (pawnAttacks[RED]  | pawnAttacks[YELLOW])
                                    : (pawnAttacks[BLUE] | pawnAttacks[GREEN]);

        Bitboard blocked = pos.pieces(us, PAWN) & shift_down(us, occ);
        
        // Squares occupied by blocked pawns, our king or queen, our king's blockers,
        // or controlled by enemy pawns are excluded from the mobility area.
        mobilityArea[us] = ~(blocked | pos.pieces(us, KING) | pos.pieces(us, QUEEN) 
                             | pos.blockers_for_king(us) | enemyPawnAttacks);
    }

    // Compute mobility for all pieces
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Square ksq = (pos.count<KING>(us) == 1) ? pos.square<KING>(us) : SQ_NONE;
        Bitboard blockers = pos.blockers_for_king(us);

        // Knights
        Bitboard knights = pos.pieces(us, KNIGHT);
        while (knights) {
            Square s = pop_lsb(knights);
            Bitboard b = attacks_bb<KNIGHT>(s, occ);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(KNIGHT, popcount(b & mobilityArea[us]));
        }

        // Bishops
        // Find attacked squares, including x-ray attacks through queens
        Bitboard bishops = pos.pieces(us, BISHOP);
        Bitboard occNoQueens = occ ^ pos.pieces(QUEEN);
        while (bishops) {
            Square s = pop_lsb(bishops);
            Bitboard b = attacks_bb<BISHOP>(s, occNoQueens);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(BISHOP, popcount(b & mobilityArea[us]));
        }

        // Rooks
        // Find attacked squares, including x-ray attacks through queens and rooks
        Bitboard rooks = pos.pieces(us, ROOK);
        Bitboard occXray = occ ^ pos.pieces(QUEEN) ^ pos.pieces(us, ROOK);
        while (rooks) {
            Square s = pop_lsb(rooks);
            Bitboard b = attacks_bb<ROOK>(s, occXray);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(ROOK, popcount(b & mobilityArea[us]));
        }

        // Queens
        Bitboard queens = pos.pieces(us, QUEEN);
        while (queens) {
            Square s = pop_lsb(queens);
            Bitboard b = attacks_bb<QUEEN>(s, occ);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(QUEEN, popcount(b & mobilityArea[us]));
        }

        // Pawns (Advancement)
        Bitboard pawns = pos.pieces(us, PAWN);
        while (pawns) {
            Square s = pop_lsb(pawns);
            int rr = relative_rank(us, s);
            
            pawnAdv[us] += PawnAdvancementBonus[rr];

            // Penalty if the pawn's path is blocked by any piece
            if (pos.pieces() & (s + pawn_push(us)))
                pawnAdv[us] -= make_score(16, 12); 
        }
    }

    Value teamMg = VALUE_ZERO;
    Value teamEg = VALUE_ZERO;
    Value enemyMg = VALUE_ZERO;
    Value enemyEg = VALUE_ZERO;

    Color stm = pos.side_to_move();
    Team usTeam = team_of(stm);

    // 1. Calculate material and mobility for all colors
    for (int c = 0; c < COLOR_NB; ++c) {
        Color col = Color(c);
        
        // Calculate MG/EG material explicitly to support tapered evaluation
        Value matMg = pos.non_pawn_material(col) + pos.count<PAWN>(col) * PawnValueMg;
        Value matEg = pos.count<KNIGHT>(col) * KnightValueEg
                    + pos.count<BISHOP>(col) * BishopValueEg
                    + pos.count<ROOK>(col)   * RookValueEg
                    + pos.count<QUEEN>(col)  * QueenValueEg
                    + pos.count<PAWN>(col)   * PawnValueEg;

        Value mobMg = mg_value(mobility[col]);
        Value mobEg = eg_value(mobility[col]);
        Value advMg = mg_value(pawnAdv[col]);
        Value advEg = eg_value(pawnAdv[col]);

        Value colMg = matMg + mobMg + advMg;
        Value colEg = matEg + mobEg + advEg;

        if constexpr (T) {
            Trace::add(MATERIAL, col, matMg);
            Trace::add(MOBILITY, col, mobMg);
            Trace::add(PAWN_ADV, col, advMg);
        }

        // Add to the score if it belongs to our team, otherwise subtract
        // We use pure 32-bit Value additions instead of `Score` additions here to prevent 
        // 4PC's massive team material sums from overflowing the packed 16-bit integers
        if (team_of(col) == usTeam) {
            teamMg += colMg;
            teamEg += colEg;
        } else {
            enemyMg += colMg;
            enemyEg += colEg;
        }
    }

    // 2. Game Phase Interpolation
    // Map total non-pawn material into [0, 128] phase range.
    // 4PC: Limits are scaled by 2 to account for the additional players.
    const Value totalNonPawnMat = pos.non_pawn_material();
    constexpr Value MidgameLimit = Value(30516); // 15258 * 2
    constexpr Value EndgameLimit = Value(7830);  // 3915 * 2

    int phase = totalNonPawnMat >= MidgameLimit ? 128
              : totalNonPawnMat <= EndgameLimit ? 0
              : ((totalNonPawnMat - EndgameLimit) * 128) / (MidgameLimit - EndgameLimit);

    Value totalMg = teamMg - enemyMg;
    Value totalEg = teamEg - enemyEg;
    Value v = (totalMg * phase + totalEg * (128 - phase)) / 128;

    // 3. Add tempo bonus for the side to move
    v += Eval::Tempo;

    if constexpr (T) {
        Trace::add(TOTAL, stm, v);
    }

    // 4. Guarantee evaluation stays within the non-mate bounds
    v = std::clamp(v, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);

    return v;
  }

} // namespace


namespace Eval {

/// evaluate() is the evaluator for the outer world. It returns a static
/// evaluation of the position from the point of view of the side to move.

Value evaluate(const Position& pos) {
    // static evaluation is generatlly not called when in check.
    assert(!pos.checkers());

    return Evaluation<NO_TRACE>(pos).value();
}


/// trace() is like evaluate(), but instead of returning a value, it returns
/// a string (suitable for outputting to stdout) that contains the detailed
/// descriptions and values of each evaluation term. Useful for debugging.

std::string trace(const Position& pos) {

    if (pos.checkers())
        return "Final evaluation: none (in check)";

    std::memset(scores, 0, sizeof(scores));

    // Side to move point of view
    Value v = Evaluation<TRACE>(pos).value();

    std::stringstream ss;
    ss << std::showpoint << std::noshowpos << std::fixed << std::setprecision(2);

    ss << " Contributing terms for the evaluation:\n"
       << "+------------+--------+--------+--------+--------+\n"
       << "|    Term    |   Red  |  Blue  | Yellow |  Green |\n"
       << "+------------+--------+--------+--------+--------+\n"
       << "|   Material | " 
       << std::setw(6) << to_cp(scores[MATERIAL][RED]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][GREEN]) << " |\n"
       << "|   Mobility | " 
       << std::setw(6) << to_cp(scores[MOBILITY][RED]) << " | "
       << std::setw(6) << to_cp(scores[MOBILITY][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[MOBILITY][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[MOBILITY][GREEN]) << " |\n"
       << "|   Pawn Adv | " 
       << std::setw(6) << to_cp(scores[PAWN_ADV][RED]) << " | "
       << std::setw(6) << to_cp(scores[PAWN_ADV][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[PAWN_ADV][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[PAWN_ADV][GREEN]) << " |\n"
       << "+------------+--------+--------+--------+--------+\n";

    ss << "\nFinal evaluation       " << to_cp(v) << " (from side to move: ";
    
    switch (pos.side_to_move()) {
        case RED:    ss << "Red"; break;
        case BLUE:   ss << "Blue"; break;
        case YELLOW: ss << "Yellow"; break;
        case GREEN:  ss << "Green"; break;
        default:     ss << "Unknown"; break;
    }
    ss << ")\n";

    return ss.str();
}

} // namespace Eval
} // namespace Stockfish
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
  enum Term {
      // Indices 0-7 are reserved for PieceType values (such as KING = 6)
      MATERIAL = 8,
      MOBILITY,
      KING_SAFETY, // Renamed from KING to KING_SAFETY to avoid ambiguity with PieceType::KING
      TOTAL,
      TERM_NB
  };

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

  // RookOnFile[semiopen/open] contains bonuses for each rook on a semi-open file 
  // (no pawn of our color) or an open file (no pawns at all).
  constexpr Score RookOnFile[] = { S(32, 6), S(71, 38) };

  // KingAttackWeights contains evaluation weights for attackers by piece type
  constexpr int KingAttackWeights[PIECE_TYPE_NB] = { 0, 0, 81, 52, 44, 10 };

  // KingProtector penalty
  constexpr Score KingProtector = S(7, 8);

  // 4PC Teammate starting territory masks. Used to ignore pawns at the 
  // far end of the board when calculating Open File bonuses.
  const Bitboard RedZoneBB    = Bitboard(0xFFFFFFFFFFFF0000ULL, 0, 0, 0); // Ranks 1-3
  const Bitboard YellowZoneBB = Bitboard(0, 0, 0, 0x0000FFFFFFFFFFFFULL); // Ranks 12-14
  const Bitboard BlueZoneBB   = Bitboard(0x000E000E000E000EULL, 0x000E000E000E000EULL, 0x000E000E000E000EULL, 0x000E000E000E000EULL);
  const Bitboard GreenZoneBB  = Bitboard(0x7000700070007000ULL, 0x7000700070007000ULL, 0x7000700070007000ULL, 0x7000700070007000ULL);

  const Bitboard PartnerDeadZone[COLOR_NB] = { YellowZoneBB, GreenZoneBB, RedZoneBB, BlueZoneBB };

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
    Score kingSafety[COLOR_NB] = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
    Bitboard mobilityArea[COLOR_NB];

    // King Safety and Attack Map variables
    Bitboard kingRing[COLOR_NB];
    int kingAttackersCount[COLOR_NB] = {0};
    int kingAttackWeight[COLOR_NB] = {0};
    int kingAttacksCount[COLOR_NB] = {0};
    bool attackedByColor[COLOR_NB][COLOR_NB] = {{false}};

    Bitboard attackedBy[COLOR_NB][PIECE_TYPE_NB];
    Bitboard attackedBy2[COLOR_NB];

    // Initialize mobility area bitboards and king rings for all colors
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;
        
        Bitboard enemyPawnAttacks = pawnAttacks[e1] | pawnAttacks[e2];

        // Clean arrays initialization
        attackedBy[us][PAWN]       = pawnAttacks[us];
        attackedBy[us][KNIGHT]     = Bitboard::zero();
        attackedBy[us][BISHOP]     = Bitboard::zero();
        attackedBy[us][ROOK]       = Bitboard::zero();
        attackedBy[us][QUEEN]      = Bitboard::zero();
        attackedBy[us][KING]       = Bitboard::zero();
        attackedBy[us][ALL_PIECES] = pawnAttacks[us];
        attackedBy2[us]            = Bitboard::zero();

        Bitboard blocked = pos.pieces(us, PAWN) & shift_down(us, occ);
        
        // Squares occupied by blocked pawns, our king or queen, our king's blockers,
        // or controlled by enemy pawns are excluded from the mobility area.
        mobilityArea[us] = ~(blocked | pos.pieces(us, KING) | pos.pieces(us, QUEEN) 
                             | pos.blockers_for_king(us) | enemyPawnAttacks);

        // Define the virtual King Ring (the king square plus adjacent squares)
        if (pos.count<KING>(us) == 1) {
            Square ksq = pos.square<KING>(us);
            kingRing[us] = PseudoAttacks[KING][ksq] | square_bb(ksq);

            attackedBy[us][KING] = PseudoAttacks[KING][ksq];
            attackedBy[us][ALL_PIECES] |= attackedBy[us][KING];

            // Register initial pawn attackers to the King Ring
            Bitboard initPawnAttacks = kingRing[us] & enemyPawnAttacks;
            if (!initPawnAttacks.is_zero()) {
                kingAttackersCount[us] += popcount(initPawnAttacks);
            }
            if (!(kingRing[us] & pawnAttacks[e1]).is_zero()) {
                attackedByColor[us][e1] = true;
            }
            if (!(kingRing[us] & pawnAttacks[e2]).is_zero()) {
                attackedByColor[us][e2] = true;
            }
        } else {
            kingRing[us] = Bitboard::zero();
        }
    }

    // Compute mobility and king danger for all pieces
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Square ksq = (pos.count<KING>(us) == 1) ? pos.square<KING>(us) : SQ_NONE;
        Bitboard blockers = pos.blockers_for_king(us);

        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;

        auto update_king_attacks = [&](const Bitboard& b, PieceType pt) {
            int weight = KingAttackWeights[pt];

            Bitboard att1 = b & kingRing[e1];
            if (!att1.is_zero()) { // Quick conversion to avoid popcount if empty
                kingAttackersCount[e1]++;
                kingAttackWeight[e1] += weight;
                kingAttacksCount[e1] += popcount(att1);
                attackedByColor[e1][us] = true;
            }

            Bitboard att2 = b & kingRing[e2];
            if (!att2.is_zero()) {
                kingAttackersCount[e2]++;
                kingAttackWeight[e2] += weight;
                kingAttacksCount[e2] += popcount(att2);
                attackedByColor[e2][us] = true;
            }
        };

        // Knights
        Bitboard knights = pos.pieces(us, KNIGHT);
        while (knights) {
            Square s = pop_lsb(knights);
            Bitboard b = attacks_bb<KNIGHT>(s, occ);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(KNIGHT, popcount(b & mobilityArea[us]));
            update_king_attacks(b, KNIGHT);

            // Accumulate attack maps
            attackedBy2[us] |= attackedBy[us][ALL_PIECES] & b;
            attackedBy[us][ALL_PIECES] |= b;
            attackedBy[us][KNIGHT] |= b;

            // King Protector penalty
            if (ksq != SQ_NONE) {
                mobility[us] -= KingProtector * distance(s, ksq);
            }
        }

        // Bishops
        Bitboard bishops = pos.pieces(us, BISHOP);
        Bitboard occNoQueens = occ ^ pos.pieces(QUEEN);
        while (bishops) {
            Square s = pop_lsb(bishops);
            Bitboard b = attacks_bb<BISHOP>(s, occNoQueens);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(BISHOP, popcount(b & mobilityArea[us]));
            update_king_attacks(b, BISHOP);

            attackedBy2[us] |= attackedBy[us][ALL_PIECES] & b;
            attackedBy[us][ALL_PIECES] |= b;
            attackedBy[us][BISHOP] |= b;

            if (ksq != SQ_NONE) {
                mobility[us] -= KingProtector * distance(s, ksq);
            }
        }

        // Rooks
        Bitboard rooks = pos.pieces(us, ROOK);
        Bitboard occXray = occ ^ pos.pieces(QUEEN) ^ pos.pieces(us, ROOK);
        while (rooks) {
            Square s = pop_lsb(rooks);
            Bitboard b = attacks_bb<ROOK>(s, occXray);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(ROOK, popcount(b & mobilityArea[us]));
            update_king_attacks(b, ROOK);

            attackedBy2[us] |= attackedBy[us][ALL_PIECES] & b;
            attackedBy[us][ALL_PIECES] |= b;
            attackedBy[us][ROOK] |= b;

            // Rook on open or semi-open file bonus
            Bitboard fileBB = (us == RED || us == YELLOW) 
                            ? (RayAttacks[s][D_N] | RayAttacks[s][D_S])
                            : (RayAttacks[s][D_E] | RayAttacks[s][D_W]);

            if ((pos.pieces(us, PAWN) & fileBB).is_zero()) {
                bool open = (pos.pieces(PAWN) & fileBB & ~PartnerDeadZone[us]).is_zero();
                mobility[us] += RookOnFile[open];
            }
        }

        // Queens
        Bitboard queens = pos.pieces(us, QUEEN);
        while (queens) {
            Square s = pop_lsb(queens);
            Bitboard b = attacks_bb<QUEEN>(s, occ);
            
            if (ksq != SQ_NONE && blockers.test(s)) b &= line_bb(ksq, s);
            
            mobility[us] += mobility_bonus(QUEEN, popcount(b & mobilityArea[us]));
            update_king_attacks(b, QUEEN);

            attackedBy2[us] |= attackedBy[us][ALL_PIECES] & b;
            attackedBy[us][ALL_PIECES] |= b;
            attackedBy[us][QUEEN] |= b;
        }
    }

    // Evaluate King Danger for each active player
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        if (pos.count<KING>(us) != 1) continue;

        Square ksq = pos.square<KING>(us);

        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;
        Color partner = (us == RED) ? YELLOW : (us == YELLOW) ? RED : (us == BLUE) ? GREEN : BLUE;

        bool opponent_has_queen = pos.count<QUEEN>(e1) > 0 || pos.count<QUEEN>(e2) > 0;

        int danger = kingAttackersCount[us] * kingAttackWeight[us] + 69 * kingAttacksCount[us];

        // 1. Multiple Attacking Colors Penalty
        if (attackedByColor[us][e1] && attackedByColor[us][e2]) {
            danger += 150; // Extra flat penalty if coordinated by both enemies
        }

        // 2. Weak and Undefended Squares in King Ring
        Bitboard attackedByEnemies = attackedBy[e1][ALL_PIECES] | attackedBy[e2][ALL_PIECES];
        Bitboard enemiesInKingRing = kingRing[us] & attackedByEnemies;

        Bitboard weak = Bitboard::zero();
        Bitboard undefended = Bitboard::zero();
        Bitboard attackedByEnemies2 = Bitboard::zero();
        Bitboard defendedByTeam = Bitboard::zero();
        
        bool ringEvaluated = false;

        // Only evaluate complex weakness combinations if there's any active enemy threats in the ring
        if (!enemiesInKingRing.is_zero()) {
            attackedByEnemies2 = attackedBy2[e1] | attackedBy2[e2] | (attackedBy[e1][ALL_PIECES] & attackedBy[e2][ALL_PIECES]);
            defendedByTeam = attackedBy[us][ALL_PIECES] | attackedBy[partner][ALL_PIECES];
            Bitboard defendedByTeam2 = attackedBy2[us] | attackedBy2[partner] | (attackedBy[us][ALL_PIECES] & attackedBy[partner][ALL_PIECES]);
            ringEvaluated = true;

            weak = enemiesInKingRing & ~defendedByTeam2;
            undefended = enemiesInKingRing & ~defendedByTeam;

            if (!weak.is_zero()) danger += 80 * popcount(weak);
            if (!undefended.is_zero()) danger += 100 * popcount(undefended);
        }

        // 3. Slider Ray Threats (Safe/Unsafe Checks Evaluation)
        Bitboard occNoOurQueens = occ ^ pos.pieces(us, QUEEN) ^ pos.pieces(partner, QUEEN);
        Bitboard b1 = attacks_bb<ROOK>(ksq, occNoOurQueens);
        Bitboard b2 = attacks_bb<BISHOP>(ksq, occNoOurQueens);

        Bitboard enemyRookAttacks = attackedBy[e1][ROOK] | attackedBy[e2][ROOK];
        Bitboard enemyBishopAttacks = attackedBy[e1][BISHOP] | attackedBy[e2][BISHOP];
        Bitboard enemyQueenAttacks = attackedBy[e1][QUEEN] | attackedBy[e2][QUEEN];
        Bitboard enemyKnightAttacks = attackedBy[e1][KNIGHT] | attackedBy[e2][KNIGHT];

        Bitboard potentialRook = b1 & enemyRookAttacks;
        Bitboard potentialBishop = b2 & enemyBishopAttacks;
        Bitboard potentialQueen = (b1 | b2) & enemyQueenAttacks;
        Bitboard potentialKnight = PseudoAttacks[KNIGHT][ksq] & enemyKnightAttacks;

        // Completely skip expensive safe check masks if there are zero attackers that could even deliver a check
        if (!potentialRook.is_zero() || !potentialBishop.is_zero() || !potentialQueen.is_zero() || !potentialKnight.is_zero()) {
            Bitboard unsafeChecks = Bitboard::zero();
            Bitboard safe = ~pos.pieces(enemies);
            
            if (!ringEvaluated) {
                defendedByTeam = attackedBy[us][ALL_PIECES] | attackedBy[partner][ALL_PIECES];
                safe &= ~defendedByTeam;
            } else {
                safe &= ~defendedByTeam | (weak & attackedByEnemies2);
            }

            Bitboard rookChecks = potentialRook & safe;
            if (!rookChecks.is_zero()) {
                danger += 1080;
            } else {
                unsafeChecks |= potentialRook;
            }

            Bitboard queenChecks = potentialQueen & safe 
                                 & ~attackedBy[us][QUEEN] & ~attackedBy[partner][QUEEN] 
                                 & ~rookChecks;
            if (!queenChecks.is_zero()) {
                danger += 780;
            }

            Bitboard bishopChecks = potentialBishop & safe & ~queenChecks;
            if (!bishopChecks.is_zero()) {
                danger += 635;
            } else {
                unsafeChecks |= potentialBishop;
            }

            if (!(potentialKnight & safe).is_zero()) {
                danger += 790;
            } else {
                unsafeChecks |= potentialKnight;
            }

            if (!unsafeChecks.is_zero()) danger += 148 * popcount(unsafeChecks);
        }

        // 4. Lightweight Pawn Shield Evaluation
        Direction Up = pawn_push(us);
        Direction Left = (us == RED) ? NORTH_WEST : (us == BLUE) ? NORTH_EAST : (us == YELLOW) ? SOUTH_EAST : SOUTH_WEST;
        Direction Right = (us == RED) ? NORTH_EAST : (us == BLUE) ? SOUTH_EAST : (us == YELLOW) ? SOUTH_WEST : NORTH_WEST;

        auto has_friendly_pawn = [&](Square sq) {
            return is_ok(sq) && pos.pieces(us, PAWN).test(sq);
        };

        int shield_count = has_friendly_pawn(Square(ksq + Up)) 
                         + has_friendly_pawn(Square(ksq + Up + Left)) 
                         + has_friendly_pawn(Square(ksq + Up + Right));

        if (opponent_has_queen) {
            if (shield_count == 0)      danger += 120; // Complete lack of pawn shelter
            else if (shield_count == 1) danger += 40;  // Weak pawn shelter
        }

        // Scale down danger dynamically if no enemy queen is present on the board
        danger -= 873 * !opponent_has_queen;

        if (danger > 100) {
            int penalty = danger * danger / 4096;
            penalty = std::min(penalty, 1000); // Cap extreme bounds

            // Taper the safety penalty as the game state approaches an endgame
            kingSafety[us] = make_score(-penalty, -penalty / 16);
        }
    }

    Value teamMg = VALUE_ZERO;
    Value teamEg = VALUE_ZERO;
    Value enemyMg = VALUE_ZERO;
    Value enemyEg = VALUE_ZERO;

    Color stm = pos.side_to_move();
    Team usTeam = team_of(stm);

    // 1. Calculate material, mobility, and safety for all colors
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

        Value safeMg = mg_value(kingSafety[col]);
        Value safeEg = eg_value(kingSafety[col]);

        Value colMg = matMg + mobMg + safeMg;
        Value colEg = matEg + mobEg + safeEg;

        if constexpr (T) {
            Trace::add(MATERIAL, col, matMg);
            Trace::add(MOBILITY, col, mobMg);
            Trace::add(KING_SAFETY, col, safeMg);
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
    // static evaluation is generally not called when in check.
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
       << "| King Safety| " 
       << std::setw(6) << to_cp(scores[KING_SAFETY][RED]) << " | "
       << std::setw(6) << to_cp(scores[KING_SAFETY][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[KING_SAFETY][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[KING_SAFETY][GREEN]) << " |\n"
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
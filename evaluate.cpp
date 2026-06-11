/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Implementation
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
      THREAT,
      PASSED,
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

  // King Protector penalty
  constexpr Score KingProtector = S(7, 8);

  // Penalty for a King being in check
  constexpr Score KingInCheckPenalty = S(250, 40);

  // ThreatByMinor/ByRook[attacked PieceType] contains bonuses according to
  // which piece type attacks which one.
  constexpr Score ThreatByMinor[PIECE_TYPE_NB] = {
    S(0, 0), S(6, 32), S(59, 41), S(79, 56), S(90, 119), S(79, 161), S(0, 0), S(0, 0)
  };

  constexpr Score ThreatByRook[PIECE_TYPE_NB] = {
    S(0, 0), S(3, 44), S(38, 71), S(38, 61), S(0, 38), S(51, 38), S(0, 0), S(0, 0)
  };

  // Hanging pieces bonus
  constexpr Score Hanging = S(69, 36);

  // Pawn Advancement array (Relative Rank 0 to 11)
  constexpr Score PawnAdvancement[12] = {
      S(0, 0), S(0, 0), S(2, 5), S(4, 10), S(6, 15), 
      S(10, 20), S(15, 25), S(20, 30), S(25, 35), S(30, 40), S(0, 0), S(0, 0)
  };

  // Passed Rank Bonus array (Relative Rank 0 to 11)
  constexpr Score PassedRank[12] = {
      S(0, 0), S(0, 0), S(5, 15), S(10, 25), S(20, 35), 
      S(35, 55), S(60, 80), S(100, 120), S(160, 170), S(250, 260), S(0, 0), S(0, 0)
  };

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
    Score threats[COLOR_NB] = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
    Score pawnScore[COLOR_NB] = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
    Bitboard mobilityArea[COLOR_NB];

    // King Safety and Attack Map variables
    Bitboard kingRing[COLOR_NB];
    int kingAttackersCount[COLOR_NB] = {0};
    int kingAttackWeight[COLOR_NB] = {0};
    int kingAttacksCount[COLOR_NB] = {0};
    bool attackedByColor[COLOR_NB][COLOR_NB] = {{false}};

    Bitboard attackedBy[COLOR_NB];
    Bitboard attackedBy2[COLOR_NB];
    Bitboard attackedByRooks[COLOR_NB];
    Bitboard attackedByBishops[COLOR_NB];
    Bitboard attackedByKnights[COLOR_NB];
    Bitboard attackedByQueens[COLOR_NB];

    // Initialize mobility area bitboards and king rings for all colors
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;
        
        Bitboard enemyPawnAttacks = pawnAttacks[e1] | pawnAttacks[e2];

        // Initialize attack maps with pawn attacks
        attackedBy[us] = pawnAttacks[us];
        attackedBy2[us] = Bitboard::zero();
        attackedByRooks[us] = Bitboard::zero();
        attackedByBishops[us] = Bitboard::zero();
        attackedByKnights[us] = Bitboard::zero();
        attackedByQueens[us] = Bitboard::zero();

        Bitboard blocked = pos.pieces(us, PAWN) & shift_down(us, occ);
        
        // Squares occupied by blocked pawns, our king or queen, our king's blockers,
        // or controlled by enemy pawns are excluded from the mobility area.
        mobilityArea[us] = ~(blocked | pos.pieces(us, KING) | pos.pieces(us, QUEEN) 
                             | pos.blockers_for_king(us) | enemyPawnAttacks);

        // Define the virtual King Ring (the king square plus adjacent squares)
        if (pos.count<KING>(us) == 1) {
            Square ksq = pos.square<KING>(us);
            kingRing[us] = PseudoAttacks[KING][ksq] | square_bb(ksq);

            // Register initial pawn attackers to the King Ring
            if (kingRing[us] & enemyPawnAttacks) {
                kingAttackersCount[us] += popcount(kingRing[us] & enemyPawnAttacks);
            }
            if (kingRing[us] & pawnAttacks[e1]) {
                attackedByColor[us][e1] = true;
            }
            if (kingRing[us] & pawnAttacks[e2]) {
                attackedByColor[us][e2] = true;
            }
        } else {
            kingRing[us] = Bitboard::zero();
        }
    }

    // Helper lambda to track attacks by minor and major pieces against enemy king rings
    auto update_king_attacks = [&](Color us, const Bitboard& b, PieceType pt) {
        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;

        int weight = KingAttackWeights[pt];

        Bitboard att1 = b & kingRing[e1];
        if (att1) {
            kingAttackersCount[e1]++;
            kingAttackWeight[e1] += weight;
            kingAttacksCount[e1] += popcount(att1);
            attackedByColor[e1][us] = true;
        }

        Bitboard att2 = b & kingRing[e2];
        if (att2) {
            kingAttackersCount[e2]++;
            kingAttackWeight[e2] += weight;
            kingAttacksCount[e2] += popcount(att2);
            attackedByColor[e2][us] = true;
        }
    };

    // Compute mobility and king danger for all non-pawn pieces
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
            update_king_attacks(us, b, KNIGHT);

            // Accumulate attack maps
            attackedBy2[us] |= attackedBy[us] & b;
            attackedBy[us] |= b;
            attackedByKnights[us] |= b;

            // King Protector penalty
            if (ksq != SQ_NONE) {
                int dist = distance(s, ksq);
                mobility[us] -= KingProtector * dist;
            }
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
            update_king_attacks(us, b, BISHOP);

            // Accumulate attack maps
            attackedBy2[us] |= attackedBy[us] & b;
            attackedBy[us] |= b;
            attackedByBishops[us] |= b;

            // King Protector penalty
            if (ksq != SQ_NONE) {
                int dist = distance(s, ksq);
                mobility[us] -= KingProtector * dist;
            }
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
            update_king_attacks(us, b, ROOK);

            // Accumulate attack maps
            attackedBy2[us] |= attackedBy[us] & b;
            attackedBy[us] |= b;
            attackedByRooks[us] |= b;

            // Rook on open or semi-open file bonus
            // In 4PC, Red/Yellow files are vertical, Blue/Green are horizontal.
            Bitboard fileBB = (us == RED || us == YELLOW) 
                            ? (RayAttacks[s][D_N] | RayAttacks[s][D_S])
                            : (RayAttacks[s][D_E] | RayAttacks[s][D_W]);

            // Semi-open: Rook's own color has no pawns on this line. 
            // We ignore the teammate here so the bonus triggers even if the partner is blocked.
            if ((pos.pieces(us, PAWN) & fileBB).is_zero()) {
                // Open: No pawns of any color on this line, ignoring the partner's 
                // home territory where their pawns are likely not blocking us.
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
            update_king_attacks(us, b, QUEEN);

            // Accumulate attack maps
            attackedBy2[us] |= attackedBy[us] & b;
            attackedBy[us] |= b;
            attackedByQueens[us] |= b;
        }
    }

    // Evaluate pawns and passed pawns
    // Processed after the piece loop to utilize fully populated attack bitboards
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;
        Color partner = (us == RED) ? YELLOW : (us == YELLOW) ? RED : (us == BLUE) ? GREEN : BLUE;
        
        Bitboard enemyAttacks = attackedBy[e1] | attackedBy[e2];
        Bitboard teamDefenses = attackedBy[us] | attackedBy[partner];
        Bitboard enemyPawns = pos.pieces(e1, PAWN) | pos.pieces(e2, PAWN);

        Bitboard pawns = pos.pieces(us, PAWN);
        int forward_dir = (us == RED) ? D_N : (us == BLUE) ? D_E : (us == YELLOW) ? D_S : D_W;
        
        // Exclude the partner's far dead zone from promotion path evaluations
        Bitboard activePathMask = ~PartnerDeadZone[us];

        while (pawns) {
            Square s = pop_lsb(pawns);
            Rank r = relative_rank(us, s);
            int r_idx = std::clamp((int)r, 0, 11);
            
            // 1. Basic advancement bonus
            pawnScore[us] += PawnAdvancement[r_idx];

            // 2. Passed pawn bonus
            // The ray stops at the promotion rank due to activePathMask.
            Bitboard forward_ray = RayAttacks[s][forward_dir] & activePathMask;
            
            // Blocked by a teammate pawn that has advanced into the active 8x8 area,
            // or an enemy pawn in the same file blocking the path?
            if (forward_ray & pos.pieces(PAWN)) continue;

            // Passed / Advanced evaluation
            if (r >= 3) {
                // Determine if it's a true passed pawn by checking adjacent files ahead
                Bitboard adjacent_rays = (us == RED || us == YELLOW) 
                                       ? (shift<WEST>(forward_ray) | shift<EAST>(forward_ray))
                                       : (shift<NORTH>(forward_ray) | shift<SOUTH>(forward_ray));
                
                bool is_passed = ((forward_ray | adjacent_rays) & enemyPawns).is_zero();

                Score bonus = PassedRank[r_idx];

                // If an enemy pawn is adjacent, it is a Candidate Passer, not fully passed.
                // Scale down the base bonus.
                if (!is_passed) {
                    bonus = make_score(mg_value(bonus) / 2, eg_value(bonus) / 2);
                }

                Square blockSq = Square(s + forward_dir);
                Bitboard squaresToQueen = forward_ray; 

                // Safety bounds check
                if (is_ok(blockSq)) {
                    
                    // Apply dynamic bonuses if the pawn is free to advance
                    if (!occ.test(blockSq)) {
                        
                        bool blockSqSafe = !enemyAttacks.test(blockSq);
                        bool pathSafe = (squaresToQueen & enemyAttacks).is_zero();

                        // Calculate safety multiplier
                        int safety = 0;
                        if (pathSafe) {
                            safety = 15;
                        } else if (blockSqSafe) {
                            safety = 5;
                        }

                        // Bonus if the team defends the immediate advance square
                        if (teamDefenses.test(blockSq)) {
                            safety += 3;
                        }

                        // Linear weight multiplier based on relative rank
                        int weight = static_cast<int>(r); 

                        if (safety > 0) {
                            if (is_passed) {
                                bonus += make_score(safety * weight, safety * weight);
                            } else {
                                // Halve the dynamic safety bonus for candidate passers
                                bonus += make_score((safety * weight) / 2, (safety * weight) / 2);
                            }
                        }

                        // King Proximity Dampening for Endgame
                        // A passed pawn is less valuable if an enemy king is standing nearby
                        Square ksq_e1 = pos.count<KING>(e1) == 1 ? pos.square<KING>(e1) : SQ_NONE;
                        Square ksq_e2 = pos.count<KING>(e2) == 1 ? pos.square<KING>(e2) : SQ_NONE;
                        
                        int dist_e1 = (ksq_e1 != SQ_NONE) ? distance(ksq_e1, blockSq) : 99;
                        int dist_e2 = (ksq_e2 != SQ_NONE) ? distance(ksq_e2, blockSq) : 99;
                        int min_enemy_dist = std::min(dist_e1, dist_e2);

                        if (min_enemy_dist <= 3) {
                            // Deduct EG value scaling with how close the enemy king is
                            int penalty = (4 - min_enemy_dist) * weight * 3;
                            bonus -= make_score(0, penalty);
                        }

                    } else {
                        // Penalize pawns that are physically blocked by friendly pieces
                        if (pos.pieces(us).test(blockSq)) {
                            bonus -= make_score(15, 20); 
                        } else if (pos.pieces(partner).test(blockSq)) {
                            bonus -= make_score(5, 10);
                        }
                    }
                }

                pawnScore[us] += bonus;
            }
        }
    }

    // Evaluate threats for each color using the accumulated attack maps
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;

        Bitboard enemyPieces = pos.pieces(e1) | pos.pieces(e2);

        // Defenders of the enemy team (teammates defend each other)
        Bitboard defendedByEnemies = attackedBy[e1] | attackedBy[e2];
        Bitboard defendedByEnemies2 = attackedBy2[e1] | attackedBy2[e2] | (attackedBy[e1] & attackedBy[e2]);

        // Squares strongly protected by the enemy, either because they defend the
        // square with a pawn, or because they defend the square twice and we don't.
        Bitboard stronglyProtected = pawnAttacks[e1] | pawnAttacks[e2]
                                   | (defendedByEnemies2 & ~attackedBy2[us]);

        // Enemies under our attack
        Bitboard attackedEnemies = enemyPieces & attackedBy[us];

        // Enemies not strongly protected and under our attack
        Bitboard weak = attackedEnemies & ~stronglyProtected;

        // Enemies strongly protected and under our attack
        Bitboard defended = attackedEnemies & stronglyProtected;

        // 1. Threat by our pawns on non-pawn enemy pieces (always favorable)
        Bitboard threatenedByPawn = enemyPieces & ~pos.pieces(PAWN) & pawnAttacks[us];
        while (threatenedByPawn) {
            Square s = pop_lsb(threatenedByPawn);
            PieceType pt = type_of(pos.piece_on(s));
            bool isWeak = weak.test(s);
            if (pt == KNIGHT || pt == BISHOP) threats[us] += isWeak ? make_score(64, 48) : make_score(48, 32);
            else if (pt == ROOK)              threats[us] += isWeak ? make_score(96, 64) : make_score(72, 48);
            else if (pt == QUEEN)             threats[us] += isWeak ? make_score(160, 110) : make_score(120, 80);
        }

        // 2. Threats by our minor pieces (Knights/Bishops) on weak enemies and defended non-pawns
        Bitboard defendedNonPawn = defended & ~pos.pieces(PAWN);
        Bitboard threatenedByMinor = (defendedNonPawn | weak) & (attackedByKnights[us] | attackedByBishops[us]);
        while (threatenedByMinor) {
            Square s = pop_lsb(threatenedByMinor);
            PieceType pt = type_of(pos.piece_on(s));
            threats[us] += ThreatByMinor[pt];
        }

        // 3. Threats by our Rooks on weak enemy pieces and defended enemy Queens
        Bitboard threatenedByRook = (weak | (defended & pos.pieces(QUEEN))) & attackedByRooks[us];
        while (threatenedByRook) {
            Square s = pop_lsb(threatenedByRook);
            PieceType pt = type_of(pos.piece_on(s));
            threats[us] += ThreatByRook[pt];
        }

        // 4. Hanging pieces (undefended or doubly attacked but only singly defended)
        Bitboard hangingEnemies = weak & (~defendedByEnemies | (~pos.pieces(PAWN) & attackedBy2[us]));
        threats[us] += Hanging * popcount(hangingEnemies);
    }

    // Evaluate King Danger for each active player
    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        if (pos.count<KING>(us) != 1) continue;

        Square ksq = pos.square<KING>(us);

        Team enemies = ~team_of(us);
        Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;

        bool opponent_has_queen = pos.count<QUEEN>(e1) > 0 || pos.count<QUEEN>(e2) > 0;

        int danger = kingAttackersCount[us] * kingAttackWeight[us] + 69 * kingAttacksCount[us];

        // 1. Multiple Attacking Colors Penalty
        if (attackedByColor[us][e1] && attackedByColor[us][e2]) {
            danger += 150; // Extra flat penalty if coordinated by both enemies
        }

        // 2. Weak and Undefended Squares in King Ring
        Bitboard attackedByEnemies = attackedBy[e1] | attackedBy[e2];
        Bitboard attackedByEnemies2 = attackedBy2[e1] | attackedBy2[e2] | (attackedBy[e1] & attackedBy[e2]);

        Color partner = (us == RED) ? YELLOW : (us == YELLOW) ? RED : (us == BLUE) ? GREEN : BLUE;
        Bitboard defendedByTeam = attackedBy[us] | attackedBy[partner];
        Bitboard defendedByTeam2 = attackedBy2[us] | attackedBy2[partner] | (attackedBy[us] & attackedBy[partner]);

        // Weak: Attacked by enemies, but not defended twice by our team
        Bitboard weak = kingRing[us] & attackedByEnemies & ~defendedByTeam2;
        // Undefended: Attacked by enemies, but completely undefended by our team
        Bitboard undefended = kingRing[us] & attackedByEnemies & ~defendedByTeam;

        danger += 80 * popcount(weak) + 100 * popcount(undefended);

        // 3. Slider Ray Threats (Safe/Unsafe Checks Evaluation)
        Bitboard unsafeChecks = Bitboard::zero();

        // X-ray through our team's queens (both ours and partner's)
        Bitboard b1 = attacks_bb<ROOK>(ksq, occ ^ pos.pieces(us, QUEEN) ^ pos.pieces(partner, QUEEN));
        Bitboard b2 = attacks_bb<BISHOP>(ksq, occ ^ pos.pieces(us, QUEEN) ^ pos.pieces(partner, QUEEN));

        // "Safe" squares: not occupied by enemy, and either undefended by our team or
        // classified as a weak square doubly attacked by enemies
        Bitboard safe = ~pos.pieces(e1) & ~pos.pieces(e2);
        safe &= ~(attackedBy[us] | attackedBy[partner]) | (weak & attackedByEnemies2);

        Bitboard enemyRookAttacks = attackedByRooks[e1] | attackedByRooks[e2];
        Bitboard enemyBishopAttacks = attackedByBishops[e1] | attackedByBishops[e2];
        Bitboard enemyQueenAttacks = attackedByQueens[e1] | attackedByQueens[e2];
        Bitboard enemyKnightAttacks = attackedByKnights[e1] | attackedByKnights[e2];

        // Rook checks
        Bitboard rookChecks = b1 & safe & enemyRookAttacks;
        if (rookChecks) {
            danger += 1080;
        } else {
            unsafeChecks |= b1 & enemyRookAttacks;
        }

        // Queen checks (safe, undefended by our team's queens, and no rook checks)
        Bitboard queenChecks = (b1 | b2) & enemyQueenAttacks & safe 
                             & ~attackedByQueens[us] & ~attackedByQueens[partner] 
                             & ~rookChecks;
        if (queenChecks) {
            danger += 780;
        }

        // Bishop checks
        Bitboard bishopChecks = b2 & safe & enemyBishopAttacks & ~queenChecks;
        if (bishopChecks) {
            danger += 635;
        } else {
            unsafeChecks |= b2 & enemyBishopAttacks;
        }

        // Knight checks
        Bitboard knightChecks = PseudoAttacks[KNIGHT][ksq] & enemyKnightAttacks;
        if (knightChecks & safe) {
            danger += 790;
        } else {
            unsafeChecks |= knightChecks;
        }

        danger += 148 * popcount(unsafeChecks);

        danger += mg_value(mobility[e1] + mobility[e2] - mobility[us] - mobility[partner]);

        // 4. Lightweight Pawn Shield Evaluation
        Direction Up = pawn_push(us);
        Direction Left = (us == RED) ? NORTH_WEST : (us == BLUE) ? NORTH_EAST : (us == YELLOW) ? SOUTH_EAST : SOUTH_WEST;
        Direction Right = (us == RED) ? NORTH_EAST : (us == BLUE) ? SOUTH_EAST : (us == YELLOW) ? SOUTH_WEST : NORTH_WEST;

        auto has_friendly_pawn = [&](Square sq) {
            return is_ok(sq) && pos.pieces(us, PAWN).test(sq);
        };

        int shield_count = has_friendly_pawn(ksq + Up) 
                         + has_friendly_pawn(ksq + (Up + Left)) 
                         + has_friendly_pawn(ksq + (Up + Right));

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

        // Apply a penalty if the king is currently in check
        if (pos.attackers_to_exist(ksq, occ, enemies)) {
            kingSafety[us] -= KingInCheckPenalty;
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

        Value thrMg = mg_value(threats[col]);
        Value thrEg = eg_value(threats[col]);

        Value pwnMg = mg_value(pawnScore[col]);
        Value pwnEg = eg_value(pawnScore[col]);

        Value colMg = matMg + mobMg + safeMg + thrMg + pwnMg;
        Value colEg = matEg + mobEg + safeEg + thrEg + pwnEg;

        if constexpr (T) {
            Trace::add(MATERIAL, col, matMg);
            Trace::add(MOBILITY, col, mobMg);
            Trace::add(KING, col, safeMg);
            Trace::add(THREAT, col, thrMg);
            Trace::add(PASSED, col, pwnMg);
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
       << std::setw(6) << to_cp(scores[KING][RED]) << " | "
       << std::setw(6) << to_cp(scores[KING][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[KING][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[KING][GREEN]) << " |\n"
       << "|    Threats | " 
       << std::setw(6) << to_cp(scores[THREAT][RED]) << " | "
       << std::setw(6) << to_cp(scores[THREAT][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[THREAT][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[THREAT][GREEN]) << " |\n"
       << "|     Passed | " 
       << std::setw(6) << to_cp(scores[PASSED][RED]) << " | "
       << std::setw(6) << to_cp(scores[PASSED][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[PASSED][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[PASSED][GREEN]) << " |\n"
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
/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Implementation
*/

#include "evaluate.h"
#include "position.h"
#include "psqt.h"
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
      PSQT_TERM,
      MOBILITY,
      THREAT,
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

  // Game phase limits
  constexpr int MidgameLimit = 24966;
  constexpr int EndgameLimit = 1693;

  // KingAttackWeights contains evaluation weights for attackers by piece type
  constexpr int KingAttackWeights[PIECE_TYPE_NB] = { 0, 0, 41, 1, 1, 1, 0, 0 };

  // Penalties for enemy's safe checks
  constexpr int QueenSafeCheck  =  461;
  constexpr int RookSafeCheck   =  597;
  constexpr int BishopSafeCheck =  457;
  constexpr int KnightSafeCheck =  576;

  // King Danger Tuning Parameters
  constexpr int DangerDivisor             = 2006;
  constexpr int DangerMaxPenalty          = 2203;
  constexpr int DangerThreshold           = 101;
  constexpr int KingAttackCountWeight     = 87;
  constexpr int MultiColorAttackPenalty   = 48;
  constexpr int NoPawnShieldPenalty       = 153;
  constexpr int NoQueenSafetyReduction    = 67;
  constexpr int SafetyEgDivisor           = 8;
  constexpr int UndefendedKingRingPenalty = 2;
  constexpr int UnsafeCheckPenalty        = 174;
  constexpr int WeakKingRingPenalty       = 50;
  constexpr int WeakPawnShieldPenalty     = 146;

  // Mobility scaling parameters
  // Allows independently tuning the value of mobility for teammates based on who 
  // currently has greater board presence. Values are percentages (100 = 1.0x).
  constexpr int StrongerTeammateWeightMg = 124;
  constexpr int StrongerTeammateWeightEg = 1;
  constexpr int WeakerTeammateWeightMg   = 185;
  constexpr int WeakerTeammateWeightEg   = 48;

#define S(mg, eg) make_score(mg, eg)

  // MobilityBonus[PieceType-2][attacked] contains bonuses for middle and end game,
  // indexed by piece type and number of attacked squares in the mobility area.
  constexpr Score MobilityBonus[4][32] = {
    { S(-68, -20), S(-42, -93), S(-53,  21), S(-74,  41), S(-38,   5), S(-38,  47), S(-44, 101), S(-21,  57), S(-30,  88) },
    { S(-60,  58), S(-57,  49), S(-50,  -2), S(-20,  38), S(  1,  10), S(  8,  76), S( 17,  81), S( 31,  60), S( -2,  66), S( -9, 119), S( -4,  91), S(-12, 104), S(  8,  87), S( 39, 113) },
    { S(-216, -71), S(-169, -59), S(-122,  27), S(-116,  29), S(-99,   1), S(-131, 119), S(-88,  42), S(-86,  46), S(-160, 163), S(-83, 144), S(-101, 141), S(-89, 222), S(-70, 267), S(-71, 251), S(-58, 232) },
    { S(124,  58), S(-17, -223), S(-162, -83), S(-69,  96), S(-63,  15), S(-30,  25), S(-13,  -7), S(-33, 104), S(-46, 134), S(-22, 105), S(-31, 116), S(-25, 141), S(  4,  29), S( 35, 110), S( 20,  64), S( 29, 131), S(-19, 129), S(-26, 194), S( -6, 220), S( 28, 233), S( 29, 152), S( 19, 116), S( -9, 178), S( 12, 115), S(  8, 134), S( -2, 231), S( -2, 220), S( 17, 195) }
  };

  // RookOnFile[semiopen/open] contains bonuses for each rook on a semi-open file
  // (no pawn of our color) or an open file (no pawns at all).
  constexpr Score RookOnFile[] = { S(56, 84), S(65, 32) };

  // ThreatByMinor/ByRook[attacked PieceType] contains bonuses according to
  // which piece type attacks which one.
  constexpr Score ThreatByMinor[PIECE_TYPE_NB] = {
    S(0, 0), S(-39, 2), S(13, 11), S(-101, 40), S(-132, 58), S(-397, 185), S(0, 0), S(0, 0)
  };

  constexpr Score ThreatByRook[PIECE_TYPE_NB] = {
    S(0, 0), S(-50, 1), S(-70, 44), S(-156, 56), S(6, 3), S(-297, 121), S(0, 0), S(0, 0)
  };

  constexpr Score PawnThreat[3][2] = {
    { S(70, 46), S(151, 34) },
    { S(188, 78), S(90, 78) },
    { S(53, 66), S(85, 106) }
  };

  // Assorted bonuses and penalties
  constexpr Score Hanging            = S(-15,  18);
  constexpr Score KingInCheckPenalty = S(638,  90);
  constexpr Score KingProtector      = S(  9, -13);

#undef S

  inline Score mobility_bonus(PieceType pt, int mob) {
      // Cap the mobility to the maximum limit of the bonus table
      const int max_idx[] = {8, 13, 14, 27};
      return MobilityBonus[pt - KNIGHT][std::min(mob, max_idx[pt - KNIGHT])];
  }

  // 4PC Teammate starting territory masks. Used to ignore pawns at the 
  // far end of the board when calculating Open File bonuses.
  const Bitboard RedZoneBB    = Bitboard(0xFFFFFFFFFFFF0000ULL, 0, 0, 0); // Ranks 1-3
  const Bitboard YellowZoneBB = Bitboard(0, 0, 0, 0x0000FFFFFFFFFFFFULL); // Ranks 12-14
  const Bitboard BlueZoneBB   = Bitboard(0x000E000E000E000EULL, 0x000E000E000E000EULL, 0x000E000E000E000EULL, 0x000E000E000E000EULL);
  const Bitboard GreenZoneBB  = Bitboard(0x7000700070007000ULL, 0x7000700070007000ULL, 0x7000700070007000ULL, 0x7000700070007000ULL);

  const Bitboard PartnerDeadZone[COLOR_NB] = { YellowZoneBB, GreenZoneBB, RedZoneBB, BlueZoneBB };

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

  struct PawnAttackMaps {
      Bitboard attacked;
      Bitboard attackedTwice;
  };

  // Compute both pawn attack directions once. Their intersection is exactly
  // the set of squares attacked by two same-color pawns.
  inline PawnAttackMaps pawn_attack_maps(Color c, const Bitboard& pawns) {
      Bitboard left  = Bitboard::zero();
      Bitboard right = Bitboard::zero();

      switch (c) {
          case RED:
              left  = shift<NORTH_WEST>(pawns);
              right = shift<NORTH_EAST>(pawns);
              break;
          case BLUE:
              left  = shift<NORTH_EAST>(pawns);
              right = shift<SOUTH_EAST>(pawns);
              break;
          case YELLOW:
              left  = shift<SOUTH_EAST>(pawns);
              right = shift<SOUTH_WEST>(pawns);
              break;
          case GREEN:
              left  = shift<SOUTH_WEST>(pawns);
              right = shift<NORTH_WEST>(pawns);
              break;
          default:
              break;
      }

      return {(left | right) & LegalSquaresBB, (left & right) & LegalSquaresBB};
  }

  // Evaluation class computes and stores attacks tables and other working data
  template<Tracing T>
  class Evaluation {

  public:
    Evaluation() = delete;
    explicit Evaluation(const Position& p) : pos(p) {
        // Initialize occupancy and pawn attacks
        occ = pos.pieces();
        for (int c = 0; c < COLOR_NB; ++c) {
            const PawnAttackMaps maps = pawn_attack_maps(Color(c), pos.pieces(Color(c), PAWN));
            pawnAttacks[c]  = maps.attacked;
            pawnAttacks2[c] = maps.attackedTwice;
        }
    }
    Evaluation& operator=(const Evaluation&) = delete;
    
    Value value();

  private:
    const Position& pos;
    Bitboard occ;
    Bitboard pawnAttacks[COLOR_NB];
    Bitboard pawnAttacks2[COLOR_NB];
  };

  // Evaluation::value() is the main function of the class. It computes the various
  // parts of the evaluation and returns the value of the position.
  template<Tracing T>
  Value Evaluation<T>::value() {

    Score mobility[COLOR_NB] = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
    Score kingSafety[COLOR_NB] = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
    Score threats[COLOR_NB] = { SCORE_ZERO, SCORE_ZERO, SCORE_ZERO, SCORE_ZERO };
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

        const Square ksq = pos.count<KING>(us) == 1 ? pos.square<KING>(us) : SQ_NONE;
        const Bitboard kingAttacks = ksq != SQ_NONE ? PseudoAttacks[KING][ksq]
                                                    : Bitboard::zero();

        // Seed the aggregate maps with pawns and kings. A square starts in the
        // double-attack map if two pawns attack it or if both a pawn and king do.
        attackedBy[us]  = pawnAttacks[us] | kingAttacks;
        attackedBy2[us] = pawnAttacks2[us] | (pawnAttacks[us] & kingAttacks);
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
        if (ksq != SQ_NONE) {
            kingRing[us] = kingAttacks | square_bb(ksq);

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

    // Compute mobility and king danger for all pieces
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
            if (pt == KNIGHT || pt == BISHOP) threats[us] += PawnThreat[0][isWeak];
            else if (pt == ROOK)              threats[us] += PawnThreat[1][isWeak];
            else if (pt == QUEEN)             threats[us] += PawnThreat[2][isWeak];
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

        int danger = kingAttackersCount[us] * kingAttackWeight[us] 
                   + KingAttackCountWeight * kingAttacksCount[us];

        // 1. Multiple Attacking Colors Penalty
        if (attackedByColor[us][e1] && attackedByColor[us][e2]) {
            danger += MultiColorAttackPenalty; // Extra flat penalty if coordinated by both enemies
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

        danger += WeakKingRingPenalty * popcount(weak) 
                + UndefendedKingRingPenalty * popcount(undefended);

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
            danger += RookSafeCheck;
        } else {
            unsafeChecks |= b1 & enemyRookAttacks;
        }

        // Queen checks (safe, undefended by our team's queens, and no rook checks)
        Bitboard queenChecks = (b1 | b2) & enemyQueenAttacks & safe 
                             & ~attackedByQueens[us] & ~attackedByQueens[partner] 
                             & ~rookChecks;
        if (queenChecks) {
            danger += QueenSafeCheck;
        }

        // Bishop checks
        Bitboard bishopChecks = b2 & safe & enemyBishopAttacks & ~queenChecks;
        if (bishopChecks) {
            danger += BishopSafeCheck;
        } else {
            unsafeChecks |= b2 & enemyBishopAttacks;
        }

        // Knight checks
        Bitboard knightChecks = PseudoAttacks[KNIGHT][ksq] & enemyKnightAttacks;
        if (knightChecks & safe) {
            danger += KnightSafeCheck;
        } else {
            unsafeChecks |= knightChecks;
        }

        danger += UnsafeCheckPenalty * popcount(unsafeChecks);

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
            if (shield_count == 0)      danger += NoPawnShieldPenalty; // Complete lack of pawn shelter
            else if (shield_count == 1) danger += WeakPawnShieldPenalty;  // Weak pawn shelter
        }

        // Scale down danger dynamically if no enemy queen is present on the board
        danger -= NoQueenSafetyReduction * !opponent_has_queen;

        if (danger > DangerThreshold) {
            int penalty = danger * danger / std::max(1, DangerDivisor);
            penalty = std::min(penalty, DangerMaxPenalty); // Cap extreme bounds

            // Taper the safety penalty as the game state approaches an endgame
            kingSafety[us] = make_score(-penalty, -penalty / std::max(1, SafetyEgDivisor));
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

        Value psqMg = mg_value(pos.psq_score(col));
        Value psqEg = eg_value(pos.psq_score(col));

        Value mobMg = mg_value(mobility[col]);
        Value mobEg = eg_value(mobility[col]);

        Color partner = (col == RED) ? YELLOW : (col == YELLOW) ? RED : (col == BLUE) ? GREEN : BLUE;
        Value p_mobMg = mg_value(mobility[partner]);
        Value p_mobEg = eg_value(mobility[partner]);

        // Apply scaling to middle game and end game mobility scores.
        // The comparison separates the teammates by relative strength, serving as a 
        // framework for future asymmetric tuning.
        if (mobMg >= p_mobMg)
            mobMg = (mobMg * StrongerTeammateWeightMg) / 100;
        else
            mobMg = (mobMg * WeakerTeammateWeightMg) / 100;

        if (mobEg >= p_mobEg)
            mobEg = (mobEg * StrongerTeammateWeightEg) / 100;
        else
            mobEg = (mobEg * WeakerTeammateWeightEg) / 100;

        Value safeMg = mg_value(kingSafety[col]);
        Value safeEg = eg_value(kingSafety[col]);

        Value thrMg = mg_value(threats[col]);
        Value thrEg = eg_value(threats[col]);

        Value colMg = matMg + psqMg + mobMg + safeMg + thrMg;
        Value colEg = matEg + psqEg + mobEg + safeEg + thrEg;

        if constexpr (T) {
            Trace::add(MATERIAL, col, matMg);
            Trace::add(PSQT_TERM, col, psqMg);
            Trace::add(MOBILITY, col, mobMg);
            Trace::add(KING, col, safeMg);
            Trace::add(THREAT, col, thrMg);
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

    int phase = totalNonPawnMat >= MidgameLimit ? 128
              : totalNonPawnMat <= EndgameLimit ? 0
              : ((totalNonPawnMat - EndgameLimit) * 128) / std::max(1, MidgameLimit - EndgameLimit);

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
       << "|       PSQT | " 
       << std::setw(6) << to_cp(scores[PSQT_TERM][RED]) << " | "
       << std::setw(6) << to_cp(scores[PSQT_TERM][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[PSQT_TERM][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[PSQT_TERM][GREEN]) << " |\n"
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
/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

#include <string>

#include "types.h"

namespace Stockfish {

class Position;

namespace Eval {

// A standard small bonus given to the side to move
constexpr Value Tempo = Value(28);

// Returns a string containing a detailed breakdown of the evaluation
std::string trace(const Position& pos);

// Main evaluation function
Value evaluate(const Position& pos);

} // namespace Eval

namespace Params {

// Game phase limits
extern int MidgameLimit;
extern int EndgameLimit;

// King Safety & Attack Parameters
extern int KingAttackWeights[PIECE_TYPE_NB];
extern int QueenSafeCheck, RookSafeCheck, BishopSafeCheck, KnightSafeCheck;
extern int DangerDivisor, DangerMaxPenalty, DangerThreshold, KingAttackCountWeight;
extern int MultiColorAttackPenalty, NoPawnShieldPenalty, NoQueenSafetyReduction, SafetyEgDivisor;
extern int UndefendedKingRingPenalty, UnsafeCheckPenalty, WeakKingRingPenalty, WeakPawnShieldPenalty;

// Mobility scaling parameters
extern int StrongerTeammateWeightMg, StrongerTeammateWeightEg, WeakerTeammateWeightMg, WeakerTeammateWeightEg;

// Mobility bonus table
extern Score MobilityBonus[4][32];

// Rook on semi-open / open file
extern Score RookOnFile[2];

// Threats
extern Score ThreatByMinor[PIECE_TYPE_NB];
extern Score ThreatByRook[PIECE_TYPE_NB];
extern Score PawnThreat[3][2];

// Assorted bonuses and penalties
extern Score Hanging;
extern Score KingInCheckPenalty;
extern Score KingProtector;

} // namespace Params

} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
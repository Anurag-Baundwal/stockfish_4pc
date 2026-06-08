#ifndef TUNED_DEFAULTS_H_INCLUDED
#define TUNED_DEFAULTS_H_INCLUDED

// Source defaults for runtime-tunable evaluation, move ordering, and search parameters.
namespace Stockfish::TunedDefaults {

// Evaluation
inline constexpr int EvalPawnValueMg = 128;
inline constexpr int EvalPawnValueEg = 213;
inline constexpr int EvalKnightValueMg = 781;
inline constexpr int EvalKnightValueEg = 854;
inline constexpr int EvalBishopValueMg = 825;
inline constexpr int EvalBishopValueEg = 915;
inline constexpr int EvalRookValueMg = 1276;
inline constexpr int EvalRookValueEg = 1380;
inline constexpr int EvalQueenValueMg = 2538;
inline constexpr int EvalQueenValueEg = 2682;
inline constexpr int EvalTempo = 28;
inline constexpr int EvalKnightMobilityMgScale = 100;
inline constexpr int EvalKnightMobilityEgScale = 100;
inline constexpr int EvalBishopMobilityMgScale = 100;
inline constexpr int EvalBishopMobilityEgScale = 100;
inline constexpr int EvalRookMobilityMgScale = 100;
inline constexpr int EvalRookMobilityEgScale = 100;
inline constexpr int EvalQueenMobilityMgScale = 100;
inline constexpr int EvalQueenMobilityEgScale = 100;
inline constexpr int EvalRookSemiOpenMg = 32;
inline constexpr int EvalRookSemiOpenEg = 6;
inline constexpr int EvalRookOpenMg = 71;
inline constexpr int EvalRookOpenEg = 38;
inline constexpr int EvalKingAttackKnight = 81;
inline constexpr int EvalKingAttackBishop = 52;
inline constexpr int EvalKingAttackRook = 44;
inline constexpr int EvalKingAttackQueen = 10;
inline constexpr int EvalKingProtectorMg = 7;
inline constexpr int EvalKingProtectorEg = 8;
inline constexpr int EvalKingInCheckMg = 250;
inline constexpr int EvalKingInCheckEg = 40;
inline constexpr int EvalThreatMinorScaleMg = 100;
inline constexpr int EvalThreatMinorScaleEg = 100;
inline constexpr int EvalThreatRookScaleMg = 100;
inline constexpr int EvalThreatRookScaleEg = 100;
inline constexpr int EvalHangingMg = 69;
inline constexpr int EvalHangingEg = 36;
inline constexpr int EvalPawnThreatMinorWeakMg = 64;
inline constexpr int EvalPawnThreatMinorWeakEg = 48;
inline constexpr int EvalPawnThreatMinorDefendedMg = 48;
inline constexpr int EvalPawnThreatMinorDefendedEg = 32;
inline constexpr int EvalPawnThreatRookWeakMg = 96;
inline constexpr int EvalPawnThreatRookWeakEg = 64;
inline constexpr int EvalPawnThreatRookDefendedMg = 72;
inline constexpr int EvalPawnThreatRookDefendedEg = 48;
inline constexpr int EvalPawnThreatQueenWeakMg = 160;
inline constexpr int EvalPawnThreatQueenWeakEg = 110;
inline constexpr int EvalPawnThreatQueenDefendedMg = 120;
inline constexpr int EvalPawnThreatQueenDefendedEg = 80;
inline constexpr int EvalKingAttackCount = 69;
inline constexpr int EvalKingMultiColorAttack = 150;
inline constexpr int EvalKingWeakSquare = 80;
inline constexpr int EvalKingUndefendedSquare = 100;
inline constexpr int EvalKingSafeRookCheck = 1080;
inline constexpr int EvalKingSafeQueenCheck = 780;
inline constexpr int EvalKingSafeBishopCheck = 635;
inline constexpr int EvalKingSafeKnightCheck = 790;
inline constexpr int EvalKingUnsafeCheck = 148;
inline constexpr int EvalKingNoPawnShield = 120;
inline constexpr int EvalKingOnePawnShield = 40;
inline constexpr int EvalKingNoEnemyQueen = 873;
inline constexpr int EvalKingDangerThreshold = 100;
inline constexpr int EvalKingDangerDivisor = 4096;
inline constexpr int EvalKingDangerMax = 1000;
inline constexpr int EvalKingDangerEgDivisor = 16;
inline constexpr int EvalPhaseMidgameLimit = 30516;
inline constexpr int EvalPhaseEndgameLimit = 7830;

// Move ordering
inline constexpr int MoveOrderCaptureValue = 7;
inline constexpr int MoveOrderKingCaptureValue = 100000;
inline constexpr int MoveOrderQuietHistory = 2;
inline constexpr int MoveOrderSafeCheckSee = -75;
inline constexpr int MoveOrderSafeCheckBonus = 16384;

// Search feature switches
inline constexpr bool SearchReverseFutility = true;
inline constexpr bool SearchNullMove = true;
inline constexpr bool SearchLateMovePruning = true;
inline constexpr bool SearchLateMoveReductions = true;
inline constexpr bool SearchQsearchFutility = true;
inline constexpr bool SearchQsearchSeePruning = true;

// Search margins and reductions
inline constexpr int SearchAspirationBase = 15;
inline constexpr int SearchAspirationVarianceDivisor = 3000;
inline constexpr int SearchAspirationGrowthDivisor = 3;
inline constexpr int SearchPriorReductionHigh = 3;
inline constexpr int SearchPriorReductionLow = 2;
inline constexpr int SearchPriorReductionEval = 195;
inline constexpr int SearchReverseFutilityMaxDepth = 6;
inline constexpr int SearchReverseFutilityMargin = 217;
inline constexpr int SearchNullMoveMinDepth = 2;
inline constexpr int SearchNullMoveBaseReduction = 3;
inline constexpr int SearchNullMoveDepthDivisor = 4;
inline constexpr int SearchLmpBase = 3;
inline constexpr int SearchLmpDepthMultiplier = 1;
inline constexpr int SearchLmrLogScale = 2763;
inline constexpr int SearchLmrTtPv = 1013;
inline constexpr int SearchLmrTtPvBase = 2819;
inline constexpr int SearchLmrPvNode = 973;
inline constexpr int SearchLmrTtValue = 905;
inline constexpr int SearchLmrTtDepth = 935;
inline constexpr int SearchLmrTtDepthCutNode = 959;
inline constexpr int SearchLmrBase = 691;
inline constexpr int SearchLmrMoveCount = 40;
inline constexpr int SearchLmrCutNode = 3611;
inline constexpr int SearchLmrCutNodeNoTtMove = 985;
inline constexpr int SearchLmrTtCapture = 1054;
inline constexpr int SearchLmrCutoffCount = 251;
inline constexpr int SearchLmrCutoffCountHigh = 1124;
inline constexpr int SearchLmrAllNode = 1042;
inline constexpr int SearchLmrTtMove = 2239;
inline constexpr int SearchLmrCaptureStat = 863;
inline constexpr int SearchLmrStatDivisor = 428;
inline constexpr int SearchLmrAllNodeScale = 273;
inline constexpr int SearchLmrAllNodeDepthScale = 256;
inline constexpr int SearchLmrAllNodeOffset = 260;
inline constexpr int SearchLmrDeeperMargin = 48;
inline constexpr int SearchLmrShallowerMargin = 9;
inline constexpr int SearchLmrFullDepthThreshold1 = 4628;
inline constexpr int SearchLmrFullDepthThreshold2 = 5772;
inline constexpr int SearchLmrNoTtMove = 1057;
inline constexpr int SearchLmrFailHighContinuation = 1426;
inline constexpr int SearchReductionDelta = 585;
inline constexpr int SearchReductionNonImproving = 206;
inline constexpr int SearchReductionOffset = 1133;
inline constexpr int SearchQsearchFutilityMargin = 328;
inline constexpr int SearchQsearchMoveCount = 2;
inline constexpr int SearchQsearchSeeThreshold = -73;

// History and correction-history learning
inline constexpr int HistoryMainAge = 820;
inline constexpr int HistoryQuietBonusDepth = 128;
inline constexpr int HistoryQuietBonusOffset = 77;
inline constexpr int HistoryQuietBonusMax = 1529;
inline constexpr int HistoryQuietMalusDepth = 882;
inline constexpr int HistoryQuietMalusOffset = 204;
inline constexpr int HistoryQuietMalusMax = 2122;
inline constexpr int HistoryQuietMalusScale = 1113;
inline constexpr int HistoryQuietMalusDecay = 977;
inline constexpr int HistoryCaptureBonusScale = 1286;
inline constexpr int HistoryPriorQuietMalusScale = 616;
inline constexpr int HistoryCaptureMalusScale = 1559;
inline constexpr int HistoryContinuationScale = 894;
inline constexpr int HistoryTtQuietBonusDepth = 119;
inline constexpr int HistoryTtQuietBonusOffset = 74;
inline constexpr int HistoryTtQuietBonusMax = 855;
inline constexpr int HistoryEarlyQuietMalus = 2014;
inline constexpr int HistoryTtMoveBonus = 805;
inline constexpr int HistoryTtMoveMalus = 787;
inline constexpr int HistoryFailLowBase = -232;
inline constexpr int HistoryFailLowStatDivisor = 108;
inline constexpr int HistoryFailLowDepth = 59;
inline constexpr int HistoryFailLowDepthMax = 454;
inline constexpr int HistoryFailLowMoveCount = 169;
inline constexpr int HistoryFailLowEval = 145;
inline constexpr int HistoryFailLowEvalMargin = 110;
inline constexpr int HistoryFailLowPriorEval = 154;
inline constexpr int HistoryFailLowPriorEvalMargin = 73;
inline constexpr int HistoryFailLowBonusDepth = 135;
inline constexpr int HistoryFailLowBonusOffset = 80;
inline constexpr int HistoryFailLowBonusMax = 1400;
inline constexpr int HistoryFailLowContinuationScale = 221;
inline constexpr int HistoryFailLowMainScale = 235;
inline constexpr int HistoryPriorCaptureBonus = 1018;
inline constexpr int CorrectionPawnWeight = 12153;
inline constexpr int CorrectionMinorWeight = 8620;
inline constexpr int CorrectionNonPawnWeight = 12355;
inline constexpr int CorrectionContinuationWeight = 7982;
inline constexpr int CorrectionValueDivisor = 131072;
inline constexpr int CorrectionUpdateScale = 1069;
inline constexpr int CorrectionMinorUpdateScale = 153;
inline constexpr int CorrectionNonPawnUpdateScale = 187;
inline constexpr int CorrectionContinuation2UpdateScale = 126;
inline constexpr int CorrectionContinuation4UpdateScale = 63;

}  // namespace Stockfish::TunedDefaults

#endif  // TUNED_DEFAULTS_H_INCLUDED

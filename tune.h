#ifndef TUNE_H_INCLUDED
#define TUNE_H_INCLUDED

#include "tuned_defaults.h"

namespace Stockfish {

class OptionsMap;

struct TuneParams {
#define TUNE_INT(name) int name = TunedDefaults::name
#define TUNE_BOOL(name) bool name = TunedDefaults::name
    TUNE_INT(EvalPawnValueMg);
    TUNE_INT(EvalPawnValueEg);
    TUNE_INT(EvalKnightValueMg);
    TUNE_INT(EvalKnightValueEg);
    TUNE_INT(EvalBishopValueMg);
    TUNE_INT(EvalBishopValueEg);
    TUNE_INT(EvalRookValueMg);
    TUNE_INT(EvalRookValueEg);
    TUNE_INT(EvalQueenValueMg);
    TUNE_INT(EvalQueenValueEg);
    TUNE_INT(EvalTempo);
    TUNE_INT(EvalKnightMobilityMgScale);
    TUNE_INT(EvalKnightMobilityEgScale);
    TUNE_INT(EvalBishopMobilityMgScale);
    TUNE_INT(EvalBishopMobilityEgScale);
    TUNE_INT(EvalRookMobilityMgScale);
    TUNE_INT(EvalRookMobilityEgScale);
    TUNE_INT(EvalQueenMobilityMgScale);
    TUNE_INT(EvalQueenMobilityEgScale);
    TUNE_INT(EvalRookSemiOpenMg);
    TUNE_INT(EvalRookSemiOpenEg);
    TUNE_INT(EvalRookOpenMg);
    TUNE_INT(EvalRookOpenEg);
    TUNE_INT(EvalKingAttackKnight);
    TUNE_INT(EvalKingAttackBishop);
    TUNE_INT(EvalKingAttackRook);
    TUNE_INT(EvalKingAttackQueen);
    TUNE_INT(EvalKingProtectorMg);
    TUNE_INT(EvalKingProtectorEg);
    TUNE_INT(EvalKingInCheckMg);
    TUNE_INT(EvalKingInCheckEg);
    TUNE_INT(EvalThreatMinorScaleMg);
    TUNE_INT(EvalThreatMinorScaleEg);
    TUNE_INT(EvalThreatRookScaleMg);
    TUNE_INT(EvalThreatRookScaleEg);
    TUNE_INT(EvalHangingMg);
    TUNE_INT(EvalHangingEg);
    TUNE_INT(EvalPawnThreatMinorWeakMg);
    TUNE_INT(EvalPawnThreatMinorWeakEg);
    TUNE_INT(EvalPawnThreatMinorDefendedMg);
    TUNE_INT(EvalPawnThreatMinorDefendedEg);
    TUNE_INT(EvalPawnThreatRookWeakMg);
    TUNE_INT(EvalPawnThreatRookWeakEg);
    TUNE_INT(EvalPawnThreatRookDefendedMg);
    TUNE_INT(EvalPawnThreatRookDefendedEg);
    TUNE_INT(EvalPawnThreatQueenWeakMg);
    TUNE_INT(EvalPawnThreatQueenWeakEg);
    TUNE_INT(EvalPawnThreatQueenDefendedMg);
    TUNE_INT(EvalPawnThreatQueenDefendedEg);
    TUNE_INT(EvalKingAttackCount);
    TUNE_INT(EvalKingMultiColorAttack);
    TUNE_INT(EvalKingWeakSquare);
    TUNE_INT(EvalKingUndefendedSquare);
    TUNE_INT(EvalKingSafeRookCheck);
    TUNE_INT(EvalKingSafeQueenCheck);
    TUNE_INT(EvalKingSafeBishopCheck);
    TUNE_INT(EvalKingSafeKnightCheck);
    TUNE_INT(EvalKingUnsafeCheck);
    TUNE_INT(EvalKingNoPawnShield);
    TUNE_INT(EvalKingOnePawnShield);
    TUNE_INT(EvalKingNoEnemyQueen);
    TUNE_INT(EvalKingDangerThreshold);
    TUNE_INT(EvalKingDangerDivisor);
    TUNE_INT(EvalKingDangerMax);
    TUNE_INT(EvalKingDangerEgDivisor);
    TUNE_INT(EvalPhaseMidgameLimit);
    TUNE_INT(EvalPhaseEndgameLimit);
    TUNE_INT(MoveOrderCaptureValue);
    TUNE_INT(MoveOrderKingCaptureValue);
    TUNE_INT(MoveOrderQuietHistory);
    TUNE_INT(MoveOrderSafeCheckSee);
    TUNE_INT(MoveOrderSafeCheckBonus);
    TUNE_BOOL(SearchReverseFutility);
    TUNE_BOOL(SearchNullMove);
    TUNE_BOOL(SearchLateMovePruning);
    TUNE_BOOL(SearchLateMoveReductions);
    TUNE_BOOL(SearchQsearchFutility);
    TUNE_BOOL(SearchQsearchSeePruning);
    TUNE_INT(SearchAspirationBase);
    TUNE_INT(SearchAspirationVarianceDivisor);
    TUNE_INT(SearchAspirationGrowthDivisor);
    TUNE_INT(SearchPriorReductionHigh);
    TUNE_INT(SearchPriorReductionLow);
    TUNE_INT(SearchPriorReductionEval);
    TUNE_INT(SearchReverseFutilityMaxDepth);
    TUNE_INT(SearchReverseFutilityMargin);
    TUNE_INT(SearchNullMoveMinDepth);
    TUNE_INT(SearchNullMoveBaseReduction);
    TUNE_INT(SearchNullMoveDepthDivisor);
    TUNE_INT(SearchLmpBase);
    TUNE_INT(SearchLmpDepthMultiplier);
    TUNE_INT(SearchLmrLogScale);
    TUNE_INT(SearchLmrTtPv);
    TUNE_INT(SearchLmrTtPvBase);
    TUNE_INT(SearchLmrPvNode);
    TUNE_INT(SearchLmrTtValue);
    TUNE_INT(SearchLmrTtDepth);
    TUNE_INT(SearchLmrTtDepthCutNode);
    TUNE_INT(SearchLmrBase);
    TUNE_INT(SearchLmrMoveCount);
    TUNE_INT(SearchLmrCutNode);
    TUNE_INT(SearchLmrCutNodeNoTtMove);
    TUNE_INT(SearchLmrTtCapture);
    TUNE_INT(SearchLmrCutoffCount);
    TUNE_INT(SearchLmrCutoffCountHigh);
    TUNE_INT(SearchLmrAllNode);
    TUNE_INT(SearchLmrTtMove);
    TUNE_INT(SearchLmrCaptureStat);
    TUNE_INT(SearchLmrStatDivisor);
    TUNE_INT(SearchLmrAllNodeScale);
    TUNE_INT(SearchLmrAllNodeDepthScale);
    TUNE_INT(SearchLmrAllNodeOffset);
    TUNE_INT(SearchLmrDeeperMargin);
    TUNE_INT(SearchLmrShallowerMargin);
    TUNE_INT(SearchLmrFullDepthThreshold1);
    TUNE_INT(SearchLmrFullDepthThreshold2);
    TUNE_INT(SearchLmrNoTtMove);
    TUNE_INT(SearchLmrFailHighContinuation);
    TUNE_INT(SearchReductionDelta);
    TUNE_INT(SearchReductionNonImproving);
    TUNE_INT(SearchReductionOffset);
    TUNE_INT(SearchQsearchFutilityMargin);
    TUNE_INT(SearchQsearchMoveCount);
    TUNE_INT(SearchQsearchSeeThreshold);
    TUNE_INT(HistoryMainAge);
    TUNE_INT(HistoryQuietBonusDepth);
    TUNE_INT(HistoryQuietBonusOffset);
    TUNE_INT(HistoryQuietBonusMax);
    TUNE_INT(HistoryQuietMalusDepth);
    TUNE_INT(HistoryQuietMalusOffset);
    TUNE_INT(HistoryQuietMalusMax);
    TUNE_INT(HistoryQuietMalusScale);
    TUNE_INT(HistoryQuietMalusDecay);
    TUNE_INT(HistoryCaptureBonusScale);
    TUNE_INT(HistoryPriorQuietMalusScale);
    TUNE_INT(HistoryCaptureMalusScale);
    TUNE_INT(HistoryContinuationScale);
    TUNE_INT(HistoryTtQuietBonusDepth);
    TUNE_INT(HistoryTtQuietBonusOffset);
    TUNE_INT(HistoryTtQuietBonusMax);
    TUNE_INT(HistoryEarlyQuietMalus);
    TUNE_INT(HistoryTtMoveBonus);
    TUNE_INT(HistoryTtMoveMalus);
    TUNE_INT(HistoryFailLowBase);
    TUNE_INT(HistoryFailLowStatDivisor);
    TUNE_INT(HistoryFailLowDepth);
    TUNE_INT(HistoryFailLowDepthMax);
    TUNE_INT(HistoryFailLowMoveCount);
    TUNE_INT(HistoryFailLowEval);
    TUNE_INT(HistoryFailLowEvalMargin);
    TUNE_INT(HistoryFailLowPriorEval);
    TUNE_INT(HistoryFailLowPriorEvalMargin);
    TUNE_INT(HistoryFailLowBonusDepth);
    TUNE_INT(HistoryFailLowBonusOffset);
    TUNE_INT(HistoryFailLowBonusMax);
    TUNE_INT(HistoryFailLowContinuationScale);
    TUNE_INT(HistoryFailLowMainScale);
    TUNE_INT(HistoryPriorCaptureBonus);
    TUNE_INT(CorrectionPawnWeight);
    TUNE_INT(CorrectionMinorWeight);
    TUNE_INT(CorrectionNonPawnWeight);
    TUNE_INT(CorrectionContinuationWeight);
    TUNE_INT(CorrectionValueDivisor);
    TUNE_INT(CorrectionUpdateScale);
    TUNE_INT(CorrectionMinorUpdateScale);
    TUNE_INT(CorrectionNonPawnUpdateScale);
    TUNE_INT(CorrectionContinuation2UpdateScale);
    TUNE_INT(CorrectionContinuation4UpdateScale);
#undef TUNE_BOOL
#undef TUNE_INT
};

extern TuneParams Tune;

void add_tune_options(OptionsMap& options);

}  // namespace Stockfish

#endif  // TUNE_H_INCLUDED

#include "tune.h"

#include <optional>
#include <string>

#include "ucioption.h"

namespace Stockfish {

TuneParams Tune;

namespace {

void add_spin(OptionsMap& options, const char* name, int& value, int min, int max) {
    options.add(name, Option(value, min, max, [&value](const Option& option) {
        value = int(option);
        return std::optional<std::string>{};
    }));
}

void add_check(OptionsMap& options, const char* name, bool& value) {
    options.add(name, Option(value, [&value](const Option& option) {
        value = int(option) != 0;
        return std::optional<std::string>{};
    }));
}

}  // namespace

void add_tune_options(OptionsMap& options) {
#define SPIN(name, min, max) add_spin(options, #name, Tune.name, min, max)
#define CHECK(name) add_check(options, #name, Tune.name)
    SPIN(EvalPawnValueMg, 1, 4000);
    SPIN(EvalPawnValueEg, 1, 4000);
    SPIN(EvalKnightValueMg, 1, 8000);
    SPIN(EvalKnightValueEg, 1, 8000);
    SPIN(EvalBishopValueMg, 1, 8000);
    SPIN(EvalBishopValueEg, 1, 8000);
    SPIN(EvalRookValueMg, 1, 12000);
    SPIN(EvalRookValueEg, 1, 12000);
    SPIN(EvalQueenValueMg, 1, 24000);
    SPIN(EvalQueenValueEg, 1, 24000);
    SPIN(EvalTempo, -500, 500);
    SPIN(EvalKnightMobilityMgScale, 0, 400);
    SPIN(EvalKnightMobilityEgScale, 0, 400);
    SPIN(EvalBishopMobilityMgScale, 0, 400);
    SPIN(EvalBishopMobilityEgScale, 0, 400);
    SPIN(EvalRookMobilityMgScale, 0, 400);
    SPIN(EvalRookMobilityEgScale, 0, 400);
    SPIN(EvalQueenMobilityMgScale, 0, 400);
    SPIN(EvalQueenMobilityEgScale, 0, 400);
    SPIN(EvalRookSemiOpenMg, -500, 1000);
    SPIN(EvalRookSemiOpenEg, -500, 1000);
    SPIN(EvalRookOpenMg, -500, 1000);
    SPIN(EvalRookOpenEg, -500, 1000);
    SPIN(EvalKingAttackKnight, 0, 500);
    SPIN(EvalKingAttackBishop, 0, 500);
    SPIN(EvalKingAttackRook, 0, 500);
    SPIN(EvalKingAttackQueen, 0, 500);
    SPIN(EvalKingProtectorMg, -100, 200);
    SPIN(EvalKingProtectorEg, -100, 200);
    SPIN(EvalKingInCheckMg, 0, 2000);
    SPIN(EvalKingInCheckEg, 0, 1000);
    SPIN(EvalThreatMinorScaleMg, 0, 400);
    SPIN(EvalThreatMinorScaleEg, 0, 400);
    SPIN(EvalThreatRookScaleMg, 0, 400);
    SPIN(EvalThreatRookScaleEg, 0, 400);
    SPIN(EvalHangingMg, 0, 1000);
    SPIN(EvalHangingEg, 0, 1000);
    SPIN(EvalPawnThreatMinorWeakMg, 0, 1000);
    SPIN(EvalPawnThreatMinorWeakEg, 0, 1000);
    SPIN(EvalPawnThreatMinorDefendedMg, 0, 1000);
    SPIN(EvalPawnThreatMinorDefendedEg, 0, 1000);
    SPIN(EvalPawnThreatRookWeakMg, 0, 1500);
    SPIN(EvalPawnThreatRookWeakEg, 0, 1500);
    SPIN(EvalPawnThreatRookDefendedMg, 0, 1500);
    SPIN(EvalPawnThreatRookDefendedEg, 0, 1500);
    SPIN(EvalPawnThreatQueenWeakMg, 0, 2500);
    SPIN(EvalPawnThreatQueenWeakEg, 0, 2500);
    SPIN(EvalPawnThreatQueenDefendedMg, 0, 2500);
    SPIN(EvalPawnThreatQueenDefendedEg, 0, 2500);
    SPIN(EvalKingAttackCount, 0, 500);
    SPIN(EvalKingMultiColorAttack, 0, 1500);
    SPIN(EvalKingWeakSquare, 0, 1000);
    SPIN(EvalKingUndefendedSquare, 0, 1000);
    SPIN(EvalKingSafeRookCheck, 0, 4000);
    SPIN(EvalKingSafeQueenCheck, 0, 4000);
    SPIN(EvalKingSafeBishopCheck, 0, 4000);
    SPIN(EvalKingSafeKnightCheck, 0, 4000);
    SPIN(EvalKingUnsafeCheck, 0, 1000);
    SPIN(EvalKingNoPawnShield, 0, 1000);
    SPIN(EvalKingOnePawnShield, 0, 1000);
    SPIN(EvalKingNoEnemyQueen, 0, 3000);
    SPIN(EvalKingDangerThreshold, 0, 2000);
    SPIN(EvalKingDangerDivisor, 1, 32767);
    SPIN(EvalKingDangerMax, 1, 4000);
    SPIN(EvalKingDangerEgDivisor, 1, 128);
    SPIN(EvalPhaseMidgameLimit, 1, 60000);
    SPIN(EvalPhaseEndgameLimit, 0, 40000);
    SPIN(MoveOrderCaptureValue, 0, 100);
    SPIN(MoveOrderKingCaptureValue, 1000, 1000000);
    SPIN(MoveOrderQuietHistory, 0, 16);
    SPIN(MoveOrderSafeCheckSee, -1000, 1000);
    SPIN(MoveOrderSafeCheckBonus, 0, 1000000);
    CHECK(SearchReverseFutility);
    CHECK(SearchNullMove);
    CHECK(SearchLateMovePruning);
    CHECK(SearchLateMoveReductions);
    CHECK(SearchQsearchFutility);
    CHECK(SearchQsearchSeePruning);
    SPIN(SearchAspirationBase, 1, 1000);
    SPIN(SearchAspirationVarianceDivisor, 1, 100000);
    SPIN(SearchAspirationGrowthDivisor, 1, 32);
    SPIN(SearchPriorReductionHigh, 0, 16);
    SPIN(SearchPriorReductionLow, 0, 16);
    SPIN(SearchPriorReductionEval, -2000, 2000);
    SPIN(SearchReverseFutilityMaxDepth, 1, 32);
    SPIN(SearchReverseFutilityMargin, 0, 2000);
    SPIN(SearchNullMoveMinDepth, 1, 32);
    SPIN(SearchNullMoveBaseReduction, 1, 16);
    SPIN(SearchNullMoveDepthDivisor, 1, 32);
    SPIN(SearchLmpBase, 0, 64);
    SPIN(SearchLmpDepthMultiplier, 0, 16);
    SPIN(SearchLmrLogScale, 0, 10000);
    SPIN(SearchLmrTtPv, -10000, 10000);
    SPIN(SearchLmrTtPvBase, -10000, 10000);
    SPIN(SearchLmrPvNode, -10000, 10000);
    SPIN(SearchLmrTtValue, -10000, 10000);
    SPIN(SearchLmrTtDepth, -10000, 10000);
    SPIN(SearchLmrTtDepthCutNode, -10000, 10000);
    SPIN(SearchLmrBase, -10000, 10000);
    SPIN(SearchLmrMoveCount, -1000, 1000);
    SPIN(SearchLmrCutNode, -10000, 10000);
    SPIN(SearchLmrCutNodeNoTtMove, -10000, 10000);
    SPIN(SearchLmrTtCapture, -10000, 10000);
    SPIN(SearchLmrCutoffCount, -10000, 10000);
    SPIN(SearchLmrCutoffCountHigh, -10000, 10000);
    SPIN(SearchLmrAllNode, -10000, 10000);
    SPIN(SearchLmrTtMove, -10000, 10000);
    SPIN(SearchLmrCaptureStat, -10000, 10000);
    SPIN(SearchLmrStatDivisor, -10000, 10000);
    SPIN(SearchLmrAllNodeScale, -10000, 10000);
    SPIN(SearchLmrAllNodeDepthScale, 1, 10000);
    SPIN(SearchLmrAllNodeOffset, 1, 10000);
    SPIN(SearchLmrDeeperMargin, -2000, 2000);
    SPIN(SearchLmrShallowerMargin, -2000, 2000);
    SPIN(SearchLmrFullDepthThreshold1, -20000, 20000);
    SPIN(SearchLmrFullDepthThreshold2, -20000, 20000);
    SPIN(SearchLmrNoTtMove, -10000, 10000);
    SPIN(SearchLmrFailHighContinuation, -10000, 10000);
    SPIN(SearchReductionDelta, -10000, 10000);
    SPIN(SearchReductionNonImproving, -10000, 10000);
    SPIN(SearchReductionOffset, -10000, 10000);
    SPIN(SearchQsearchFutilityMargin, -2000, 4000);
    SPIN(SearchQsearchMoveCount, 0, 32);
    SPIN(SearchQsearchSeeThreshold, -2000, 2000);
    SPIN(HistoryMainAge, 0, 1024);
    SPIN(HistoryQuietBonusDepth, -4000, 4000);
    SPIN(HistoryQuietBonusOffset, -4000, 4000);
    SPIN(HistoryQuietBonusMax, 0, 10000);
    SPIN(HistoryQuietMalusDepth, -4000, 4000);
    SPIN(HistoryQuietMalusOffset, -4000, 4000);
    SPIN(HistoryQuietMalusMax, 0, 10000);
    SPIN(HistoryQuietMalusScale, 0, 4096);
    SPIN(HistoryQuietMalusDecay, 0, 1024);
    SPIN(HistoryCaptureBonusScale, 0, 4096);
    SPIN(HistoryPriorQuietMalusScale, 0, 4096);
    SPIN(HistoryCaptureMalusScale, 0, 4096);
    SPIN(HistoryContinuationScale, 0, 4096);
    SPIN(HistoryTtQuietBonusDepth, -4000, 4000);
    SPIN(HistoryTtQuietBonusOffset, -4000, 4000);
    SPIN(HistoryTtQuietBonusMax, 0, 10000);
    SPIN(HistoryEarlyQuietMalus, 0, 10000);
    SPIN(HistoryTtMoveBonus, -10000, 10000);
    SPIN(HistoryTtMoveMalus, -10000, 10000);
    SPIN(HistoryFailLowBase, -10000, 10000);
    SPIN(HistoryFailLowStatDivisor, 1, 10000);
    SPIN(HistoryFailLowDepth, -4000, 4000);
    SPIN(HistoryFailLowDepthMax, 0, 10000);
    SPIN(HistoryFailLowMoveCount, -4000, 4000);
    SPIN(HistoryFailLowEval, -4000, 4000);
    SPIN(HistoryFailLowEvalMargin, -4000, 4000);
    SPIN(HistoryFailLowPriorEval, -4000, 4000);
    SPIN(HistoryFailLowPriorEvalMargin, -4000, 4000);
    SPIN(HistoryFailLowBonusDepth, -4000, 4000);
    SPIN(HistoryFailLowBonusOffset, -4000, 4000);
    SPIN(HistoryFailLowBonusMax, 0, 10000);
    SPIN(HistoryFailLowContinuationScale, 0, 32768);
    SPIN(HistoryFailLowMainScale, 0, 65536);
    SPIN(HistoryPriorCaptureBonus, -10000, 10000);
    SPIN(CorrectionPawnWeight, -50000, 50000);
    SPIN(CorrectionMinorWeight, -50000, 50000);
    SPIN(CorrectionNonPawnWeight, -50000, 50000);
    SPIN(CorrectionContinuationWeight, -50000, 50000);
    SPIN(CorrectionValueDivisor, 1, 1000000);
    SPIN(CorrectionUpdateScale, -10000, 10000);
    SPIN(CorrectionMinorUpdateScale, -1000, 1000);
    SPIN(CorrectionNonPawnUpdateScale, -1000, 1000);
    SPIN(CorrectionContinuation2UpdateScale, -1000, 1000);
    SPIN(CorrectionContinuation4UpdateScale, -1000, 1000);
#undef CHECK
#undef SPIN
}

}  // namespace Stockfish

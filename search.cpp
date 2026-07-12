/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Search Implementation
*/

#include "search.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>

#include "bitboard.h"
#include "evaluate.h"
#include "history.h"
#include "misc.h"
#include "movegen.h"
#include "movepick.h"
#include "position.h"
#include "thread.h"
#include "timeman.h"
#include "tt.h"
#include "tune.h"
#include "types.h"
#include "uci.h"
#include "ucioption.h"

namespace Stockfish {

using namespace Search;

namespace {

// =========================================================================
// TUNABLE SEARCH PARAMETERS
// =========================================================================

// correction_value
int CVPawn = 12153;
int CVMinor = 8620;
int CVNonPawn = 12355;
int CVCont = 7982;
TUNE(CVPawn, CVMinor, CVNonPawn, CVCont);

// update_correction_history
int UCHMinorWeight = 153;
int UCHNonPawnWeight = 187;
int UCHContWeight2 = 126;
int UCHContWeight4 = 63;
TUNE(UCHMinorWeight, UCHNonPawnWeight, UCHContWeight2, UCHContWeight4);

// Ageing main history
int MainHistoryAgeMult = 820; // used as * MainHistoryAgeMult / 1024
TUNE(MainHistoryAgeMult);

// Base array initialization
int ClearCaptHist = -678;
int ClearContCorrHist = 6;
int ClearContHist = -523;
int ReductionsBase = 2763;
TUNE(ClearCaptHist, ClearContHist, ReductionsBase);

// Aspiration window
int AspDeltaBase = 15;
int AspDeltaDiv = 3000;
TUNE(AspDeltaBase, AspDeltaDiv);

// Time management
int TM_FallingBase = 1244;
int TM_FallingAvgSc = 2318;
int TM_FallingIterSc = 950;
int TM_FallingMin = 581;
int TM_FallingMax = 1655;
int TM_StableK = 476;
int TM_StableCenter = 11565;
int TM_TimeRedBase = 640;
int TM_TimeRedMult = 930;
int TM_TimeRedDivBase = 953;
int TM_RedPrevBase = 1500;
int TM_RedDivMult = 2255;
int TM_InstabBase = 1088;
int TM_InstabMult = 2315;
int TM_EffortThresh = 86000;
int TM_EffortHigh = 740;
int TM_EffortLow = 960;
int TM_CapMult = 5044; // represents 504.4 by dividing by 10
TUNE(TM_FallingBase, TM_FallingAvgSc, TM_FallingIterSc, TM_FallingMin, TM_FallingMax, TM_StableK, TM_StableCenter, TM_TimeRedBase, TM_TimeRedMult, TM_TimeRedDivBase, TM_RedPrevBase, TM_RedDivMult, TM_InstabBase, TM_InstabMult, TM_EffortThresh, TM_EffortHigh, TM_EffortLow, TM_CapMult);

// Hindsight eval threshold
int HindsightEvalThresh = 195;
TUNE(HindsightEvalThresh);

// Early quiet move TT cutoff stats update
int TTQuietDepthMult = 119;
int TTQuietDepthOffset = 74;
int TTQuietDepthMax = 855;
int TTQuietDepthBoardMult = 2048; // instead of * 2
int TTQuietContHistMalus = 2014;
int TTQuietContHistBoardMult = 2048; // instead of * 2
TUNE(TTQuietDepthMult, TTQuietDepthOffset, TTQuietDepthMax, TTQuietContHistMalus);

// GHI workaround
int GhiRule50Thresh = 96;
int GhiDepthThresh = 7;
TUNE(GhiRule50Thresh);

// Futility pruning margin (Reverse Futility)
int RFPDepthLimit = 6;
int RFPMarginBase = 217;
TUNE(RFPMarginBase);

// Null move pruning
int NMPDepthThresh = 2;
int NMPBase = 3;
int NMPDiv = 4;

// Capture futility
int CaptFutilityDepthLimit = 7;
int CaptFutilityKingBonus = 100;
int CaptFutilityMarginBase = 218;
int CaptFutilityMarginMult = 223;
int CaptFutilityHistMult = 131;
TUNE(CaptFutilityKingBonus, CaptFutilityMarginBase, CaptFutilityMarginMult, CaptFutilityHistMult);

// Quiet futility move count threshold
int LMPBase = 3;
int LMPImprBase = 2;

// Quiet futility pruning evaluation
int QuietFutilityHistWeight = 71;
int QuietFutilityHistDiv = 2995;
int QuietFutilityMarginBase = 42;
int QuietFutilityMarginMult = 120;
int QuietFutilityDepthLimit = 13;
TUNE(QuietFutilityHistWeight, QuietFutilityHistDiv, QuietFutilityMarginBase, QuietFutilityMarginMult);

// Late Moves Reduction (LMR) Adjustments
int LmrDepthThresh = 2;
int LmrTTPvConst = 2819;
int LmrTTPvNode = 973;
int LmrTTPvValAlpha = 905;
int LmrTTPvDepthBase = 935;
int LmrTTPvDepthCut = 959;
int LmrConst = 691;
int LmrMoveCount = 40;
int LmrCutNodeConst = 3611;
int LmrCutNodeNoTT = 985;
int LmrTTCapture = 1054;
int LmrCutoffCnt1 = 251;
int LmrCutoffCnt2 = 1124;
int LmrCutoffCntAll = 1042;
int LmrTTMovePenalty = 2239;
TUNE(LmrTTPvConst, LmrTTPvNode, LmrTTPvValAlpha, LmrTTPvDepthBase, LmrTTPvDepthCut, LmrConst, LmrMoveCount, LmrCutNodeConst, LmrCutNodeNoTT, LmrTTCapture, LmrCutoffCnt1, LmrCutoffCnt2, LmrCutoffCntAll, LmrTTMovePenalty);

// LMR Stat score
int StatScoreCapMult = 863;
int LmrStatScoreMainHistMult = 2048; // Replaces 2 * mainHistory... (2048 / 1024 = 2)
int LmrStatScoreMult = 428;
int LmrAllNodeMult = 273;
int LmrAllNodeDivMult = 256;
int LmrAllNodeDivBase = 260;
TUNE(StatScoreCapMult, LmrStatScoreMult, LmrAllNodeMult, LmrAllNodeDivMult, LmrAllNodeDivBase);

// LMR deeper search success
int LmrDeeperBase = 48;
int LmrShallowerBase = 9;
int LmrPostContHist = 1426;
int LmrPostContHistBoardMult = 2048; // instead of * 2
TUNE(LmrDeeperBase, LmrShallowerBase, LmrPostContHist);

// Skip LMR full search parameters
int SkipLmrNoTT = 1057;
int SkipLmrThresh1 = 4628;
int SkipLmrThresh2 = 5772;
TUNE(SkipLmrNoTT, SkipLmrThresh1, SkipLmrThresh2);

// TTMove history
int TTMoveHistGood = 805;
int TTMoveHistBad = 787;
TUNE(TTMoveHistGood, TTMoveHistBad);

// Prior quiet countermove bonus
int PriorQuietBonusBase = -232;
int PriorQuietBonusStatDiv = 108;
int PriorQuietBonusDepth = 59;
int PriorQuietBonusDepthMax = 454;
int PriorQuietBonusMoveCount = 169;
int PriorQuietBonusMoveCountThresh = 8;
int PriorQuietBonusNoCheck1 = 145;
int PriorQuietBonusNoCheck1Eval = 110;
int PriorQuietBonusNoCheck2 = 154;
int PriorQuietBonusNoCheck2Eval = 73;
int PriorQuietBonusScaleDepth = 135;
int PriorQuietBonusScaleOffset = 80;
int PriorQuietBonusScaleMax = 1400;
int PriorQuietBonusBoardMult = 2048; // instead of * 2
int PriorQuietBonusContHistMult = 221;
int PriorQuietBonusMainHistMult = 235;
TUNE(PriorQuietBonusBase, PriorQuietBonusStatDiv, PriorQuietBonusDepth, PriorQuietBonusDepthMax, PriorQuietBonusMoveCount, PriorQuietBonusNoCheck1, PriorQuietBonusNoCheck1Eval, PriorQuietBonusNoCheck2, PriorQuietBonusNoCheck2Eval, PriorQuietBonusScaleDepth, PriorQuietBonusScaleOffset, PriorQuietBonusScaleMax, PriorQuietBonusContHistMult, PriorQuietBonusMainHistMult);

// Prior capture countermove bonus
int PriorCaptBonus = 1018;
int PriorCaptBonusBoardMult = 2048; // instead of * 2
TUNE(PriorCaptBonus);

// Non-capture bestmove eval correction
int BestMoveCorrBest = 12;
int BestMoveCorrNotBest = 17;
int BestMoveCorrBonusScale = 1069;
TUNE(BestMoveCorrBest, BestMoveCorrNotBest, BestMoveCorrBonusScale);

// Qsearch
int QS_FutilityBase = 328;
int QS_SeeThresh = 73;
int QS_FutilityMoveCount = 2;
TUNE(QS_FutilityBase, QS_SeeThresh);

// Reductions formulas
int ReductionsDelta = 585;
int ReductionsImpr = 206;
int ReductionsConst = 1133;
TUNE(ReductionsDelta, ReductionsImpr, ReductionsConst);

// Continuation histories
int ContHistWeight0 = 1071;
int ContHistWeight1 = 753;
int ContHistWeight2 = 329;
int ContHistWeight3 = 539;
int ContHistWeight4 = 124;
int ContHistWeight5 = 434;
int ContHistBonusMult = 73;
TUNE(ContHistWeight0, ContHistWeight1, ContHistWeight2, ContHistWeight3, ContHistWeight4, ContHistWeight5, ContHistBonusMult);

int CMHCMult0 = 96;
int CMHCMult1 = 100;
int CMHCMult2 = 100;
int CMHCMult3 = 100;
int CMHCMult4 = 115;
int CMHCMult5 = 118;
int CMHCMult6 = 129;
TUNE(CMHCMult0, CMHCMult1, CMHCMult2, CMHCMult3, CMHCMult4, CMHCMult5, CMHCMult6);

// update_all_stats histories
int HistBonusDepthMult = 128;
int HistBonusOffset = 77;
int HistBonusMax = 1529;
int HistBonusBoardMult = 2048; // instead of * 2

int HistMalusDepthMult = 882;
int HistMalusOffset = 204;
int HistMalusMax = 2122;
int HistMalusBoardMult = 2048; // instead of * 2

int HistMalusBase = 1113;
int HistMalusDecay = 977;
int HistBonusCaptScale = 1286;
int HistMalusPrevScale = 616;
int HistMalusCaptScale = 1559;
int HistBonusQuietContScale = 894;
TUNE(HistBonusDepthMult, HistBonusOffset, HistBonusMax, HistMalusDepthMult, HistMalusOffset, HistMalusMax, HistMalusBase, HistMalusDecay, HistBonusCaptScale, HistMalusPrevScale, HistMalusCaptScale, HistBonusQuietContScale);

// =========================================================================

constexpr uint64_t NODES_LIMIT_OUTPUT = 10'000'000;

constexpr int SEARCHEDLIST_CAPACITY = 32;
using SearchedList                  = ValueList<Move, SEARCHEDLIST_CAPACITY>;

int correction_value(const Worker& w, const Position& pos, const Stack* const ss) {
    const Color us     = pos.side_to_move();
    const auto  m      = (ss - 1)->currentMove;
    const auto& shared = w.sharedHistory;
    const int   pcv    = shared.pawn_correction_entry(pos)[us].pawn;
    const int   micv   = shared.minor_piece_correction_entry(pos)[us].minor;
    int npcv = 0;
    for (int c = 0; c < COLOR_NB; ++c) {
        npcv += shared.nonpawn_correction_entry(Color(c), pos)[us].nonPawn[c];
    }

    const int   cntcv  =
      m.is_ok() ? (*(ss - 2)->continuationCorrectionHistory)[dense_piece(pos.piece_on(m.to_sq()))][m.to_sq()]
                    + (*(ss - 4)->continuationCorrectionHistory)[dense_piece(pos.piece_on(m.to_sq()))][m.to_sq()]
                  : 8;

    return CVPawn * pcv + CVMinor * micv + CVNonPawn * npcv + CVCont * cntcv;
}

// Add correctionHistory value to raw staticEval and guarantee evaluation
// does not hit the tablebase or mate range.
Value to_corrected_static_eval(const Value v, const int cv) {
    return std::clamp(v + cv / 131072, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);
}

void update_correction_history(const Position& pos,
                               Stack* const    ss,
                               Search::Worker& workerThread,
                               const int       bonus) {
    const Move  m  = (ss - 1)->currentMove;
    const Color us = pos.side_to_move();

    auto&         shared        = workerThread.sharedHistory;

    shared.pawn_correction_entry(pos)[us].pawn << bonus;
    shared.minor_piece_correction_entry(pos)[us].minor << bonus * UCHMinorWeight / 128; 
    for (int c = 0; c < COLOR_NB; ++c) {
        shared.nonpawn_correction_entry(Color(c), pos)[us].nonPawn[c] << bonus * UCHNonPawnWeight / 128;
    }

    if (m.is_ok())
    {
        const Square to = m.to_sq();
        const Piece  pc = pos.piece_on(to);
        const int    dp = dense_piece(pc);
        (*(ss - 2)->continuationCorrectionHistory)[dp][to] << bonus * UCHContWeight2 / 128;
        (*(ss - 4)->continuationCorrectionHistory)[dp][to] << bonus * UCHContWeight4 / 128;
    }
}

// Add a small random component to draw evaluations to avoid 3-fold blindness
Value value_draw(size_t nodes) { return VALUE_DRAW - 1 + Value(nodes & 0x2); }

// Forward declarations for helpers defined at the bottom of the file
Value value_to_tt(Value v, int ply);
Value value_from_tt(Value v, int ply, int r50c);
void  update_pv(Move* pv, Move move, const Move* childPv);
void  update_continuation_histories(Stack* ss, Piece pc, Square to, int bonus);
void  update_quiet_histories(const Position& pos, Stack* ss, Search::Worker& workerThread, Move move, int bonus);
void  update_all_stats(const Position& pos, Stack* ss, Search::Worker& workerThread, Move bestMove, Square prevSq, SearchedList& quietsSearched, SearchedList& capturesSearched, Depth depth, Move ttMove);

[[maybe_unused]] bool is_shuffling(Move move, Stack* const ss, const Position& pos) {
    if (pos.capture_stage(move) || pos.rule50_count() < 22)
        return false;
    if (pos.state()->pliesFromNull <= 6 || ss->ply < 32)
        return false;
    return move.from_sq() == (ss - 4)->currentMove.to_sq()
        && (ss - 4)->currentMove.from_sq() == (ss - 8)->currentMove.to_sq();
}

} // namespace

Search::Worker::Worker(SharedState& sharedState, std::unique_ptr<ISearchManager> sm, size_t threadId)
    : sharedHistory(sharedState.sharedHistory), threadIdx(threadId), manager(std::move(sm)), options(sharedState.options), threads(sharedState.threads), tt(sharedState.tt) {
    clear();
}

// Reset histories, usually before a new game
void Search::Worker::clear() {
    mainHistory.fill(0);
    captureHistory.fill(ClearCaptHist);

    ttMoveHistory = 0;

    if (is_mainthread()) {
        sharedHistory.correctionHistory.fill(0);
    }

    for (auto& to : continuationCorrectionHistory)
        for (auto& h : to)
            h.fill(ClearContCorrHist);

    for (bool inCheck : {false, true})
        for (int c : {0, 1})
            for (auto& to : continuationHistory[inCheck][c])
                for (auto& h : to)
                    h.fill(ClearContHist);

    for (size_t i = 1; i < reductions.size(); ++i)
        reductions[i] = int(ReductionsBase / 128.0 * std::log(i));
}

// Called when the program receives the UCI 'go' command.
// It searches from the root position and outputs the "bestmove".
void Search::Worker::start_searching() {
    lastIterationPV.clear();

    // Non-main threads go directly to iterative_deepening()
    if (!is_mainthread()) {
        iterative_deepening();
        return;
    }

    // Initialize Time Management
    main_manager()->tm.init(limits, rootPos.side_to_move(), rootPos.game_ply(), options,
                            main_manager()->originalTimeAdjust);
    
    // Age out old TT entries
    tt.new_search(); 

    if (rootMoves.empty()) {
        rootMoves.emplace_back(Move::none());
        Value v = rootPos.checkers() ? -VALUE_MATE : VALUE_DRAW;
        main_manager()->updates.onUpdateNoMoves({0, make_score(v, v)});
        main_manager()->updates.onBestmove(UCIEngine::move(Move::none()), "");
        return;
    }

    // Main thread starts non-main threads, and begins own search.
    threads.start_searching();
    bool uciPvSent = iterative_deepening();

    // Wait until the GUI sends a "stop" or "ponderhit" command.
    while (!threads.stop && (main_manager()->ponder || limits.infinite)) {}

    threads.stop = true;
    threads.wait_for_search_finished();

    // When playing in 'nodes as time' mode, subtract the searched nodes from the available ones
    if (limits.npmsec)
        main_manager()->tm.advance_nodes_time(threads.nodes_searched() - limits.inc[rootPos.side_to_move()]);

    Worker* bestThread = this;
    if (int(options["MultiPV"]) == 1 && !limits.depth && rootMoves[0].pv[0] != Move::none())
        bestThread = threads.get_best_thread()->worker.get();

    main_manager()->bestPreviousScore        = bestThread->rootMoves[0].score;
    main_manager()->bestPreviousAverageScore = bestThread->rootMoves[0].averageScore;

    std::string ponder = "";
    if (bestThread->rootMoves[0].pv.size() > 1)
        ponder = UCIEngine::move(bestThread->rootMoves[0].pv[1]);

    if (!uciPvSent || bestThread != this)
        main_manager()->pv(*bestThread, threads, tt, bestThread->completedDepth);

    auto bestmove = UCIEngine::move(bestThread->rootMoves[0].pv[0]);
    main_manager()->updates.onBestmove(bestmove, ponder);
}

// Main iterative deepening loop. It calls search() repeatedly with increasing depth 
// until the allocated thinking time has been consumed or the user stops the search.
bool Search::Worker::iterative_deepening() {
    SearchManager* mainThread = (is_mainthread() ? main_manager() : nullptr);
    Move pv[MAX_PLY + 1];

    Depth lastBestMoveDepth = 0;
    double timeReduction = 1, totBestMoveChanges = 0;
    int    iterIdx = 0;
    bool   uciPvSent = false;

    Value alpha, beta, bestValue = -VALUE_INFINITE;

    // Search stack setup
    Stack stack[MAX_PLY + 10] = {};
    Stack* ss = stack + 7;
    for (int i = 7; i > 0; --i) {
        (ss - i)->staticEval = VALUE_NONE;
        (ss - i)->statScore = 0;
        (ss - i)->continuationHistory = &continuationHistory[0][0][0][0];
        (ss - i)->continuationCorrectionHistory = &continuationCorrectionHistory[0][0];
    }
    for (int i = 0; i <= MAX_PLY + 2; ++i) (ss + i)->ply = i;
    ss->pv = pv;

    if (mainThread) 
    {
        if (mainThread->bestPreviousScore == VALUE_INFINITE)
            mainThread->iterValue.fill(VALUE_ZERO);
        else
            mainThread->iterValue.fill(mainThread->bestPreviousScore);
    }

    size_t multiPV = std::min(size_t(options["MultiPV"]), rootMoves.size());

    /*
    // [COMMENTED OUT] Stockfish 18 tracker for aspiration window depth reductions
    int searchAgainCounter = 0;
    */

    // Age the main history
    for (int c = 0; c < COLOR_NB; ++c)
        for (int i = 0; i < MOVE_HISTORY_SIZE; i++)
            mainHistory[Color(c)][i] = mainHistory[Color(c)][i] * MainHistoryAgeMult / 1024;

    // Iterative deepening loop until requested to stop or the target depth is reached
    while (++rootDepth < MAX_PLY && !threads.stop && !(limits.depth && mainThread && rootDepth > limits.depth)) {

        if (mainThread) {
            totBestMoveChanges /= 2;
            uciPvSent = false;
        }

        // Save the last iteration's scores before searching the new PV line
        for (RootMove& rm : rootMoves)
            rm.previousScore = rm.score;

        pvIdx = 0;
        pvLast = 0;

        /*
        // [COMMENTED OUT] Update the search again counter
        if (!threads.increaseDepth)
            searchAgainCounter++;
        */

        // MultiPV loop. We perform a full root search for each PV line
        for (pvIdx = 0; pvIdx < multiPV; ++pvIdx) {
            selDepth = 0;

            // Reset aspiration window starting size
            int delta = AspDeltaBase + threadIdx % 8 + std::abs(rootMoves[pvIdx].meanSquaredScore) / AspDeltaDiv;
            Value avg = rootMoves[pvIdx].averageScore;
            alpha     = std::max(avg - delta, -VALUE_INFINITE);
            beta      = std::min(avg + delta, VALUE_INFINITE);

            // Start with a small aspiration window and, in the case of a fail
            // high/low, re-search with a bigger window until we don't fail
            // high/low anymore.
            int failedHighCnt = 0;
            while (true) {
                
                /*
                // [COMMENTED OUT] Stockfish 18 depth adjustment for aspiration window re-searches.
                //
                // Note for 4PC: Modern Stockfish reaches very high depths (30+) and uses Late 
                // Move Reductions (LMR). Lowering the depth by 1 or 2 plies on a fail-high 
                // saves time and is safe there. However, since this 4PC engine searches at 
                // much shallower true depths and lacks LMR, reducing the depth here causes it to 
                // accept shallow scores as the "best" for the current rootDepth, causing huge Elo drops.
                // Always re-search at full rootDepth until LMR/extensions are fully implemented.

                Depth adjustedDepth = std::max(1, rootDepth - failedHighCnt - 3 * (searchAgainCounter + 1) / 4);
                */

                // Use strict rootDepth instead of adjustedDepth
                rootDelta = beta - alpha;
                bestValue = search<Root>(rootPos, ss, alpha, beta, rootDepth, false);

                // Bring the best move to the front
                std::stable_sort(rootMoves.begin() + pvIdx, rootMoves.begin() + rootMoves.size());

                if (threads.stop) break;

                // When failing high/low give some update before a re-search.
                if (mainThread && multiPV == 1 && (bestValue <= alpha || bestValue >= beta)
                    && nodes > NODES_LIMIT_OUTPUT)
                    main_manager()->pv(*this, threads, tt, rootDepth);

                // In case of failing low/high increase aspiration window and re-search,
                // otherwise exit the loop.
                if (bestValue <= alpha) {
                    beta  = alpha;
                    alpha = std::max(bestValue - delta, -VALUE_INFINITE);

                    failedHighCnt = 0;
                    if (mainThread)
                        mainThread->stopOnPonderhit = false;
                } else if (bestValue >= beta) {
                    alpha = std::max(beta - delta, alpha);
                    beta  = std::min(bestValue + delta, VALUE_INFINITE);
                    ++failedHighCnt;
                } else {
                    break; // Score is within the bounds, search for this depth is done
                }

                delta += delta / 3;

                assert(alpha >= -VALUE_INFINITE && beta <= VALUE_INFINITE);
            }

            // Sort the PV lines searched so far so the GUI shows them in score order
            std::stable_sort(rootMoves.begin(), rootMoves.begin() + pvIdx + 1);

            if (mainThread && !threads.stop && (pvIdx + 1 == multiPV || nodes > NODES_LIMIT_OUTPUT)) {
                main_manager()->pv(*this, threads, tt, rootDepth);
                uciPvSent = (pvIdx + 1 == multiPV);
            }

            if (threads.stop) break;
        }

        if (!threads.stop) {
            completedDepth = rootDepth;

            // Track how long the best move has been stable for time reduction scaling
            if (lastIterationPV.empty() || rootMoves[0].pv[0] != lastIterationPV[0])
                lastBestMoveDepth = rootDepth;

            lastIterationPV = rootMoves[0].pv;
        }
        // A mated-in score from an aborted search cannot be trusted: the loss
        // could be delayed or refuted upon exploring the remaining root-moves.
        // Thus here we roll back to the score from the previous iteration.
        else if (rootMoves[0].score != -VALUE_INFINITE && is_loss(rootMoves[0].score)) {
            // Bring the last best move to the front for best thread selection.
            if (!lastIterationPV.empty()) {
                auto it = std::find_if(rootMoves.begin(), rootMoves.end(),
                                       [&](const RootMove& rm) { return rm == lastIterationPV[0]; });
                if (it != rootMoves.end()) {
                    std::rotate(rootMoves.begin(), it, it + 1);
                }
                
                rootMoves[0].pv    = lastIterationPV;
                rootMoves[0].score = rootMoves[0].uciScore = rootMoves[0].previousScore;

                if (mainThread)
                    uciPvSent = true;
            }
            // For an aborted d1 search we label the loss score as inexact.
            else if (!rootMoves[0].scoreLowerbound) {
                rootMoves[0].scoreUpperbound = true;
            }
        }

        // Have we found a "mate in x" after a completed iteration?
        if (limits.mate && !threads.stop
            && ((rootMoves[0].score >= VALUE_MATE_IN_MAX_PLY && VALUE_MATE - rootMoves[0].score <= 2 * limits.mate)
                || (rootMoves[0].score <= VALUE_MATED_IN_MAX_PLY && VALUE_MATE + rootMoves[0].score <= 2 * limits.mate)))
            threads.stop = true;

        if (!mainThread) 
            continue;

        // Use part of the gained time from a previous stable move for the current move
        for (auto&& th : threads) {
            totBestMoveChanges += th->worker->bestMoveChanges;
            th->worker->bestMoveChanges = 0;
        }

        // Do we have time for the next iteration? Can we stop searching now?
        if (limits.use_time_management() && !threads.stop && !mainThread->stopOnPonderhit) 
        {
            uint64_t nodesEffort = rootMoves[0].effort * 100000 / std::max(uint64_t(1), uint64_t(nodes));

            double fallingEval = (TM_FallingBase / 100.0 + (TM_FallingAvgSc / 1000.0) * (mainThread->bestPreviousAverageScore - bestValue)
                                  + (TM_FallingIterSc / 1000.0) * (mainThread->iterValue[iterIdx] - bestValue))
                               / 100.0;
            fallingEval = std::clamp(fallingEval, TM_FallingMin / 1000.0, TM_FallingMax / 1000.0);

            // If the bestMove is stable over several iterations, reduce time accordingly
            double k      = TM_StableK / 1000.0;
            double center = lastBestMoveDepth + TM_StableCenter / 1000.0;

            timeReduction = TM_TimeRedBase / 1000.0 + (TM_TimeRedMult / 1000.0) / (TM_TimeRedDivBase / 1000.0 + std::exp(-k * (completedDepth - center)));

            double reduction = (TM_RedPrevBase / 1000.0 + mainThread->previousTimeReduction) / ((TM_RedDivMult / 1000.0) * timeReduction);

            double bestMoveInstability = TM_InstabBase / 1000.0 + (TM_InstabMult / 1000.0) * totBestMoveChanges / threads.size();

            double highBestMoveEffort = nodesEffort > (uint64_t)TM_EffortThresh ? TM_EffortHigh / 1000.0 : TM_EffortLow / 1000.0;

            double totalTime = mainThread->tm.optimum() * fallingEval * reduction
                             * bestMoveInstability * highBestMoveEffort;

            // Cap used time in case of a single legal move for a better viewer experience
            if (rootMoves.size() == 1)
                totalTime = std::min(TM_CapMult / 10.0, totalTime);

            auto elapsedTime = elapsed();

            if (elapsedTime > std::min(totalTime, (double)mainThread->tm.maximum())) {
                if (mainThread->ponder) mainThread->stopOnPonderhit = true;
                else threads.stop = true;
            } else {
                threads.increaseDepth = mainThread->ponder || elapsedTime <= totalTime * 0.50;
            }
        }

        mainThread->iterValue[iterIdx] = bestValue;
        iterIdx                        = (iterIdx + 1) & 3;
    }

    if (!mainThread) 
        return false;

    mainThread->previousTimeReduction = timeReduction;
    return uciPvSent;
}

void Search::Worker::do_move(Position& pos, const Move move, StateInfo& st, Stack* const ss) {
    do_move(pos, move, st, pos.gives_check(move), ss);
}

void Search::Worker::do_move(Position& pos, const Move move, StateInfo& st, const bool givesCheck, Stack* const ss) {
    (void)givesCheck; // Prevent unused parameter warning until fully integrated
    
    bool capture = pos.capture_stage(move);
    Piece pc = pos.piece_on(move.from_sq()); // Grab piece before making move

    // Preferable over fetch_add to avoid locking instructions
    nodes.store(nodes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    
    pos.do_move(move, st, &tt);

    if (ss != nullptr) {
        ss->currentMove = move;
        ss->continuationHistory = &continuationHistory[ss->inCheck][capture][dense_piece(pc)][move.to_sq()];
        ss->continuationCorrectionHistory = &continuationCorrectionHistory[dense_piece(pc)][move.to_sq()];
    }
}

void Search::Worker::do_null_move(Position& pos, StateInfo& st, Stack* const ss) {
    pos.do_null_move(st);
    if (ss != nullptr) {
        ss->currentMove = Move::null();
        ss->continuationHistory = &continuationHistory[0][0][0][0];
        ss->continuationCorrectionHistory = &continuationCorrectionHistory[0][0];
    }
}

void Search::Worker::undo_null_move(Position& pos) {
    pos.undo_null_move();
}

void Search::Worker::undo_move(Position& pos, const Move move) {
    pos.undo_move(move);
}

// Main search function for both PV and non-PV nodes. Currently implements
// a stripped-down Alpha-Beta + Principal Variation Search (PVS) framework.
template<NodeType nodeType>
Value Search::Worker::search(Position& pos, Stack* ss, Value alpha, Value beta, Depth depth, bool cutNode) {
    
    constexpr bool PvNode   = nodeType != NonPV;
    constexpr bool rootNode = nodeType == Root;
    const bool     allNode  = !(PvNode || cutNode);

    // Dive into quiescence search when the depth reaches zero
    if (depth <= 0)
        return qsearch<PvNode ? PV : NonPV>(pos, ss, alpha, beta);

    // Limit the depth if extensions made it too large
    depth = std::min(depth, MAX_PLY - 1);

    Move pv[MAX_PLY + 1];
    StateInfo st;

    Key   posKey;
    Move  move, excludedMove, bestMove;
    Depth extension, newDepth;
    Value bestValue, value, eval;
    bool  givesCheck, capture, improving, ttCapture, opponentWorsening;
    int   priorReduction;
    Piece movedPiece;

    SearchedList capturesSearched;
    SearchedList quietsSearched;

    // Step 1. Initialize node
    ss->inCheck   = pos.checkers().operator bool();

    Color us = pos.side_to_move();
    Color partner = (us == RED) ? YELLOW : (us == YELLOW) ? RED : (us == BLUE) ? GREEN : BLUE;
    bool partnerInCheck = pos.count<KING>(partner) == 1 && pos.attackers_to_exist(pos.square<KING>(partner), pos.pieces(), ~team_of(us));

    Color enemy1 = (us == RED) ? BLUE : (us == BLUE) ? YELLOW : (us == YELLOW) ? GREEN : RED;
    bool enemy1InCheck = pos.count<KING>(enemy1) == 1 && pos.attackers_to_exist(pos.square<KING>(enemy1), pos.pieces(), ~team_of(enemy1));

    bool priorCapture = ((ss - 1)->currentMove).is_ok() && (((ss - 1)->currentMove).type_of() == EN_PASSANT || pos.captured_piece() != NO_PIECE);
    Square prevSq = ((ss - 1)->currentMove).is_ok() ? ((ss - 1)->currentMove).to_sq() : SQ_NONE;
    ss->moveCount = 0;
    ss->statScore = 0;
    bestValue     = -VALUE_INFINITE;
    bestMove      = Move::none();
    excludedMove  = ss->excludedMove;

    ss->followPV = rootNode 
                || ((ss - 1)->followPV && static_cast<size_t>(ss->ply - 1) < lastIterationPV.size() 
                    && (ss - 1)->currentMove == lastIterationPV[ss->ply - 1]);

    priorReduction = (ss - 1)->reduction;
    (ss - 1)->reduction = 0;
    (ss + 2)->cutoffCnt = 0;
    
    // Check for the available remaining time
    if (is_mainthread())
        main_manager()->check_time(*this);

    // Used to send selDepth info to GUI
    if (PvNode && selDepth < ss->ply + 1) 
        selDepth = ss->ply + 1;

    if (!rootNode) {
        // Step 2. 4PC: Check for immediate game end (King capture)
        // In 4PC, kings can be left exposed to another player due to turn interleaving.
        Value gameEndVal;
        if (pos.is_immediate_game_end(gameEndVal, ss->ply)) {
            return gameEndVal;
        }

        // Step 3. Check for aborted search and immediate draw
        if (threads.stop.load(std::memory_order_relaxed) || pos.is_draw(ss->ply) || ss->ply >= MAX_PLY)
            return (ss->ply >= MAX_PLY && !ss->inCheck) ? evaluate(pos) : value_draw(nodes);

        // Step 4. Mate distance pruning
        alpha = std::max(mated_in(ss->ply), alpha);
        beta  = std::min(mate_in(ss->ply + 1), beta);
        if (alpha >= beta) return alpha;
    }

    // Step 5. Transposition table lookup
    posKey = pos.key();
    auto [ttHit, ttData, ttWriter] = tt.probe(posKey);

    ss->ttHit = ttHit;
    ttData.move = rootNode ? rootMoves[pvIdx].pv[0] : ttHit ? ttData.move : Move::none();
    ttData.value = ttHit ? value_from_tt(ttData.value, ss->ply, pos.rule50_count()) : VALUE_NONE;
    ss->ttPv = excludedMove ? ss->ttPv : PvNode || (ttHit && ttData.is_pv);
    ttCapture = ttData.move && pos.capture_stage(ttData.move);

    // Step 6. Static evaluation of the position
    Value unadjustedStaticEval = VALUE_NONE;
    const auto correctionValue = correction_value(*this, pos, ss);

    if (ss->inCheck) {
        ss->staticEval = eval = (ss - 2)->staticEval;
    } else if (excludedMove) {
        unadjustedStaticEval = eval = ss->staticEval;
    } else if (ss->ttHit) {
        unadjustedStaticEval = ttData.eval;
        if (!is_valid(unadjustedStaticEval))
            unadjustedStaticEval = evaluate(pos);
        
        ss->staticEval = eval = to_corrected_static_eval(unadjustedStaticEval, correctionValue);

        if (is_valid(ttData.value) && (ttData.bound & (ttData.value > eval ? BOUND_LOWER : BOUND_UPPER)))
            eval = ttData.value;
    } else {
        unadjustedStaticEval = evaluate(pos);
        ss->staticEval = eval = to_corrected_static_eval(unadjustedStaticEval, correctionValue);

        ttWriter.write(posKey, VALUE_NONE, ss->ttPv, BOUND_NONE, DEPTH_UNSEARCHED, Move::none(), unadjustedStaticEval, tt.generation());
    }

    improving = ss->staticEval > (ss - 2)->staticEval;
    opponentWorsening = ss->staticEval > -(ss - 1)->staticEval;

    // Hindsight adjustment of reductions based on static evaluation difference.
    if (priorReduction >= 3 && !opponentWorsening)
        depth++;
    if (priorReduction >= 2 && depth >= 2 && ss->staticEval + (ss - 1)->staticEval > HindsightEvalThresh)
        depth--;

    // At non-PV nodes we check for an early TT cutoff
    if (!PvNode && !excludedMove && ttData.depth > depth - (ttData.value <= beta)
        && is_valid(ttData.value)
        && (ttData.bound & (ttData.value >= beta ? BOUND_LOWER : BOUND_UPPER))
        && (cutNode == (ttData.value >= beta) || depth > 5))
    {
        // If ttMove is quiet, update move sorting heuristics on TT hit
        if (ttData.move && ttData.value >= beta) {
            if (!ttCapture)
                update_quiet_histories(pos, ss, *this, ttData.move, std::min(TTQuietDepthMult * depth - TTQuietDepthOffset, TTQuietDepthMax) * TTQuietDepthBoardMult / 1024);

            // Extra penalty for early quiet moves of the previous ply
            if (prevSq != SQ_NONE && (ss - 1)->moveCount < 4 && !priorCapture)
                update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, -TTQuietContHistMalus * TTQuietContHistBoardMult / 1024);
        }

        // Partial workaround for the graph history interaction problem
        // For high rule50 counts don't produce transposition table cutoffs.
        if (pos.rule50_count() < GhiRule50Thresh)
        {
            if (depth >= GhiDepthThresh && ttData.move && pos.pseudo_legal(ttData.move) && pos.legal(ttData.move)
                && !is_decisive(ttData.value))
            {
                pos.do_move(ttData.move, st);
                Key nextPosKey = pos.key();
                auto [ttHitNext, ttDataNext, ttWriterNext] = tt.probe(nextPosKey);
                pos.undo_move(ttData.move);

                if (!is_valid(ttDataNext.value))
                    return ttData.value;

                if ((ttData.value >= beta) == (-ttDataNext.value >= beta))
                    return ttData.value;
            }
            else
                return ttData.value;
        }
    }
    
    // Step 6.5. Futility pruning: child node (Reverse Futility Pruning)
    // If the static evaluation is high enough above beta, we assume the node
    // will fail high. We use Stockfish 11's safe margins and restrict it
    // to shallow depths. Crucially, we avoid pruning ttPv nodes.
    if (!PvNode
        && !ss->inCheck
        && !partnerInCheck
        && !ss->ttPv
        && !excludedMove
        && depth < RFPDepthLimit
        && eval - Value(RFPMarginBase * (depth - improving)) >= beta
        && eval < VALUE_KNOWN_WIN)
    {
        return eval;
    }

    // Step 7. Null move search
    // If the opponent is not threatening us and we have enough material,
    // we can pass the turn to see if the opponent can actually do damage.
    // If they cannot (the null move search still fails high), we can safely prune.
    if (!PvNode 
        && !ss->inCheck 
        && ss->staticEval >= beta
        && !excludedMove
        && (ss - 1)->currentMove != Move::null()
        && pos.non_pawn_material(us) > VALUE_ZERO
        && beta > -VALUE_KNOWN_WIN
        && beta < VALUE_KNOWN_WIN
        && depth >= NMPDepthThresh)
    {
        ss->currentMove = Move::null();
        
        // Null move dynamic reduction based on depth and evaluation margin.
        Depth R = NMPBase + depth / NMPDiv;
        
        do_null_move(pos, st, ss);

        // Perform a zero-window search 
        Value nullValue = -search<NonPV>(pos, ss + 1, -beta, -beta + 1, depth - R, !cutNode);

        undo_null_move(pos);

        if (nullValue >= beta) {
            // Do not return unproven mate scores; clamp to beta
            return nullValue >= VALUE_MATE_IN_MAX_PLY ? beta : nullValue;
        }
    }

    improving |= ss->staticEval >= beta;

    // // Step 7.5. Internal iterative reductions (Commented out for now because strength tests don't show a clear elo gain)
    // // At sufficient depth, reduce depth for PV/Cut nodes without a TTMove.
    // if (!ss->followPV && !allNode && depth >= 6 && !ttData.move && priorReduction <= 3)
    //     depth--;

    const PieceToHistory* contHist[] = {
      (ss - 1)->continuationHistory, (ss - 2)->continuationHistory, (ss - 3)->continuationHistory,
      (ss - 4)->continuationHistory, (ss - 5)->continuationHistory, (ss - 6)->continuationHistory};

    // Prepare to search the moves
    MovePicker mp(pos, ttData.move, depth, &mainHistory, &captureHistory, contHist);

    value = bestValue;
    int moveCount = 0;

    if (PvNode) (ss + 1)->pv = pv;

    // Step 8. Loop through all pseudo-legal moves until no moves remain or a beta cutoff occurs.
    while ((move = mp.next_move()) != Move::none()) {
        assert(move.is_ok());

        if (move == excludedMove)
            continue;

        // Check for legality
        if (!pos.legal(move)) continue;

        // At root obey the "searchmoves" option and skip moves not listed in Root
        // Move List. In MultiPV mode we also skip PV moves that have been already
        // searched.
        if (rootNode && !std::count(rootMoves.begin() + pvIdx, rootMoves.begin() + rootMoves.size(), move))
            continue;

        ss->moveCount = ++moveCount;
        
        if (rootNode && is_mainthread() && nodes > NODES_LIMIT_OUTPUT)
            main_manager()->updates.onIter({depth, UCIEngine::move(move), moveCount + pvIdx});

        if (PvNode) (ss + 1)->pv[0] = Move::none();

        extension = 0;
        capture    = pos.capture_stage(move);
        movedPiece = pos.moved_piece(move);
        givesCheck = pos.gives_check(move);

        // Calculate new depth for this move
        newDepth = depth - 1;

        int delta = beta - alpha;
        int r = reduction(improving, depth, moveCount, delta);

        if (ss->ttPv) r += 1013;

        // Step 8.5. Pruning at shallow depths
        // If we have searched enough moves at a shallow depth, or if the move
        // lacks the historical success and evaluation to improve alpha, we skip it.
        if (!rootNode
            && !ss->inCheck
            && !is_loss(bestValue))
        {
            // Reduced depth of the next LMR search
            int lmrDepth = newDepth - r / 1024;

            if (capture || givesCheck)
            {
                PieceType capturedType = type_of(pos.piece_on(move.to_sq()));
                if (move.type_of() == EN_PASSANT) capturedType = PAWN;

                int captHist = captureHistory[movedPiece][move.to_sq()][capturedType];

                // Futility pruning for captures
                if (!givesCheck && lmrDepth < CaptFutilityDepthLimit && !enemy1InCheck)
                {
                    int capVal = (capturedType == KING) ? int(QueenValueMg) + CaptFutilityKingBonus : int(PieceValue[make_piece(RED, capturedType)]);

                    Value futilityValue = ss->staticEval + CaptFutilityMarginBase + CaptFutilityMarginMult * lmrDepth
                                        + capVal + CaptFutilityHistMult * captHist / 1024;

                    if (futilityValue <= alpha)
                        continue;
                }
            }
            else
            {
                int lmpThreshold = (LMPBase + depth * depth) / (LMPImprBase - improving);
                
                // Skip quiet moves if movecount exceeds our threshold
                if (moveCount > lmpThreshold) {
                    mp.skip_quiet_moves(); // Tell MovePicker to stop generating quiets
                    continue;              // Skip this current move as well
                }

                if (!ss->followPV || !PvNode) {

                    int history = (*contHist[0])[dense_piece(movedPiece)][move.to_sq()]
                                + (*contHist[1])[dense_piece(movedPiece)][move.to_sq()];

                    history += QuietFutilityHistWeight * mainHistory[us][move.raw() & 0xFFFF] / 32;

                    lmrDepth += history / QuietFutilityHistDiv;

                    Value futilityValue = ss->staticEval + QuietFutilityMarginBase + QuietFutilityMarginMult * lmrDepth;
                    
                    // Extra safety margins based on bestMove absence and failing high eval
                    // (Commented out for now since it's unclear whether this adds elo)
                    /*
                    futilityValue += 151 * (bestMove == Move::none())
                                   + 86 * (ss->staticEval > alpha);
                    */

                    // Futility pruning: parent node
                    if (lmrDepth < QuietFutilityDepthLimit && futilityValue <= alpha) {
                        
                        // Artificially raise the node's bestValue to the futilityValue
                        // (Commented out for now since it's unclear whether this adds elo)
                        /*
                        if (bestValue <= futilityValue && !is_decisive(bestValue)
                            && !is_win(futilityValue))
                            bestValue = futilityValue;
                        */
                        
                        continue;
                    }
                }
            }
        }

        // Step 8.75. Singular extension search.
        // (Commented out for now since it doesn't add elo)
        /*
        if (!rootNode && move == ttData.move && !excludedMove && depth >= 6 + ss->ttPv
            && is_valid(ttData.value) && !is_decisive(ttData.value) && (ttData.bound & BOUND_LOWER)
            && ttData.depth >= depth - 3 && !is_shuffling(move, ss, pos))
        {
            Value singularBeta  = ttData.value - (60 + 66 * (ss->ttPv && !PvNode)) * depth / 55;
            Depth singularDepth = newDepth / 2;

            ss->excludedMove = move;
            value = search<NonPV>(pos, ss, singularBeta - 1, singularBeta, singularDepth, cutNode);
            ss->excludedMove = Move::none();

            if (value < singularBeta)
            {
                int corrValAdj   = std::abs(correctionValue) / 210590;
                int doubleMargin = -4 + 212 * PvNode - 182 * !ttCapture - corrValAdj
                                 - 906 * ttMoveHistory / 116517 - (ss->ply > rootDepth) * 44;
                int tripleMargin = 73 + 320 * PvNode - 218 * !ttCapture + 92 * ss->ttPv - corrValAdj
                                 - (ss->ply > rootDepth) * 45;

                extension =
                  1 + (value < singularBeta - doubleMargin) + (value < singularBeta - tripleMargin);

                depth++;
            }
            else if (value >= beta && !is_decisive(value))
            {
                ttMoveHistory << std::max(-424 - 107 * depth, -3375);
                return value;
            }
            else if (ttData.value >= beta)
                extension = -2;  // Tuned for HCE (was -3)
            else if (cutNode)
                extension = -1;  // Tuned for HCE (was -2)
        } 
        */

        // Capture state variables before making the move so we can score properly afterwards
        PieceType capturedType = PAWN;
        if (capture) {
            capturedType = type_of(pos.piece_on(move.to_sq()));
            if (move.type_of() == EN_PASSANT) capturedType = PAWN;
        }

        // Step 9. Make the move
        do_move(pos, move, st, givesCheck, ss);

        // Add extension to new depth
        newDepth += extension;
        uint64_t nodeCount = rootNode ? uint64_t(nodes) : 0;

        // Decrease/increase reduction for various factors
        if (ss->ttPv)
            r -= LmrTTPvConst + PvNode * LmrTTPvNode + (ttData.value > alpha) * LmrTTPvValAlpha
               + (ttData.depth >= depth) * (LmrTTPvDepthBase + cutNode * LmrTTPvDepthCut);

        r += LmrConst;
        r -= moveCount * LmrMoveCount;

        if (cutNode)
            r += LmrCutNodeConst + LmrCutNodeNoTT * !ttData.move;

        if (ttCapture)
            r += LmrTTCapture;

        if ((ss + 1)->cutoffCnt > 1)
            r += LmrCutoffCnt1 + LmrCutoffCnt2 * ((ss + 1)->cutoffCnt > 2) + LmrCutoffCntAll * allNode;

        if (move == ttData.move)
            r -= LmrTTMovePenalty;

        // Calculate statScore safely after the SE sub-search and reductions evaluation
        if (capture) {
            int capVal = (capturedType == KING) ? int(QueenValueMg) + 100 : int(PieceValue[make_piece(RED, capturedType)]);
            
            ss->statScore = StatScoreCapMult * capVal / 128
                          + captureHistory[movedPiece][move.to_sq()][capturedType];
        } else {
            ss->statScore = LmrStatScoreMainHistMult * mainHistory[us][move.raw() & 0xFFFF] / 1024
                          + (*contHist[0])[dense_piece(movedPiece)][move.to_sq()]
                          + (*contHist[1])[dense_piece(movedPiece)][move.to_sq()];
        }

        r -= ss->statScore * LmrStatScoreMult / 4096;

        if (allNode)
            r += r * LmrAllNodeMult / (LmrAllNodeDivMult * depth + LmrAllNodeDivBase);

        // Step 10. Late moves reduction / extension (LMR)
        if (depth >= LmrDepthThresh && moveCount > 1 && !givesCheck) {
            Depth d = std::max(1, std::min(newDepth - r / 1024, newDepth + 2)) + PvNode;

            ss->reduction = newDepth - d;
            value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha, d, true);
            ss->reduction = 0;

            // Do a full-depth search when reduced LMR search fails high
            if (value > alpha) {
                const bool doDeeperSearch    = d < newDepth && value > bestValue + LmrDeeperBase;
                const bool doShallowerSearch = value < bestValue + LmrShallowerBase;

                newDepth += doDeeperSearch - doShallowerSearch;

                if (newDepth > d)
                    value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha, newDepth, !cutNode);

                // Post LMR continuation history updates
                update_continuation_histories(ss, movedPiece, move.to_sq(), LmrPostContHist * LmrPostContHistBoardMult / 1024);
            }
        } 
        // Step 11. Full-depth search when LMR is skipped
        else if (!PvNode || moveCount > 1) {
            if (!ttData.move) r += SkipLmrNoTT;

            value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha,
                                   newDepth - (r > SkipLmrThresh1) - (r > SkipLmrThresh2 && newDepth > 2), !cutNode);
        }

        // For PV nodes only, do a full PV search on the first move or after a fail high
        if (PvNode && (moveCount == 1 || value > alpha)) {
            (ss + 1)->pv = pv;
            (ss + 1)->pv[0] = Move::none();

            if (move == ttData.move
                && ((is_valid(ttData.value) && is_decisive(ttData.value) && ttData.depth > 0)
                    || ttData.depth > 1))
                newDepth = std::max(newDepth, 1);

            value = -search<PV>(pos, ss + 1, -beta, -alpha, newDepth, false);
        }

        // Step 12. Undo move
        undo_move(pos, move);

        // Finished searching the move. If a stop occurred, return immediately.
        if (threads.stop.load(std::memory_order_relaxed))
            return VALUE_ZERO;

        // Step 13. Check for a new best move
        if (rootNode) {
            RootMove& rm = *std::find(rootMoves.begin(), rootMoves.end(), move);
            rm.effort += uint64_t(nodes) - nodeCount;
            
            // Update average score and mean squared score to compute future window size
            rm.averageScore = rm.averageScore != -VALUE_INFINITE ? (value + rm.averageScore) / 2 : value;

            rm.meanSquaredScore = rm.meanSquaredScore != -VALUE_INFINITE * VALUE_INFINITE
                                  ? (value * std::abs(value) + rm.meanSquaredScore) / 2
                                  : value * std::abs(value);

            // PV move or new best move?
            if (moveCount == 1 || value > alpha) {
                rm.score = rm.uciScore = value;
                rm.selDepth = selDepth;
                
                rm.scoreLowerbound = rm.scoreUpperbound = false;

                if (value >= beta) {
                    rm.scoreLowerbound = true;
                    rm.uciScore = beta;
                } else if (value <= alpha) {
                    rm.scoreUpperbound = true;
                    rm.uciScore = alpha;
                }
                
                rm.pv.resize(1);
                for (Move* m = (ss + 1)->pv; *m != Move::none(); ++m)
                    rm.pv.push_back(*m);
                    
                if (moveCount > 1 && !pvIdx) ++bestMoveChanges;
            } else {
                rm.score = -VALUE_INFINITE;
            }
        }

        if (value > bestValue) {
            bestValue = value;
            if (value > alpha) {
                bestMove = move;
                if (PvNode && !rootNode) update_pv(ss->pv, move, (ss + 1)->pv);
                
                alpha = value;
                if (value >= beta) {
                    ss->cutoffCnt += (extension < 2) || PvNode;
                    break; // Beta cutoff
                }
            }
        }

        if (move != bestMove && moveCount <= SEARCHEDLIST_CAPACITY) {
            if (capture)
                capturesSearched.push_back(move);
            else
                quietsSearched.push_back(move);
        }
    }

    // // Adjust best value for fail high cases 
    // // (Commented out for now since strength tests indicate that it might be causing a slight regression)
    // if (bestValue >= beta && !is_decisive(bestValue) && !is_decisive(alpha))
    //     bestValue = (bestValue * depth + beta) / (depth + 1);

    // Step 14. Checkmate and stalemate resolution
    if (moveCount == 0) {
        bestValue = excludedMove ? alpha : ss->inCheck ? mated_in(ss->ply) : VALUE_DRAW;
    } else if (bestMove) {
        // If there is a move that produces search value greater than alpha,
        // we update the stats of searched moves.
        update_all_stats(pos, ss, *this, bestMove, prevSq, quietsSearched, capturesSearched, depth, ttData.move);
        
        if (!PvNode)
            ttMoveHistory << (bestMove == ttData.move ? TTMoveHistGood : -TTMoveHistBad);
    } else if (!priorCapture && prevSq != SQ_NONE) {
        // Bonus for prior quiet countermove that caused the fail low
        int bonusScale = PriorQuietBonusBase;
        bonusScale -= (ss - 1)->statScore / PriorQuietBonusStatDiv;
        bonusScale += std::min(PriorQuietBonusDepth * depth, PriorQuietBonusDepthMax);
        bonusScale += PriorQuietBonusMoveCount * ((ss - 1)->moveCount > PriorQuietBonusMoveCountThresh);
        bonusScale += PriorQuietBonusNoCheck1 * (!ss->inCheck && bestValue <= ss->staticEval - PriorQuietBonusNoCheck1Eval);
        bonusScale += PriorQuietBonusNoCheck2 * (!(ss - 1)->inCheck && bestValue <= -(ss - 1)->staticEval - PriorQuietBonusNoCheck2Eval);

        bonusScale = std::max(bonusScale, 0);
        const int scaledBonus = std::min(PriorQuietBonusScaleDepth * depth - PriorQuietBonusScaleOffset, PriorQuietBonusScaleMax) * bonusScale * PriorQuietBonusBoardMult / 1024;

        update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, scaledBonus * PriorQuietBonusContHistMult / 16384);

        Color prevPlayer = pos.side_to_move();
        --prevPlayer; // Get the player who made the previous move
        mainHistory[prevPlayer][((ss - 1)->currentMove).raw() & 0xFFFF] << scaledBonus * PriorQuietBonusMainHistMult / 32768;
    } else if (priorCapture && prevSq != SQ_NONE) {
        // Bonus for prior capture countermove that caused the fail low
        PieceType capturedType = type_of(pos.captured_piece());
        if (((ss - 1)->currentMove).type_of() == EN_PASSANT) capturedType = PAWN;
        captureHistory[pos.piece_on(prevSq)][prevSq][capturedType] << PriorCaptBonus * PriorCaptBonusBoardMult / 1024;
    }

    // If no good move is found and the previous position was ttPv, 
    // the previous opponent move is probably good and the new position is added to the search tree.
    if (bestValue <= alpha)
        ss->ttPv = ss->ttPv || (ss - 1)->ttPv;

    // Step 15. Save gathered info in transposition table.
    if (!excludedMove && !(rootNode && pvIdx))
        ttWriter.write(posKey, value_to_tt(bestValue, ss->ply), ss->ttPv,
                       bestValue >= beta    ? BOUND_LOWER
                       : PvNode && bestMove ? BOUND_EXACT
                                            : BOUND_UPPER,
                       moveCount != 0 ? depth : std::min(MAX_PLY - 1, depth + 6), bestMove,
                       unadjustedStaticEval, tt.generation());

    // Adjust correction history if the best move is not a capture
    // and the error direction matches whether we are above/below bounds.
    if (!ss->inCheck && !(bestMove && pos.capture(bestMove))
        && (bestValue > ss->staticEval) == bool(bestMove))
    {
        auto bonus =
          std::clamp(int(bestValue - ss->staticEval) * depth * (bestMove ? BestMoveCorrBest : BestMoveCorrNotBest) / 128,
                     -CORRECTION_HISTORY_LIMIT / 4, CORRECTION_HISTORY_LIMIT / 4);
        update_correction_history(pos, ss, *this, BestMoveCorrBonusScale * bonus / 1024);
    }

    return bestValue;
}

// Quiescence search function, which is called by the main search function with
// depth zero, or recursively with further decreasing depth. With depth <= 0, we
// "should" be using static eval only, but tactical moves may confuse the static eval.
// To fight this horizon effect, we implement this qsearch of tactical moves.
template<NodeType nodeType>
Value Search::Worker::qsearch(Position& pos, Stack* ss, Value alpha, Value beta) {

    static_assert(nodeType != Root);
    constexpr bool PvNode = nodeType == PV;

    assert(alpha >= -VALUE_INFINITE && alpha < beta && beta <= VALUE_INFINITE);
    assert(PvNode || (alpha == beta - 1));

    // Check if we have an upcoming move that draws by repetition
    if (alpha < VALUE_DRAW && pos.upcoming_repetition(ss->ply)) {
        alpha = value_draw(nodes);
        if (alpha >= beta)
            return alpha;
    }

    Move pv[MAX_PLY + 1];
    StateInfo st;

    Key   posKey;
    Move  move, bestMove;
    Value bestValue, value, futilityBase;
    bool  pvHit, givesCheck, capture;
    int   moveCount;

    // Step 1. Initialize node
    if (PvNode) {
        (ss + 1)->pv = pv;
        ss->pv[0] = Move::none();
    }

    bestMove    = Move::none();
    ss->inCheck = pos.checkers().operator bool();
    moveCount   = 0;

    // Used to send selDepth info to GUI
    if (PvNode && selDepth < ss->ply + 1)
        selDepth = ss->ply + 1;

    // Step 2. 4PC: Check for immediate game end (King capture)
    Value gameEndVal;
    if (pos.is_immediate_game_end(gameEndVal, ss->ply)) {
        return gameEndVal;
    }

    // Step 3. Check for an immediate draw or maximum ply reached
    if (pos.is_draw(ss->ply) || ss->ply >= MAX_PLY)
        return (ss->ply >= MAX_PLY && !ss->inCheck) ? evaluate(pos) : value_draw(nodes);

    assert(0 <= ss->ply && ss->ply < MAX_PLY);

    // Step 4. Transposition table lookup
    posKey = pos.key();
    auto [ttHit, ttData, ttWriter] = tt.probe(posKey);

    ss->ttHit = ttHit;
    ttData.move = ttHit ? ttData.move : Move::none();
    ttData.value = ttHit ? value_from_tt(ttData.value, ss->ply, pos.rule50_count()) : VALUE_NONE;
    pvHit = ttHit && ttData.is_pv;

    // At non-PV nodes we check for an early TT cutoff
    if (!PvNode && ttData.depth >= DEPTH_QS
        && is_valid(ttData.value)
        && (ttData.bound & (ttData.value >= beta ? BOUND_LOWER : BOUND_UPPER)))
        return ttData.value;

    // Step 5. Static evaluation of the position
    Value unadjustedStaticEval = VALUE_NONE;

    if (ss->inCheck) {
        ss->staticEval = bestValue = futilityBase = -VALUE_INFINITE;
    } else {
        const auto correctionValue = correction_value(*this, pos, ss);

        if (ss->ttHit) {
            unadjustedStaticEval = ttData.eval;
            if (!is_valid(unadjustedStaticEval))
                unadjustedStaticEval = evaluate(pos);
            
            ss->staticEval = bestValue = to_corrected_static_eval(unadjustedStaticEval, correctionValue);

            if (is_valid(ttData.value) && !is_decisive(ttData.value)
                && (ttData.bound & (ttData.value > bestValue ? BOUND_LOWER : BOUND_UPPER)))
                bestValue = ttData.value;
        } else {
            unadjustedStaticEval = evaluate(pos);
            ss->staticEval = bestValue = to_corrected_static_eval(unadjustedStaticEval, correctionValue);
        }

        // Stand pat. Return immediately if static value is at least beta
        if (bestValue >= beta) {
            if (!is_decisive(bestValue))
                bestValue = (bestValue + beta) / 2;
            
            if (!ss->ttHit)
                ttWriter.write(posKey, VALUE_NONE, false, BOUND_LOWER, DEPTH_UNSEARCHED,
                               Move::none(), unadjustedStaticEval, tt.generation());
            return bestValue;
        }

        if (bestValue > alpha)
            alpha = bestValue;

        futilityBase = ss->staticEval + QS_FutilityBase;
    }

    Square prevSq = ((ss - 1)->currentMove).is_ok() ? ((ss - 1)->currentMove).to_sq() : SQ_NONE;

    const PieceToHistory* contHist[] = {(ss - 1)->continuationHistory};

    // Initialize a MovePicker object for the current position
    MovePicker mp(pos, ttData.move, DEPTH_QS, &mainHistory, &captureHistory, contHist);

    // Step 6. Loop through all pseudo-legal moves until no moves remain or a beta cutoff occurs.
    while ((move = mp.next_move()) != Move::none()) {
        assert(move.is_ok());

        if (!pos.legal(move))
            continue;

        givesCheck = pos.gives_check(move);
        capture    = pos.capture_stage(move);

        moveCount++;

        // Step 7. Pruning
        if (!is_loss(bestValue)) {
            // Futility pruning and moveCount pruning
            if (!givesCheck 
                && move.to_sq() != prevSq 
                && !is_loss(futilityBase)
                && !move.is_promotion()
                && type_of(pos.piece_on(move.to_sq())) != KING) {
                if (moveCount > QS_FutilityMoveCount)
                    continue;

                Value futilityValue = futilityBase + PieceValue[pos.piece_on(move.to_sq())];

                if (futilityValue <= alpha) {
                    bestValue = std::max(bestValue, futilityValue);
                    continue;
                }

                if (!pos.see_ge(move, alpha - futilityBase)) {
                    bestValue = std::max(bestValue, std::min(alpha, futilityBase));
                    continue;
                }
            }

            // Skip non-captures
            if (!capture)
                continue;

            // Do not search moves with bad enough SEE values
            if (!pos.see_ge(move, -QS_SeeThresh))
                continue;
        }

        // Step 8. Make and search the move
        do_move(pos, move, st, givesCheck, ss);

        value = -qsearch<nodeType>(pos, ss + 1, -beta, -alpha);
        
        undo_move(pos, move);

        // Finished searching the move. If a stop occurred, return immediately.
        if (threads.stop.load(std::memory_order_relaxed))
            return VALUE_ZERO;

        assert(value > -VALUE_INFINITE && value < VALUE_INFINITE);

        // Step 9. Check for a new best move
        if (value > bestValue) {
            bestValue = value;

            if (value > alpha) {
                bestMove = move;

                if (PvNode) // Update pv even in fail-high case
                    update_pv(ss->pv, move, (ss + 1)->pv);

                if (value < beta) // Update alpha here!
                    alpha = value;
                else
                    break; // Fail high
            }
        }
    }

    // Step 10. Check for mate
    if (ss->inCheck && bestValue == -VALUE_INFINITE) {
        return mated_in(ss->ply);
    }

    if (!is_decisive(bestValue) && bestValue > beta)
        bestValue = (bestValue + beta) / 2;

    // Save gathered info in transposition table.
    ttWriter.write(posKey, value_to_tt(bestValue, ss->ply), pvHit,
                   bestValue >= beta ? BOUND_LOWER : BOUND_UPPER, DEPTH_QS, bestMove,
                   unadjustedStaticEval, tt.generation());

    return bestValue;
}

int Search::Worker::reduction(bool i, Depth d, int mn, int delta) const {
    int reductionScale = reductions[d] * reductions[mn];
    return reductionScale - delta * ReductionsDelta / rootDelta + !i * reductionScale * ReductionsImpr / 512 + ReductionsConst;
}

TimePoint Search::Worker::elapsed() const {
    return main_manager()->tm.elapsed([this]() { return threads.nodes_searched(); });
}

TimePoint Search::Worker::elapsed_time() const { 
    return main_manager()->tm.elapsed_time(); 
}

Value Search::Worker::evaluate(const Position& pos) {
    return Eval::evaluate(pos);
}

// Used to detect when we are out of available time and thus stop the search.
void SearchManager::check_time(Search::Worker& worker) {
    if (--callsCnt > 0) return;

    // Adjust check rate based on nodes or default to 512
    callsCnt = worker.limits.nodes ? std::min(512, int(worker.limits.nodes / 1024)) : 512;

    if (ponder) return;

    TimePoint elapsed = tm.elapsed([&worker]() { return worker.threads.nodes_searched(); });

    if ((worker.limits.use_time_management() && (elapsed > tm.maximum() || stopOnPonderhit))
        || (worker.limits.movetime && elapsed >= worker.limits.movetime)
        || (worker.limits.nodes && worker.threads.nodes_searched() >= worker.limits.nodes))
        worker.threads.stop = true;
}

void SearchManager::pv(Search::Worker& worker, const ThreadPool& threads, const TranspositionTable& tt, Depth depth) {
    const auto nodes = threads.nodes_searched();
    auto& rootMoves = worker.rootMoves;
    
    (void)worker.pvIdx; 

    size_t multiPV = std::min(size_t(worker.options["MultiPV"]), rootMoves.size());

    for (size_t i = 0; i < multiPV; ++i) {
        bool updated = rootMoves[i].score != -VALUE_INFINITE;
        if (depth == 1 && !updated && i > 0) continue;

        Depth d = updated ? depth : std::max(1, depth - 1);
        Value v = updated ? rootMoves[i].uciScore : rootMoves[i].previousScore;

        if (v == -VALUE_INFINITE) v = VALUE_ZERO;

        std::string pv;
        for (Move m : rootMoves[i].pv)
            pv += UCIEngine::move(m) + " ";
        if (!pv.empty()) pv.pop_back();

        InfoFull info;
        info.depth    = d;
        info.selDepth = rootMoves[i].selDepth;
        info.multiPV  = i + 1;
        info.score    = make_score(v, v);
        info.bound    = rootMoves[i].scoreLowerbound ? "lowerbound" :
                        rootMoves[i].scoreUpperbound ? "upperbound" : "";

        TimePoint time = std::max(TimePoint(1), tm.elapsed_time());
        info.timeMs    = time;
        info.nodes     = nodes;
        info.nps       = nodes * 1000 / time;
        info.pv        = pv;
        info.hashfull  = tt.hashfull();

        updates.onUpdateFull(info);
    }
}

namespace {

// Adjusts a mate score from "plies to mate from the root" to
// "plies to mate from the current position". Standard scores are unchanged.
// The function is called before storing a value in the transposition table.
Value value_to_tt(Value v, int ply) { return is_win(v) ? v + ply : is_loss(v) ? v - ply : v; }

// Inverse of value_to_tt(): it adjusts a mate score from the transposition
// table (which refers to the plies to mate/be mated from current position) to
// "plies to mate/be mated from the root". However, to avoid
// potentially false mate scores related to the 50 moves rule and the
// graph history interaction, we return the highest non-mate score instead.
Value value_from_tt(Value v, int ply, int r50c) {

    if (!is_valid(v))
        return VALUE_NONE;

    // handle win or better
    if (is_win(v))
    {
        // Downgrade a potentially false mate score
        if (v >= VALUE_MATE_IN_MAX_PLY && VALUE_MATE - v > 100 - r50c)
            return VALUE_MATE_IN_MAX_PLY - 1;

        return v - ply;
    }

    // handle loss or worse
    if (is_loss(v))
    {
        // Downgrade a potentially false mate score.
        if (v <= VALUE_MATED_IN_MAX_PLY && VALUE_MATE + v > 100 - r50c)
            return VALUE_MATED_IN_MAX_PLY + 1;

        return v + ply;
    }

    return v;
}

// Adds current move and appends child pv[]
void update_pv(Move* pv, Move move, const Move* childPv) {
    for (*pv++ = move; childPv && *childPv != Move::none();)
        *pv++ = *childPv++;
    *pv = Move::none();
}

void update_continuation_histories(Stack* ss, Piece pc, Square to, int bonus) {
    const std::array<int, 6> conthist_weights = { 
        ContHistWeight0, 
        ContHistWeight1, 
        ContHistWeight2, 
        ContHistWeight3, 
        ContHistWeight4, 
        ContHistWeight5 
    };
    const int CMHCMultipliers[] = {CMHCMult0, CMHCMult1, CMHCMult2, CMHCMult3, CMHCMult4, CMHCMult5, CMHCMult6};
    int positiveCount = 0;

    for (int i = 1; i <= 6; ++i) {
        if (ss->inCheck && i > 2) break;
        if (((ss - i)->currentMove).is_ok()) {
            auto& historyEntry = (*(ss - i)->continuationHistory)[dense_piece(pc)][to];
            if (historyEntry > 0) positiveCount++;
            int multiplier = CMHCMultipliers[positiveCount];
            historyEntry << (bonus * conthist_weights[i-1] * multiplier / 131072) + ContHistBonusMult * (i < 3);
        }
    }
}

void update_all_stats(const Position& pos,
                      Stack*          ss,
                      Search::Worker& workerThread,
                      Move            bestMove,
                      Square          prevSq,
                      SearchedList&   quietsSearched,
                      SearchedList&   capturesSearched,
                      Depth           depth,
                      [[maybe_unused]] Move ttMove) {

    CapturePieceToHistory& captureHistory = workerThread.captureHistory;
    Piece                  movedPiece     = pos.moved_piece(bestMove);
    PieceType              capturedPiece;

    // Multiply by 2 to account for 4PC's larger board (160 active squares vs 64)
    int bonus = std::min(HistBonusDepthMult * depth - HistBonusOffset, HistBonusMax) * HistBonusBoardMult / 1024;
              // + 353 * (bestMove == ttMove) // commented out for now since it didn't seem to be adding any elo (-1.31 +- 7.51 elo after 8212 games at STC (8+0.08))
              // + (ss - 1)->statScore / 32; // commented out for now for since it dominates the main term and reduces elo. will be re-enabled once the engine searches deep enough that the main term dominates. 
    int malus = std::min(HistMalusDepthMult * depth - HistMalusOffset, HistMalusMax) * HistMalusBoardMult / 1024;

    if (!pos.capture_stage(bestMove))
    {
        update_quiet_histories(pos, ss, workerThread, bestMove, bonus);
        
        // Decrease stats for all non-best quiet moves
        int actualMalus = malus * HistMalusBase / 1024;
        for (Move move : quietsSearched)
        {
            actualMalus = actualMalus * HistMalusDecay / 1024;
            update_quiet_histories(pos, ss, workerThread, move, -actualMalus);
        }
    }
    else
    {
        // Increase stats for the best move in case it was a capture move
        capturedPiece = type_of(pos.piece_on(bestMove.to_sq()));
        if (bestMove.type_of() == EN_PASSANT) capturedPiece = PAWN;
        captureHistory[movedPiece][bestMove.to_sq()][capturedPiece] << bonus * HistBonusCaptScale / 1024;
    }

    bool priorCapture = ((ss - 1)->currentMove).is_ok() && (((ss - 1)->currentMove).type_of() == EN_PASSANT || pos.captured_piece() != NO_PIECE);

    if (prevSq != SQ_NONE && ((ss - 1)->moveCount == 1 + (ss - 1)->ttHit) && !priorCapture)
        update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, -malus * HistMalusPrevScale / 1024);

    // Decrease stats for all non-best capture moves
    for (Move move : capturesSearched)
    {
        Piece mPiece = pos.moved_piece(move);
        PieceType cPiece = type_of(pos.piece_on(move.to_sq()));
        if (move.type_of() == EN_PASSANT) cPiece = PAWN;
        
        captureHistory[mPiece][move.to_sq()][cPiece] << -malus * HistMalusCaptScale / 1024;
    }
}

void update_quiet_histories(
  const Position& pos, Stack* ss, Search::Worker& workerThread, Move move, int bonus) {

    Color us = pos.side_to_move();
    workerThread.mainHistory[us][move.raw() & 0xFFFF] << bonus;
    update_continuation_histories(ss, pos.moved_piece(move), move.to_sq(), bonus * HistBonusQuietContScale / 1024);
}

} // namespace

}  // namespace Stockfish
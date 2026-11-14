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
#include <cstring>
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
#include "types.h"
#include "uci.h"
#include "ucioption.h"

namespace Stockfish {

using namespace Search;

bool Search::prune_at_shallow_depth = true;

namespace {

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

    return 14221 * pcv + 9451 * micv + 15114 * npcv + 9481 * cntcv;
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

    constexpr int nonPawnWeight = 211;
    auto&         shared        = workerThread.sharedHistory;

    shared.pawn_correction_entry(pos)[us].pawn << bonus;
    shared.minor_piece_correction_entry(pos)[us].minor << bonus * 122 / 128; 
    for (int c = 0; c < COLOR_NB; ++c) {
        shared.nonpawn_correction_entry(Color(c), pos)[us].nonPawn[c] << bonus * nonPawnWeight / 128;
    }

    if (m.is_ok())
    {
        const Square to = m.to_sq();
        const Piece  pc = pos.piece_on(to);
        const int    dp = dense_piece(pc);
        (*(ss - 2)->continuationCorrectionHistory)[dp][to] << bonus * 134 / 128;
        (*(ss - 4)->continuationCorrectionHistory)[dp][to] << bonus * 74 / 128;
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
    : sharedHistory(sharedState.sharedHistory), maxNodes(0), threadIdx(threadId), manager(std::move(sm)),
      options(sharedState.options), threads(sharedState.threads), tt(sharedState.tt),
      nnueNetwork(sharedState.nnueNetwork) {
    clear();
}

// Reset histories, usually before a new game
void Search::Worker::clear() {
    nnueAccumulator.reset();

    mainHistory.fill(0);
    captureHistory.fill(-576);

    ttMoveHistory = 0;

    if (is_mainthread()) {
        sharedHistory.correctionHistory.fill(0);
    }

    for (auto& to : continuationCorrectionHistory)
        for (auto& h : to)
            h.fill(6);

    for (bool inCheck : {false, true})
        for (int c : {0, 1})
            for (auto& to : continuationHistory[inCheck][c])
                for (auto& h : to)
                    h.fill(-593);

    for (size_t i = 1; i < reductions.size(); ++i)
        reductions[i] = int(2800 / 128.0 * std::log(i));
}

// Called when the program receives the UCI 'go' command.
// It searches from the root position and outputs the "bestmove".
void Search::Worker::start_searching() {
    lastIterationPV.clear();

    nnueAccumulator.reset(rootPos, nnueNetwork);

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

    if (limits.silent || !uciPvSent || bestThread != this)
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
            mainHistory[Color(c)][i] = mainHistory[Color(c)][i] * 894 / 1024;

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
            // Tuned for 4PC: Base delta 15, divisor 3000 (scaled for PawnValueMg = 128)
            int delta = 13 + threadIdx % 8 + std::abs(rootMoves[pvIdx].meanSquaredScore) / 3059;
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
                if (mainThread && !limits.silent && multiPV == 1
                    && (bestValue <= alpha || bestValue >= beta)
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

            if (mainThread && !limits.silent && !threads.stop
                && (pvIdx + 1 == multiPV || nodes > NODES_LIMIT_OUTPUT)) {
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
                    uciPvSent = false;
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

            double fallingEval = (12.44 + 2.318 * (mainThread->bestPreviousAverageScore - bestValue)
                                  + 0.95 * (mainThread->iterValue[iterIdx] - bestValue))
                               / 100.0;
            fallingEval = std::clamp(fallingEval, 0.581, 1.655);

            // If the bestMove is stable over several iterations, reduce time accordingly
            double k      = 0.476;
            double center = lastBestMoveDepth + 11.565;

            timeReduction = 0.64 + 0.93 / (0.953 + std::exp(-k * (completedDepth - center)));

            double reduction = (1.5 + mainThread->previousTimeReduction) / (2.255 * timeReduction);

            double bestMoveInstability = 1.088 + 2.315 * totBestMoveChanges / threads.size();

            double highBestMoveEffort = nodesEffort > 86000 ? 0.74 : 0.96;

            double totalTime = mainThread->tm.optimum() * fallingEval * reduction
                             * bestMoveInstability * highBestMoveEffort;

            // Cap used time in case of a single legal move for a better viewer experience
            if (rootMoves.size() == 1)
                totalTime = std::min(504.4, totalTime);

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

    // Start loading what the child node reads first, as Stockfish does: its
    // TT entry and continuation correction histories before the move, and
    // its correction histories once the move has set their keys.
    prefetch(tt.first_entry(pos.prefetch_key(move)));

    bool capture = pos.capture_stage(move);
    Piece pc = pos.piece_on(move.from_sq()); // Grab piece before making move

    if (ss != nullptr) {
        prefetch(&(*(ss - 1)->continuationCorrectionHistory)[dense_piece(pc)][move.to_sq()]);
        prefetch(&(*(ss - 3)->continuationCorrectionHistory)[dense_piece(pc)][move.to_sq()]);
    }

    // Preferable over fetch_add to avoid locking instructions
    nodes.store(nodes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    
    pos.do_move(move, st, &tt);

    const Color them = pos.side_to_move();
    prefetch(&sharedHistory.pawn_correction_entry(pos)[them]);
    prefetch(&sharedHistory.minor_piece_correction_entry(pos)[them]);
    for (int c = 0; c < COLOR_NB; ++c)
        prefetch(&sharedHistory.nonpawn_correction_entry(Color(c), pos)[them]);

    const bool pushed = nnueAccumulator.push(st);
    assert(pushed);
    (void) pushed;

    if (ss != nullptr) {
        ss->currentMove = move;
        ss->continuationHistory = &continuationHistory[ss->inCheck][capture][dense_piece(pc)][move.to_sq()];
        ss->continuationCorrectionHistory = &continuationCorrectionHistory[dense_piece(pc)][move.to_sq()];
    }
}

void Search::Worker::do_null_move(Position& pos, StateInfo& st, Stack* const ss) {
    pos.do_null_move(st);
    const bool pushed = nnueAccumulator.push_null();
    assert(pushed);
    (void) pushed;
    if (ss != nullptr) {
        ss->currentMove = Move::null();
        ss->continuationHistory = &continuationHistory[0][0][0][0];
        ss->continuationCorrectionHistory = &continuationCorrectionHistory[0][0];
    }
}

void Search::Worker::undo_null_move(Position& pos) {
    const bool popped = nnueAccumulator.pop();
    assert(popped);
    (void) popped;
    pos.undo_null_move();
}

void Search::Worker::undo_move(Position& pos, const Move move) {
    const bool popped = nnueAccumulator.pop();
    assert(popped);
    (void) popped;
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

    // Whether our partner's king, and the next enemy's king, are attacked.
    // Only a few pruning conditions use these, so they are computed on first
    // use, after the conditions' cheaper tests.
    int partnerInCheckValue = -1, enemy1InCheckValue = -1;
    auto partnerInCheck = [&]() {
        if (partnerInCheckValue < 0)
        {
            Color partner = (us == RED) ? YELLOW : (us == YELLOW) ? RED : (us == BLUE) ? GREEN : BLUE;
            partnerInCheckValue = pos.count<KING>(partner) == 1 && pos.attackers_to_exist(pos.square<KING>(partner), pos.pieces(), ~team_of(us));
        }
        return bool(partnerInCheckValue);
    };
    auto enemy1InCheck = [&]() {
        if (enemy1InCheckValue < 0)
        {
            Color enemy1 = (us == RED) ? BLUE : (us == BLUE) ? YELLOW : (us == YELLOW) ? GREEN : RED;
            enemy1InCheckValue = pos.count<KING>(enemy1) == 1 && pos.attackers_to_exist(pos.square<KING>(enemy1), pos.pieces(), ~team_of(enemy1));
        }
        return bool(enemy1InCheckValue);
    };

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
        if (threads.stop.load(std::memory_order_relaxed)
            || (maxNodes && nodes.load(std::memory_order_relaxed) >= maxNodes)
            || pos.is_draw(ss->ply) || ss->ply >= MAX_PLY)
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
    if (priorReduction >= 2 && depth >= 2 && ss->staticEval + (ss - 1)->staticEval > 165)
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
                update_quiet_histories(pos, ss, *this, ttData.move, std::min(129 * depth - 80, 730) * 2);

            // Extra penalty for early quiet moves of the previous ply
            if (prevSq != SQ_NONE && (ss - 1)->moveCount < 4 && !priorCapture)
                update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, -2091 * 2);
        }

        // Partial workaround for the graph history interaction problem
        // For high rule50 counts don't produce transposition table cutoffs.
        if (pos.rule50_count() < 96)
        {
            if (depth >= 7 && ttData.move && pos.pseudo_legal(ttData.move) && pos.legal(ttData.move)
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
    
    // Use the static evaluation difference to improve quiet move ordering, as
    // Stockfish does. The previous mover is the player before the side to move.
    // Stockfish adds 60 to the clamped difference. 4PC's eval swings are small
    // next to the clamp, so +60 would make the update a bonus on average; this
    // adds 10, which gives Stockfish's mean (about -22).
    if (!ss->inCheck && ((ss - 1)->currentMove).is_ok() && !(ss - 1)->inCheck && !priorCapture)
    {
        int evalDiff = std::clamp(-int((ss - 1)->staticEval + ss->staticEval), -189, 194) + 10;

        Color prevPlayer = us;
        --prevPlayer;
        mainHistory[prevPlayer][((ss - 1)->currentMove).raw() & 0xFFFF] << evalDiff * 11;
    }

    // Step 6.5. Futility pruning: child node (Reverse Futility Pruning)
    // If the static evaluation is high enough above beta, we assume the node
    // will fail high. We use Stockfish 11's safe margins and restrict it
    // to shallow depths. Crucially, we avoid pruning ttPv nodes.
    if (!PvNode
        && !ss->inCheck
        && !ss->ttPv
        && !excludedMove
        && depth < 6
        && eval - Value(243 * (depth - improving)) >= beta
        && eval < VALUE_KNOWN_WIN
        && !partnerInCheck())
    {
        return eval;
    }

    // Step 7. Null move search with verification search
    if (   cutNode 
        && !ss->inCheck
        // && eval >= beta
        // && eval >= ss->staticEval
        && ss->staticEval >= beta - 28 * depth + 316 - 28 * improving 
        && !excludedMove
        && (ss - 1)->currentMove != Move::null()
        && pos.non_pawn_material(us) > VALUE_ZERO
        && ss->ply >= nmpMinPly 
        && !is_loss(beta)
        && !partnerInCheck())
    {
        // Null move dynamic reduction based on depth
        Depth R = 6 + depth / 3;
        
        do_null_move(pos, st, ss);

        // Perform the null move search
        Value nullValue = -search<NonPV>(pos, ss + 1, -beta, -beta + 1, depth - R, false);

        undo_null_move(pos);

        // Do not return unproven mate scores
        if (nullValue >= beta && !is_win(nullValue))
        {
            if (nmpMinPly || depth < 15)
                return nullValue;

            assert(!nmpMinPly);  // Recursive verification is not allowed

            // Do verification search at high depths, with null move pruning disabled
            // until ply exceeds nmpMinPly.
            nmpMinPly = ss->ply + 3 * (depth - R) / 4;

            Value v = search<NonPV>(pos, ss, beta - 1, beta, depth - R, false);

            nmpMinPly = 0;

            if (v >= beta)
                return nullValue;
        }
    }

    improving |= ss->staticEval >= beta;

    // Step 7.5. Internal iterative reductions
    // At sufficient depth, reduce depth for PV/Cut nodes without a TTMove.
    if (!ss->followPV && !ss->inCheck && !allNode && depth >= 6 && !ttData.move && priorReduction <= 3)
        depth--;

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
        
        if (rootNode && is_mainthread() && !limits.silent && nodes > NODES_LIMIT_OUTPUT)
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

        if (ss->ttPv) r += 1031;

        // Step 8.5. Pruning at shallow depths
        // If we have searched enough moves at a shallow depth, or if the move
        // lacks the historical success and evaluation to improve alpha, we skip it.
        if (!rootNode
            && (PvNode ? prune_at_shallow_depth : true)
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
                if (!givesCheck && lmrDepth < 7 && !enemy1InCheck())
                {
                    int capVal = (capturedType == KING) ? int(QueenValueMg) + 100 : int(PieceValue[make_piece(RED, capturedType)]);

                    Value futilityValue = ss->staticEval + 234 + 218 * lmrDepth
                                        + capVal + 119 * captHist / 1024;

                    if (futilityValue <= alpha)
                        continue;
                }
            }
            else
            {
                int lmpThreshold = (3 + depth * depth) / (2 - improving);
                
                // Skip quiet moves if movecount exceeds our threshold
                if (moveCount > lmpThreshold) {
                    mp.skip_quiet_moves(); // Tell MovePicker to stop generating quiets
                    continue;              // Skip this current move as well
                }

                if (!ss->followPV || !PvNode) {

                    int history = (*contHist[0])[dense_piece(movedPiece)][move.to_sq()]
                                + (*contHist[1])[dense_piece(movedPiece)][move.to_sq()];

                    history += 56 * mainHistory[us][move.raw() & 0xFFFF] / 32;

                    lmrDepth += history / 3066;

                    Value futilityValue = ss->staticEval + 42 + 106 * lmrDepth;
                    
                    // Extra safety margins based on bestMove absence and failing high eval
                    // (Commented out for now since it's unclear whether this adds elo)
                    /*
                    futilityValue += 151 * (bestMove == Move::none())
                                   + 86 * (ss->staticEval > alpha);
                    */

                    // Futility pruning: parent node
                    if (lmrDepth < 13 && futilityValue <= alpha) {
                        
                        // Artificially raise the node's bestValue to the futilityValue
                        if (bestValue <= futilityValue && !is_decisive(bestValue)
                            && !is_win(futilityValue))
                            bestValue = futilityValue;
                        continue;
                    }
                }
            }
        }

        // Step 8.75. Singular extension search.
        if (!rootNode && move == ttData.move && !excludedMove && depth >= 10 + ss->ttPv
            && is_valid(ttData.value) && !is_decisive(ttData.value) && (ttData.bound & BOUND_LOWER)
            && ttData.depth >= depth - 3 && !is_shuffling(move, ss, pos))
        {
            Value singularBeta  = ttData.value - (60 + 59 * (ss->ttPv && !PvNode)) * depth / 55;
            Depth singularDepth = newDepth / 2;

            ss->excludedMove = move;
            value = search<NonPV>(pos, ss, singularBeta - 1, singularBeta, singularDepth, cutNode);
            ss->excludedMove = Move::none();

            if (value < singularBeta)
            {
                int corrValAdj   = std::abs(correctionValue) / 200591;
                int doubleMargin = -2 + 259 * PvNode - 123 * !ttCapture - corrValAdj
                                 - 1270 * ttMoveHistory / 113479 - (ss->ply > rootDepth) * 37;

                extension =
                  1 + (value < singularBeta - doubleMargin);

                depth++;
            }
            else if (value >= beta && !is_decisive(value))
            {
                ttMoveHistory << std::max(-494 - 113 * depth, -3501);
                return value;
            }
            else if (ttData.value >= beta)
                extension = -3;
            else if (cutNode)
                extension = -2;
        }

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
            r -= 3098 + PvNode * 976 + (ttData.value > alpha) * 869
               + (ttData.depth >= depth) * (1008 + cutNode * 995);

        r += 688;
        r -= moveCount * 37;

        if (cutNode)
            r += 3956 + 934 * !ttData.move;

        if (ttCapture)
            r += 1157;

        if ((ss + 1)->cutoffCnt > 1)
            r += 282 + 1273 * ((ss + 1)->cutoffCnt > 2) + 1025 * allNode;

        if (move == ttData.move)
            r -= 2527;

        // Calculate statScore safely after the SE sub-search and reductions evaluation
        if (capture) {
            int capVal = (capturedType == KING) ? int(QueenValueMg) + 100 : int(PieceValue[make_piece(RED, capturedType)]);
            
            ss->statScore = 987 * capVal / 128
                          + captureHistory[movedPiece][move.to_sq()][capturedType];
        } else {
            ss->statScore = 2 * mainHistory[us][move.raw() & 0xFFFF]
                          + (*contHist[0])[dense_piece(movedPiece)][move.to_sq()]
                          + (*contHist[1])[dense_piece(movedPiece)][move.to_sq()];
        }

        r -= ss->statScore * 436 / 4096;

        if (allNode)
            r += r * 277 / (256 * depth + 240);

        // Step 10. Late moves reduction / extension (LMR)
        if (depth >= 2 && moveCount > 1 && !givesCheck) {
            Depth d = std::max(1, std::min(newDepth - r / 1024, newDepth + 2)) + PvNode;

            ss->reduction = newDepth - d;
            value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha, d, true);
            ss->reduction = 0;

            // Do a full-depth search when reduced LMR search fails high
            if (value > alpha) {
                const bool doDeeperSearch    = d < newDepth && value > bestValue + 52;
                const bool doShallowerSearch = value < bestValue + 9;

                newDepth += doDeeperSearch - doShallowerSearch;

                if (newDepth > d)
                    value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha, newDepth, !cutNode);

                // Post LMR continuation history updates
                update_continuation_histories(ss, movedPiece, move.to_sq(), 1549 * 2);
            }
        } 
        // Step 11. Full-depth search when LMR is skipped
        else if (!PvNode || moveCount > 1) {
            if (!ttData.move) r += 1143;

            value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha,
                                   newDepth - (r > 5218) - (r > 5356 && newDepth > 2), !cutNode);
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
            ttMoveHistory << (bestMove == ttData.move ? 771 : -838);
    } else if (!priorCapture && prevSq != SQ_NONE) {
        // Bonus for prior quiet countermove that caused the fail low
        int bonusScale = -235;
        bonusScale -= (ss - 1)->statScore / 112;
        bonusScale += std::min(61 * depth, 425);
        bonusScale += 173 * ((ss - 1)->moveCount > 8);
        bonusScale += 165 * (!ss->inCheck && bestValue <= ss->staticEval - 103);
        bonusScale += 154 * (!(ss - 1)->inCheck && bestValue <= -(ss - 1)->staticEval - 73);

        bonusScale = std::max(bonusScale, 0);
        const int scaledBonus = std::min(130 * depth - 87, 1568) * bonusScale * 2;

        update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, scaledBonus * 203 / 16384);

        Color prevPlayer = pos.side_to_move();
        --prevPlayer; // Get the player who made the previous move
        mainHistory[prevPlayer][((ss - 1)->currentMove).raw() & 0xFFFF] << scaledBonus * 204 / 32768;
    } else if (priorCapture && prevSq != SQ_NONE) {
        // Bonus for prior capture countermove that caused the fail low
        PieceType capturedType = type_of(pos.captured_piece());
        if (((ss - 1)->currentMove).type_of() == EN_PASSANT) capturedType = PAWN;
        captureHistory[pos.piece_on(prevSq)][prevSq][capturedType] << 995 * 2;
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
          std::clamp(int(bestValue - ss->staticEval) * depth * (bestMove ? 13 : 16) / 128,
                     -CORRECTION_HISTORY_LIMIT / 4, CORRECTION_HISTORY_LIMIT / 4);
        update_correction_history(pos, ss, *this, 960 * bonus / 1024);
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

        futilityBase = ss->staticEval + 268;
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
            // Futility pruning and moveCount pruning (checks are only exempt at shallow QS depths)
            if ((!givesCheck || ss->ply > rootDepth + 2)
                && move.to_sq() != prevSq 
                && !is_loss(futilityBase)
                && !move.is_promotion()
                && type_of(pos.piece_on(move.to_sq())) != KING) {
                if (moveCount > 2)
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
            if (!pos.see_ge(move, -81))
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
    return reductionScale - delta * 608 / rootDelta + !i * reductionScale * 218 / 512 + 1132;
}

TimePoint Search::Worker::elapsed() const {
    return main_manager()->tm.elapsed([this]() { return threads.nodes_searched(); });
}

TimePoint Search::Worker::elapsed_time() const { 
    return main_manager()->tm.elapsed_time(); 
}

Value Search::Worker::evaluate(const Position& pos) {
    const Value nnueValue = nnueAccumulator.evaluate(pos, nnueNetwork);
    assert(nnueValue != VALUE_NONE);
    return nnueValue == VALUE_NONE ? VALUE_ZERO : Value(nnueValue * Eval::NetworkScale / 1000);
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
    static constexpr std::array<int, 6> conthist_weights = { 894, 721, 341, 539, 132, 468 };
    constexpr int CMHCMultipliers[] = {96, 100, 100, 100, 115, 118, 129};
    int positiveCount = 0;

    for (int i = 1; i <= 6; ++i) {
        if (ss->inCheck && i > 2) break;
        if (((ss - i)->currentMove).is_ok()) {
            auto& historyEntry = (*(ss - i)->continuationHistory)[dense_piece(pc)][to];
            if (historyEntry > 0) positiveCount++;
            int multiplier = CMHCMultipliers[positiveCount];
            historyEntry << (bonus * conthist_weights[i-1] * multiplier / 131072) + 72 * (i < 3);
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
    int bonus = std::min(133 * depth - 75, 1504) * 2;
              // + 353 * (bestMove == ttMove) // commented out for now since it didn't seem to be adding any elo (-1.31 +- 7.51 elo after 8212 games at STC (8+0.08))
              // + (ss - 1)->statScore / 32; // commented out for now for since it dominates the main term and reduces elo. will be re-enabled once the engine searches deep enough that the main term dominates. 
    int malus = std::min(793 * depth - 180, 1887) * 2;

    if (!pos.capture_stage(bestMove))
    {
        update_quiet_histories(pos, ss, workerThread, bestMove, bonus);
        
        // Decrease stats for all non-best quiet moves
        int actualMalus = malus * 1094 / 1024;
        for (Move move : quietsSearched)
        {
            actualMalus = actualMalus * 994 / 1024;
            update_quiet_histories(pos, ss, workerThread, move, -actualMalus);
        }
    }
    else
    {
        // Increase stats for the best move in case it was a capture move
        capturedPiece = type_of(pos.piece_on(bestMove.to_sq()));
        if (bestMove.type_of() == EN_PASSANT) capturedPiece = PAWN;
        captureHistory[movedPiece][bestMove.to_sq()][capturedPiece] << bonus * 1173 / 1024;
    }

    bool priorCapture = ((ss - 1)->currentMove).is_ok() && (((ss - 1)->currentMove).type_of() == EN_PASSANT || pos.captured_piece() != NO_PIECE);

    if (prevSq != SQ_NONE && ((ss - 1)->moveCount == 1 + (ss - 1)->ttHit) && !priorCapture)
        update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, -malus * 522 / 1024);

    // Decrease stats for all non-best capture moves
    for (Move move : capturesSearched)
    {
        Piece mPiece = pos.moved_piece(move);
        PieceType cPiece = type_of(pos.piece_on(move.to_sq()));
        if (move.type_of() == EN_PASSANT) cPiece = PAWN;
        
        captureHistory[mPiece][move.to_sq()][cPiece] << -malus * 1468 / 1024;
    }
}

void update_quiet_histories(
  const Position& pos, Stack* ss, Search::Worker& workerThread, Move move, int bonus) {

    Color us = pos.side_to_move();
    workerThread.mainHistory[us][move.raw() & 0xFFFF] << bonus;
    update_continuation_histories(ss, pos.moved_piece(move), move.to_sq(), bonus * 964 / 1024);
}

} // namespace

// --- expose the functions such as fixed depth search used for learning to the outside

// For learning, prepare a stub that can call search,qsearch() from one thread.
// From now on, it is better to have a Searcher and prepare a substitution table for each thread like Apery.
// It might have been good.

// Initialization for learning.
// Called from Worker::search(), Worker::qsearch().
bool Search::Worker::init_for_search(Position& pos, Stack* ss) {

    // RootNode requires ss->ply == 0.
    // Because it clears to zero, ss->ply == 0, so it's okay...
    // The stack of the following plies must be cleared too, search() relies on it.

    std::memset(ss - 7, 0, (MAX_PLY + 10) * sizeof(Stack));

    // Regarding this worker.

    completedDepth = 0;
    selDepth       = 0;
    rootDepth      = 0;
    nmpMinPly = bestMoveChanges = 0;

    // Zero initialization of the number of search nodes
    nodes    = 0;
    maxNodes = 0;

    // Clear all history types. This initialization takes a little time, and
    // the accuracy of the search is rather low, so the good and bad are
    // not well understood.

    // clear();

    for (int i = 7; i > 0; --i)
    {
        (ss - i)->staticEval                    = VALUE_NONE;
        (ss - i)->continuationHistory           = &continuationHistory[0][0][0][0];  // Use as a sentinel
        (ss - i)->continuationCorrectionHistory = &continuationCorrectionHistory[0][0];
    }

    for (int i = 0; i <= MAX_PLY + 2; ++i)
        (ss + i)->ply = i;

    // set rootMoves
    // 4PC: There are no moves once a king has been captured, the game is over.
    rootMoves.clear();

    Value gameEndVal;
    if (!pos.is_immediate_game_end(gameEndVal))
        for (auto m : MoveList<LEGAL>(pos))
            rootMoves.emplace_back(m);

    // Check if we're at a terminal node. Otherwise we end up returning
    // malformed PV later on.
    if (rootMoves.empty())
        return false;

    lastIterationPV.clear();
    nnueAccumulator.reset(pos, nnueNetwork);

    return true;
}

// Stationary search.
//
// Precondition) The search runs on the thread of this worker.
// Also, when threads.stop arrives, the search is interrupted, so the PV at that time is not correct.
// After returning from search(), if threads.stop == true, do not use the search result.
// Also, note that before calling, if you do not call it with threads.stop == false, the search will be interrupted and it will return.
//
// If it is clogged, an empty PV is returned.
//
//Although it was possible to specify alpha and beta with arguments, this will show the result when searching in that window
// Because it writes to the substitution table, the value that can be pruned is written to that window when learning
// As it has a bad effect, I decided to stop allowing the window range to be specified.
ValueAndPV Search::Worker::qsearch(Position& pos) {
    Stack stack[MAX_PLY + 10], *ss = stack + 7;
    Move  pv[MAX_PLY + 1];

    if (!init_for_search(pos, ss))
        return {};

    ss->pv = pv;  // For the time being, it must be a dummy and somewhere with a buffer.

    if (pos.is_draw(0))
    {
        // Return draw value if draw.
        return {VALUE_DRAW, {}};
    }

    // Is it stuck?
    if (MoveList<LEGAL>(pos).size() == 0)
    {
        // Return the mated value if checkmated.
        return {mated_in(/*ss->ply*/ 0 + 1), {}};
    }

    auto bestValue = qsearch<PV>(pos, ss, -VALUE_INFINITE, VALUE_INFINITE);

    // Returns the PV obtained.
    std::vector<Move> pvs;
    for (Move* p = &ss->pv[0]; p->is_ok(); ++p)
        pvs.push_back(*p);

    return ValueAndPV(bestValue, pvs);
}

// Normal search. Depth depth (specified as an integer).
// 3 If you want a score for hand reading,
// auto v = search(pos,3);
// Do something like
// Evaluation value is obtained in v.first and PV is obtained in v.second.
// When multi pv is enabled, you can get the PV (reading line) array in rootMoves[N].pv.
// Specify multi pv with the argument multiPV of this function. (The value of options["MultiPV"] is ignored)
//
// Declaration win judgment is not done as root (because it is troublesome to handle), so it is not done here.
// Handle it by the caller.
//
// Precondition) The search runs on the thread of this worker.
// Also, when threads.stop arrives, the search is interrupted, so the PV at that time is not correct.
// After returning from search(), if threads.stop == true, do not use the search result.
// Also, note that before calling, if you do not call it with threads.stop == false, the search will be interrupted and it will return.
ValueAndPV Search::Worker::search(Position& pos, int depth_, size_t multiPV, uint64_t nodesLimit) {
    // Sometimes a depth takes extreme amount of time (in the order of x1000 or more)
    // than the previous depth, which can cause the search bounded by nodes to go for a long time.
    // Because of that we add an additional limit that's 10x higher and is checked within
    // the search function and can kill the search regardless of whether the full depth
    // has been completed or not.
    constexpr uint64_t nodesOversearchFactor = 10;

    std::vector<Move> pvs;

    Depth depth = depth_;
    if (depth < 0)
        return std::pair<Value, std::vector<Move>>(nnueNetwork.evaluate_full(pos), std::vector<Move>());

    if (depth == 0)
        return qsearch(pos);

    Stack stack[MAX_PLY + 10], *ss = stack + 7;
    Move  pv[MAX_PLY + 1];

    if (!init_for_search(pos, ss))
        return {};

    ss->pv = pv;  // For the time being, it must be a dummy and somewhere with a buffer.

    // A function to search the top N of this stage as best move
    // size_t multiPV = options["MultiPV"];

    // Do not exceed the number of moves in this situation
    multiPV = std::min(multiPV, rootMoves.size());

    // If you do not multiply the node limit by the value of MultiPV, you will not be thinking about the same node for one candidate hand when you fix the depth and have MultiPV.
    nodesLimit *= multiPV;

    Value alpha     = -VALUE_INFINITE;
    Value beta      = VALUE_INFINITE;
    Value delta     = -VALUE_INFINITE;
    Value bestValue = -VALUE_INFINITE;

    if (nodesLimit != 0)
    {
        maxNodes = nodesLimit * nodesOversearchFactor;
    }

    while ((rootDepth += 1) <= depth
           // exit this loop even if the node limit is exceeded
           // The number of search nodes is passed in the argument of this function.
           && !(nodesLimit /* limited nodes */ && nodes.load(std::memory_order_relaxed) >= nodesLimit))
    {
        for (RootMove& rm : rootMoves)
            rm.previousScore = rm.score;

        pvLast = 0;

        // MultiPV loop. We perform a full root search for each PV line
        for (pvIdx = 0; pvIdx < multiPV && !threads.stop; ++pvIdx)
        {
            // selDepth output with USI info for each depth and PV line
            selDepth = 0;

            // Switch to aspiration search for depth 5 and above.
            if (rootDepth >= 4)
            {
                Value prev = rootMoves[pvIdx].previousScore;
                delta      = Value(17);
                alpha      = std::max(prev - delta, -VALUE_INFINITE);
                beta       = std::min(prev + delta, VALUE_INFINITE);
            }

            while (true)
            {
                Depth adjustedDepth = std::max(1, rootDepth);
                rootDelta           = beta - alpha;
                bestValue           = search<Root>(pos, ss, alpha, beta, adjustedDepth, false);

                if (maxNodes && nodes.load(std::memory_order_relaxed) >= maxNodes)
                {
                    break;
                }

                std::stable_sort(rootMoves.begin() + pvIdx, rootMoves.end());

                // Expand aspiration window for fail low/high.
                // However, if it is the value specified by the argument, it will be treated as fail low/high and break.
                if (bestValue <= alpha)
                {
                    beta  = (alpha + beta) / 2;
                    alpha = std::max(bestValue - delta, -VALUE_INFINITE);
                }
                else if (bestValue >= beta)
                {
                    beta = std::min(bestValue + delta, VALUE_INFINITE);
                }
                else
                    break;

                delta += delta / 4 + 5;
                assert(-VALUE_INFINITE <= alpha && beta <= VALUE_INFINITE);

                // runaway check
                //assert(nodes.load(std::memory_order_relaxed) <= 1000000 );
            }

            std::stable_sort(rootMoves.begin(), rootMoves.begin() + pvIdx + 1);

        }  // multi PV

        completedDepth  = rootDepth;
        lastIterationPV = rootMoves[0].pv;
    }

    // Pass PV_is(ok) to eliminate this PV, there may be NULL_MOVE in the middle.
    // MOVE_WIN has never been thrust. (For now)
    for (Move move : rootMoves[0].pv)
    {
        if (!move.is_ok())
            break;
        pvs.push_back(move);
    }

    // Considering multiPV, the score of rootMoves[0] is returned as bestValue.
    bestValue = rootMoves[0].score;

    maxNodes = 0;

    return ValueAndPV(bestValue, pvs);
}

}  // namespace Stockfish

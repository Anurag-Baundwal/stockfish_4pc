/*
  Stockfish 4PC - Search Implementation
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
#include <vector>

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

namespace {

constexpr int SEARCHEDLIST_CAPACITY = 32;
using SearchedList                  = ValueList<Move, SEARCHEDLIST_CAPACITY>;

// Add a small random component to draw evaluations to avoid 3-fold blindness
Value value_draw(size_t nodes) { return VALUE_DRAW - 1 + Value(nodes & 0x2); }

// Adds current move and appends child pv[]
void update_pv(Move* pv, Move move, const Move* childPv) {
    for (*pv++ = move; childPv && *childPv != Move::none();)
        *pv++ = *childPv++;
    *pv = Move::none();
}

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

void update_continuation_histories(Stack* ss, Piece pc, Square to, int bonus) {
    static constexpr std::array<int, 6> conthist_weights = { 1071, 753, 329, 539, 124, 434 };
    constexpr int CMHCMultipliers[] = {96, 100, 100, 100, 115, 118, 129};
    int positiveCount = 0;

    for (int i = 1; i <= 6; ++i) {
        if (ss->inCheck && i > 2) break;
        if (((ss - i)->currentMove).is_ok()) {
            auto& historyEntry = (*(ss - i)->continuationHistory)[type_of(pc)][to];
            if (historyEntry > 0) positiveCount++;
            int multiplier = CMHCMultipliers[positiveCount];
            historyEntry << (bonus * conthist_weights[i-1] * multiplier / 131072) + 73 * (i < 3);
        }
    }
}

void update_quiet_histories(const Position& pos, Stack* ss, Search::Worker& workerThread, Move move, int bonus) {
    Color us = pos.side_to_move();
    int historyIndex = (static_cast<int>(move.from_sq()) << 8) | static_cast<int>(move.to_sq());
    
    workerThread.mainHistory[us][historyIndex] << bonus;

    if (ss->ply < LOW_PLY_HISTORY_SIZE)
        workerThread.lowPlyHistory[ss->ply][historyIndex] << bonus * 682 / 1024;

    update_continuation_histories(ss, pos.moved_piece(move), move.to_sq(), bonus * 894 / 1024);

    workerThread.sharedHistory.pawn_entry(pos)[pos.moved_piece(move)][move.to_sq()]
      << bonus * (bonus > 0 ? 974 : 543) / 1024;
}

void update_all_stats(const Position& pos, Stack* ss, Search::Worker& workerThread, Move bestMove, Square prevSq, SearchedList& quietsSearched, SearchedList& capturesSearched, Depth depth, Move ttMove) {
    CapturePieceToHistory& captureHistory = workerThread.captureHistory;
    Piece movedPiece = pos.moved_piece(bestMove);

    int bonus = std::min(128 * depth - 77, 1529) + 353 * (bestMove == ttMove) + (ss - 1)->statScore / 32;
    int malus = std::min(882 * depth - 204, 2122);

    if (!pos.capture_stage(bestMove)) {
        update_quiet_histories(pos, ss, workerThread, bestMove, bonus * 806 / 1024);
        int actualMalus = malus * 1113 / 1024;
        for (Move move : quietsSearched) {
            actualMalus = actualMalus * 977 / 1024;
            update_quiet_histories(pos, ss, workerThread, move, -actualMalus);
        }
    } else {
        PieceType capturedPiece = type_of(pos.piece_on(bestMove.to_sq()));
        if (bestMove.type_of() == EN_PASSANT) capturedPiece = PAWN;
        captureHistory[movedPiece][bestMove.to_sq()][capturedPiece] << bonus * 1286 / 1024;
    }

    if (prevSq != SQ_NONE && ((ss - 1)->moveCount == 1 + (ss - 1)->ttHit) && !pos.captured_piece())
        update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, -malus * 616 / 1024);

    for (Move move : capturesSearched) {
        Piece mPiece = pos.moved_piece(move);
        PieceType cPiece = type_of(pos.piece_on(move.to_sq()));
        if (move.type_of() == EN_PASSANT) cPiece = PAWN;
        captureHistory[mPiece][move.to_sq()][cPiece] << -malus * 1559 / 1024;
    }
}

} // namespace

Worker::Worker(SharedState& sharedState, std::unique_ptr<ISearchManager> sm, size_t threadId)
    : sharedHistory(sharedState.sharedHistory),
      threadIdx(threadId), manager(std::move(sm)), options(sharedState.options), threads(sharedState.threads), tt(sharedState.tt) {
    clear();
}

// Reset histories, usually before a new game
void Worker::clear() {
    mainHistory.fill(0);
    lowPlyHistory.fill(98);
    captureHistory.fill(-678);

    // Each thread is responsible for clearing their part of shared history
    size_t totalThreads = std::max(size_t(1), static_cast<size_t>(static_cast<int>(options["Threads"])));
    sharedHistory.pawnHistory.clear_range(-1238, threadIdx, totalThreads);

    ttMoveHistory = 0;

    for (bool inCheck : {false, true})
        for (StatsType c : {NoCaptures, Captures})
            for (auto& to : continuationHistory[inCheck][c])
                for (auto& h : to)
                    h.fill(-523);
}

// Called when the program receives the UCI 'go' command.
// It searches from the root position and outputs the "bestmove".
void Worker::start_searching() {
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
    } else {
        threads.start_searching();  // start non-main threads
        iterative_deepening();      // main thread starts searching
    }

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

    if (bestThread != this)
        main_manager()->pv(*bestThread, threads, tt, bestThread->completedDepth);

    auto bestmove = UCIEngine::move(bestThread->rootMoves[0].pv[0]);
    main_manager()->updates.onBestmove(bestmove, ponder);
}

// Main iterative deepening loop. It calls search() repeatedly with increasing depth 
// until the allocated thinking time has been consumed or the user stops the search.
void Worker::iterative_deepening() {
    SearchManager* mainThread = (is_mainthread() ? main_manager() : nullptr);
    Move pv[MAX_PLY + 1];

    Value alpha, beta, bestValue = -VALUE_INFINITE;
    (void)bestValue; 

    // Search stack setup
    Stack stack[MAX_PLY + 10] = {};
    Stack* ss = stack + 7;
    for (int i = 7; i > 0; --i) {
        (ss - i)->staticEval = VALUE_NONE;
        (ss - i)->statScore = 0; // Initialize sentinel stats to 0
        (ss - i)->continuationHistory = &continuationHistory[0][0][NO_PIECE_TYPE][0]; // Sentinel
    }
    for (int i = 0; i <= MAX_PLY + 2; ++i) (ss + i)->ply = i;
    ss->pv = pv;

    size_t multiPV = std::min(size_t(options["MultiPV"]), rootMoves.size());

    /*
    // [COMMENTED OUT] Stockfish 18 tracker for aspiration window depth reductions
    int searchAgainCounter = 0;
    */

    // Iterative deepening loop until requested to stop or the target depth is reached
    while (++rootDepth < MAX_PLY && !threads.stop && !(limits.depth && mainThread && rootDepth > limits.depth)) {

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
            int delta = 15 + threadIdx % 8 + std::abs(rootMoves[pvIdx].meanSquaredScore) / 3000;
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
                rootDelta = beta - alpha;
                
                bestValue = search<Root>(rootPos, ss, alpha, beta, adjustedDepth, false);
                */

                // Use strict rootDepth instead of adjustedDepth
                bestValue = search<Root>(rootPos, ss, alpha, beta, rootDepth, false);

                // Bring the best move to the front
                std::stable_sort(rootMoves.begin() + pvIdx, rootMoves.begin() + rootMoves.size());

                if (threads.stop) break;

                // When failing high/low give some update before a re-search.
                if (mainThread && multiPV == 1 && (bestValue <= alpha || bestValue >= beta)
                    && nodes > 10000000)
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

            if (threads.stop) break;
        }

        if (!threads.stop) {
            completedDepth = rootDepth;
            lastIterationPV = rootMoves[0].pv;
        }

        // Have we found a "mate in x" after a completed iteration?
        if (limits.mate && !threads.stop
            && ((rootMoves[0].score >= VALUE_MATE_IN_MAX_PLY && VALUE_MATE - rootMoves[0].score <= 2 * limits.mate)
                || (rootMoves[0].score <= VALUE_MATED_IN_MAX_PLY && VALUE_MATE + rootMoves[0].score <= 2 * limits.mate)))
            threads.stop = true;

        if (!mainThread) continue;

        // Provide UCI updates
        if (!threads.stop || nodes > 10000000)
            main_manager()->pv(*this, threads, tt, rootDepth);

        // Do we have time for the next iteration? Can we stop searching now?
        if (!threads.stop && !mainThread->stopOnPonderhit) {
            auto elapsedTime = elapsed();

            if (limits.use_time_management()) {
                double totalTime = mainThread->tm.optimum(); 

                if (elapsedTime > std::min(totalTime, (double)mainThread->tm.maximum())) {
                    if (mainThread->ponder) mainThread->stopOnPonderhit = true;
                    else threads.stop = true;
                } else {
                    threads.increaseDepth = mainThread->ponder || elapsedTime <= totalTime * 0.50;
                }
            } else if (limits.movetime && elapsedTime >= limits.movetime) {
                if (mainThread->ponder) mainThread->stopOnPonderhit = true;
                else threads.stop = true;
            } else if (limits.nodes && threads.nodes_searched() >= limits.nodes) {
                if (mainThread->ponder) mainThread->stopOnPonderhit = true;
                else threads.stop = true;
            }
        }
    }
}

void Worker::do_move(Position& pos, const Move move, StateInfo& st, Stack* const ss) {
    bool capture = pos.capture_stage(move);
    Piece pc = pos.moved_piece(move);
    // Preferable over fetch_add to avoid locking instructions
    nodes.store(nodes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    
    pos.do_move(move, st, &tt);

    if (ss != nullptr) {
        ss->currentMove = move;
        ss->continuationHistory = &continuationHistory[ss->inCheck][capture][type_of(pc)][move.to_sq()];
    }
}

void Worker::do_null_move(Position& pos, StateInfo& st, Stack* const ss) {
    pos.do_null_move(st);
    if (ss != nullptr) {
        ss->currentMove = Move::null();
        ss->continuationHistory = &continuationHistory[0][0][NO_PIECE_TYPE][0];
    }
}

void Worker::undo_null_move(Position& pos) {
    pos.undo_null_move();
}

void Worker::undo_move(Position& pos, const Move move) {
    pos.undo_move(move);
}

// Main search function for both PV and non-PV nodes. Currently implements
// a stripped-down Alpha-Beta + Principal Variation Search (PVS) framework.
template<NodeType nodeType>
Value Worker::search(Position& pos, Stack* ss, Value alpha, Value beta, Depth depth, bool cutNode) {
    
    constexpr bool PvNode   = nodeType != NonPV;
    constexpr bool rootNode = nodeType == Root;

    // Step 1. Terminal conditions (base depth evaluation)
    if (depth <= 0)
        return qsearch<PvNode ? PV : NonPV>(pos, ss, alpha, beta);

    // Limit the depth if extensions made it too large
    depth = std::min(depth, MAX_PLY - 1);

    // Step 2. Check for the available remaining time
    // Explicitly invoked during search to ensure we stop immediately on movetime limits
    if (is_mainthread())
        main_manager()->check_time(*this);

    if (!rootNode) {
        // Step 3. Check for aborted search and immediate draw
        if (threads.stop.load(std::memory_order_relaxed) || pos.is_draw(ss->ply) || ss->ply >= MAX_PLY)
            return (ss->ply >= MAX_PLY && !pos.checkers()) ? evaluate(pos) : value_draw(nodes);

        // Step 4. Mate distance pruning
        alpha = std::max(mated_in(ss->ply), alpha);
        beta  = std::min(mate_in(ss->ply + 1), beta);
        if (alpha >= beta) return alpha;
    }

    Move pv[MAX_PLY + 1];
    StateInfo st;

    Value bestValue = -VALUE_INFINITE;
    Value value;

    // Initialize node
    ss->inCheck = pos.checkers().operator bool();
    ss->moveCount = 0;
    
    // Used to send selDepth info to GUI
    if (PvNode && selDepth < ss->ply + 1) 
        selDepth = ss->ply + 1;

    bool priorCapture = pos.captured_piece() != NO_PIECE;
    SearchedList capturesSearched;
    SearchedList quietsSearched;

    // Step 5. 4PC: Check for immediate game end (King capture)
    // In 4PC, kings can be left exposed to another player due to turn interleaving.
    if (!rootNode) {
        Value gameEndVal;
        if (pos.is_immediate_game_end(gameEndVal, ss->ply)) {
            return gameEndVal;
        }
    }

    // Step 6. Transposition table lookup
    Key posKey = pos.key();
    auto [ttHit, ttData, ttWriter] = tt.probe(posKey);

    ss->ttHit = ttHit;
    ttData.move = rootNode ? rootMoves[pvIdx].pv[0] : ttHit ? ttData.move : Move::none();
    ttData.value = ttHit ? value_from_tt(ttData.value, ss->ply, pos.rule50_count()) : VALUE_NONE;
    ss->ttPv = PvNode || (ttHit && ttData.is_pv);

    // Step 7. Static evaluation of the position
    Value unadjustedStaticEval = VALUE_NONE;
    Value eval;

    if (ss->inCheck) {
        ss->staticEval = eval = VALUE_NONE;
    } else if (ss->ttHit) {
        unadjustedStaticEval = ttData.eval;
        if (!is_valid(unadjustedStaticEval))
            unadjustedStaticEval = evaluate(pos);
        
        ss->staticEval = eval = unadjustedStaticEval;

        if (is_valid(ttData.value) && (ttData.bound & (ttData.value > eval ? BOUND_LOWER : BOUND_UPPER)))
            eval = ttData.value;
    } else {
        unadjustedStaticEval = evaluate(pos);
        ss->staticEval = eval = unadjustedStaticEval;

        ttWriter.write(posKey, VALUE_NONE, ss->ttPv, BOUND_NONE, DEPTH_UNSEARCHED, Move::none(), unadjustedStaticEval, tt.generation());
    }

    // At non-PV nodes we check for an early TT cutoff
    if (!PvNode && !ss->excludedMove && ttData.depth > depth - (ttData.value <= beta)
        && is_valid(ttData.value)
        && (ttData.bound & (ttData.value >= beta ? BOUND_LOWER : BOUND_UPPER))
        && (cutNode == (ttData.value >= beta) || depth > 5))
    {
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

    // -----------------------------------------------------------
    //  Null Move Pruning (NMP)
    // -----------------------------------------------------------
    // If the opponent is not threatening us and we have enough material,
    // we can pass the turn to see if the opponent can actually do damage.
    // If they cannot (the null move search still fails high), we can safely prune.
    // Since the evaluation is currently basic (HCE without deep king safety),
    // we use a conservative margin (beta + 50) to prevent missing tactics.
    if (!PvNode 
        && !ss->inCheck 
        && ss->staticEval >= beta
        && !ss->excludedMove
        && (ss - 1)->currentMove != Move::null()
        && pos.non_pawn_material(pos.side_to_move()) > VALUE_ZERO
        && beta > -VALUE_KNOWN_WIN
        && beta < VALUE_KNOWN_WIN
        && depth >= 2)
    {
        ss->currentMove = Move::null();
        
        // Null move dynamic reduction based on depth and evaluation margin.
        Depth R = 3 + depth / 4;
        
        do_null_move(pos, st, ss);

        // Perform a zero-window search 
        Value nullValue = -search<NonPV>(pos, ss + 1, -beta, -beta + 1, depth - R, !cutNode);

        undo_null_move(pos);

        if (nullValue >= beta) {
            // Do not return unproven mate scores; clamp to beta
            return nullValue >= VALUE_MATE_IN_MAX_PLY ? beta : nullValue;
        }
    }

    // Prepare to search the moves
    const PieceToHistory* contHist[] = {
      (ss - 1)->continuationHistory, (ss - 2)->continuationHistory, (ss - 3)->continuationHistory,
      (ss - 4)->continuationHistory, (ss - 5)->continuationHistory, (ss - 6)->continuationHistory};

    MovePicker mp(pos, ttData.move, depth, &mainHistory, &lowPlyHistory, &captureHistory, contHist, &sharedHistory, ss->ply);

    Move move, bestMove = Move::none();

    if (PvNode) (ss + 1)->pv = pv;

    // Step 8. Loop through all pseudo-legal moves until no moves remain or a beta cutoff occurs.
    while ((move = mp.next_move()) != Move::none()) {
        assert(move.is_ok());

        // Check for legality
        if (!pos.legal(move)) continue;

        // At root obey the "searchmoves" option and skip moves not listed in Root Root Move List.
        if (rootNode && !std::count(rootMoves.begin() + pvIdx, rootMoves.begin() + rootMoves.size(), move))
            continue;

        ss->moveCount++;

        bool capture = pos.capture_stage(move);
        Piece movedPiece = pos.moved_piece(move);

        if (capture) {
            PieceType capturedPiece = type_of(pos.piece_on(move.to_sq()));
            if (move.type_of() == EN_PASSANT) capturedPiece = PAWN;
            ss->statScore = 863 * int(PieceValue[make_piece(RED, capturedPiece)]) / 128
                          + captureHistory[movedPiece][move.to_sq()][capturedPiece];
        } else {
            int historyIndex = (static_cast<int>(move.from_sq()) << 8) | static_cast<int>(move.to_sq());
            ss->statScore = 2 * mainHistory[pos.side_to_move()][historyIndex]
                          + (*contHist[0])[type_of(movedPiece)][move.to_sq()]
                          + (*contHist[1])[type_of(movedPiece)][move.to_sq()];
        }
        
        if (rootNode && is_mainthread() && nodes > 500000)
            main_manager()->updates.onIter({depth, UCIEngine::move(move), ss->moveCount + pvIdx});

        if (PvNode) (ss + 1)->pv[0] = Move::none();

        // Step 9. Make the move
        do_move(pos, move, st, ss);

        // Step 10. Principal Variation Search (PVS)
        if (PvNode && ss->moveCount > 1) {
            value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha, depth - 1, true);
            if (value > alpha && value < beta) {
                value = -search<PV>(pos, ss + 1, -beta, -alpha, depth - 1, false);
            }
        } else {
            value = -search<PvNode ? PV : NonPV>(pos, ss + 1, -beta, -alpha, depth - 1, PvNode ? false : !cutNode);
        }

        // Step 11. Undo move
        undo_move(pos, move);

        // Finished searching the move. If a stop occurred, return immediately.
        if (threads.stop.load(std::memory_order_relaxed))
            return VALUE_ZERO;

        // Step 12. Check for a new best move
        if (rootNode) {
            RootMove& rm = *std::find(rootMoves.begin(), rootMoves.end(), move);
            rm.effort += 1;
            
            // Update average score and mean squared score to compute future window size
            rm.averageScore = rm.averageScore != -VALUE_INFINITE ? (value + rm.averageScore) / 2 : value;

            rm.meanSquaredScore = rm.meanSquaredScore != -VALUE_INFINITE * VALUE_INFINITE
                                  ? (value * std::abs(value) + rm.meanSquaredScore) / 2
                                  : value * std::abs(value);

            // PV move or new best move?
            if (ss->moveCount == 1 || value > alpha) {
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
                    
                if (ss->moveCount > 1 && !pvIdx) ++bestMoveChanges;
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
                if (value >= beta) break; // Beta cutoff
            }
        }
        
        if (move != bestMove && ss->moveCount <= SEARCHEDLIST_CAPACITY) {
            if (capture) capturesSearched.push_back(move);
            else quietsSearched.push_back(move);
        }
    }

    // Step 13. Checkmate and stalemate resolution
    if (ss->moveCount == 0) {
        bestValue = ss->inCheck ? mated_in(ss->ply) : VALUE_DRAW;
    }
    else if (bestMove) {
        Square prevSq = ((ss - 1)->currentMove).is_ok() ? ((ss - 1)->currentMove).to_sq() : SQ_NONE;
        update_all_stats(pos, ss, *this, bestMove, prevSq, quietsSearched, capturesSearched, depth, ttData.move);
        if (!PvNode)
            ttMoveHistory << (bestMove == ttData.move ? 805 : -787);
    }
    // Bonus for prior quiet countermove that caused the fail low
    else if (!priorCapture && ((ss - 1)->currentMove).is_ok()) {
        Square prevSq = ((ss - 1)->currentMove).to_sq();
        Square prevFromSq = ((ss - 1)->currentMove).from_sq();
        int historyIndex = (int(prevFromSq) << 8) | int(prevSq);

        int bonusScale = -232;
        bonusScale -= (ss - 1)->statScore / 108;
        bonusScale += std::min(59 * depth, 454);
        bonusScale += 169 * ((ss - 1)->moveCount > 8);
        
        bonusScale = std::max(bonusScale, 0);
        const int scaledBonus = std::min(135 * depth - 80, 1400) * bonusScale;

        update_continuation_histories(ss - 1, pos.piece_on(prevSq), prevSq, scaledBonus * 221 / 16384);
        
        Color prevPlayer = pos.side_to_move();
        --prevPlayer; // Get the player who made the previous move
        mainHistory[prevPlayer][historyIndex] << scaledBonus * 235 / 32768;

        if (type_of(pos.piece_on(prevSq)) != PAWN && ((ss - 1)->currentMove).type_of() != PROMOTION)
            sharedHistory.pawn_entry(pos)[pos.piece_on(prevSq)][prevSq] << scaledBonus * 290 / 8192;
    }
    // Bonus for prior capture countermove that caused the fail low
    else if (priorCapture && ((ss - 1)->currentMove).is_ok()) {
        Square prevSq = ((ss - 1)->currentMove).to_sq();
        Piece capturedPiece = pos.captured_piece();
        assert(capturedPiece != NO_PIECE);
        captureHistory[pos.piece_on(prevSq)][prevSq][type_of(capturedPiece)] << 1018;
    }

    // If no good move is found and the previous position was ttPv, 
    // the previous opponent move is probably good and the new position is added to the search tree.
    if (bestValue <= alpha)
        ss->ttPv = ss->ttPv || (ss - 1)->ttPv;

    // Step 14. Save gathered info in transposition table.
    if (!(rootNode && pvIdx))
        ttWriter.write(posKey, value_to_tt(bestValue, ss->ply), ss->ttPv,
                       bestValue >= beta    ? BOUND_LOWER
                       : PvNode && bestMove ? BOUND_EXACT
                                            : BOUND_UPPER,
                       ss->moveCount != 0 ? depth : std::min(MAX_PLY - 1, depth + 6), bestMove,
                       unadjustedStaticEval, tt.generation());

    return bestValue;
}

// Quiescence search function, which is called by the main search function with
// depth zero, or recursively with further decreasing depth. With depth <= 0, we
// "should" be using static eval only, but tactical moves may confuse the static eval.
// To fight this horizon effect, we implement this qsearch of tactical moves.
template<NodeType nodeType>
Value Worker::qsearch(Position& pos, Stack* ss, Value alpha, Value beta) {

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

    Key posKey;
    Move move, bestMove;
    Value bestValue, value, futilityBase;
    bool pvHit, givesCheck, capture;
    int moveCount;

    // Step 1. Initialize node
    if (PvNode) {
        (ss + 1)->pv = pv;
        ss->pv[0] = Move::none();
    }

    bestMove = Move::none();
    ss->inCheck = pos.checkers().operator bool();
    moveCount = 0;

    // Used to send selDepth info to GUI
    if (PvNode && selDepth < ss->ply + 1)
        selDepth = ss->ply + 1;

    // Step 2. Check for an immediate draw or maximum ply reached
    if (pos.is_draw(ss->ply) || ss->ply >= MAX_PLY)
        return (ss->ply >= MAX_PLY && !ss->inCheck) ? evaluate(pos) : value_draw(nodes);

    assert(0 <= ss->ply && ss->ply < MAX_PLY);

    // Step 3. 4PC: Check for immediate game end (King capture)
    Value gameEndVal;
    if (pos.is_immediate_game_end(gameEndVal, ss->ply)) {
        return gameEndVal;
    }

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
        if (ss->ttHit) {
            unadjustedStaticEval = ttData.eval;
            if (!is_valid(unadjustedStaticEval))
                unadjustedStaticEval = evaluate(pos);
            
            ss->staticEval = bestValue = unadjustedStaticEval;

            if (is_valid(ttData.value) && !is_decisive(ttData.value)
                && (ttData.bound & (ttData.value > bestValue ? BOUND_LOWER : BOUND_UPPER)))
                bestValue = ttData.value;
        } else {
            unadjustedStaticEval = evaluate(pos);
            ss->staticEval = bestValue = unadjustedStaticEval;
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

        futilityBase = ss->staticEval + 328;
    }

    Square prevSq = ((ss - 1)->currentMove).is_ok() ? ((ss - 1)->currentMove).to_sq() : SQ_NONE;

    const PieceToHistory* contHist[] = {
      (ss - 1)->continuationHistory, (ss - 2)->continuationHistory, (ss - 3)->continuationHistory,
      (ss - 4)->continuationHistory, (ss - 5)->continuationHistory, (ss - 6)->continuationHistory};

    // Initialize a MovePicker object for the current position
    MovePicker mp(pos, ttData.move, DEPTH_QS, &mainHistory, &lowPlyHistory, &captureHistory, contHist, &sharedHistory, ss->ply);

    // Step 6. Loop through all pseudo-legal moves until no moves remain or a beta cutoff occurs.
    while ((move = mp.next_move()) != Move::none()) {
        assert(move.is_ok());

        if (!pos.legal(move))
            continue;

        givesCheck = pos.gives_check(move);
        capture = pos.capture_stage(move);

        moveCount++;

        // Step 7. Pruning
        if (!is_loss(bestValue)) {
            // Futility pruning and moveCount pruning
            if (!givesCheck 
                && move.to_sq() != prevSq 
                && !is_loss(futilityBase)
                && move.type_of() != PROMOTION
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
            if (!pos.see_ge(move, -73))
                continue;
        }

        // Step 8. Make and search the move
        do_move(pos, move, st, ss);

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

TimePoint Worker::elapsed() const {
    return main_manager()->tm.elapsed([this]() { return threads.nodes_searched(); });
}

TimePoint Worker::elapsed_time() const { 
    return main_manager()->tm.elapsed_time(); 
}

Value Worker::evaluate(const Position& pos) {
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

}  // namespace Stockfish
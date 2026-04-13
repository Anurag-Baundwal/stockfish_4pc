/*
  Stockfish 4PC - Search Implementation
*/

#include "search.h"
#include <algorithm>
#include <cassert>

#include "evaluate.h"
#include "movegen.h"
#include "movepick.h"
#include "thread.h"
#include "tt.h"
#include "uci.h"
#include "ucioption.h"

namespace Stockfish {
namespace Search {

namespace {
    Value value_to_tt(Value v, int ply) { return is_win(v) ? v + ply : is_loss(v) ? v - ply : v; }
    Value value_from_tt(Value v, int ply, int /*r50c*/) {
        if (!is_valid(v)) return VALUE_NONE;
        if (is_win(v)) return v - ply;
        if (is_loss(v)) return v + ply;
        return v;
    }

    void update_pv(Move* pv, Move move, const Move* childPv) {
        for (*pv++ = move; childPv && *childPv != Move::none();) *pv++ = *childPv++;
        *pv = Move::none();
    }
}

Worker::Worker(SharedState& sharedState, std::unique_ptr<ISearchManager> sm, size_t threadId)
    : threadIdx(threadId), manager(std::move(sm)), options(sharedState.options), threads(sharedState.threads), tt(sharedState.tt) {
    clear();
}

void Worker::clear() {
    nodes = 0;
}

TimePoint Worker::elapsed() const {
    return main_manager()->tm.elapsed([this]() { return threads.nodes_searched(); });
}

void Worker::start_searching() {
    lastIterationPV.clear();

    if (!is_mainthread()) {
        iterative_deepening();
        return;
    }

    main_manager()->tm.init(limits, rootPos.side_to_move(), rootPos.game_ply(), options);
    tt.new_search();

    if (rootMoves.empty()) {
        rootMoves.emplace_back(Move::none());
        Value val = rootPos.checkers() ? -VALUE_MATE : VALUE_DRAW;
        InfoShort info;
        info.depth = 0;
        info.score = make_score(val, val);
        main_manager()->updates.onUpdateNoMoves(info);
    } else {
        threads.start_searching();
        iterative_deepening();
    }

    // Busy wait for stop/ponderhit ONLY if in infinite/ponder mode
    // Otherwise, we exit immediately after iterative_deepening() finishes its limits.
    while (!threads.stop && (main_manager()->ponder || limits.infinite)) {}

    threads.stop = true;
    threads.wait_for_search_finished();

    Worker* bestThread = threads.get_best_thread()->worker.get();
    
    std::string ponderMoveStr = "";
    if (bestThread->rootMoves[0].pv.size() > 1)
        ponderMoveStr = UCIEngine::move(bestThread->rootMoves[0].pv[1]);

    auto bestmoveStr = UCIEngine::move(bestThread->rootMoves[0].pv[0]);
    main_manager()->updates.onBestmove(bestmoveStr, ponderMoveStr);
}

void Worker::iterative_deepening() {
    SearchManager* mainThread = (is_mainthread() ? main_manager() : nullptr);

    Move pv[MAX_PLY + 1];
    Value alpha, beta;

    Stack stack[MAX_PLY + 10] = {};
    Stack* ss = stack + 7;

    for (int i = 0; i <= MAX_PLY + 2; ++i) (ss + i)->ply = i;
    ss->pv = pv;

    size_t multiPV = std::min(size_t(options["MultiPV"]), rootMoves.size());

    while (++rootDepth < MAX_PLY && !threads.stop && !(limits.depth && mainThread && rootDepth > limits.depth)) {
        for (RootMove& rm : rootMoves) rm.previousScore = rm.score;

        for (pvIdx = 0; pvIdx < multiPV; ++pvIdx) {
            selDepth = 0;
            alpha = -VALUE_INFINITE;
            beta = VALUE_INFINITE;

            search<Root>(rootPos, ss, alpha, beta, rootDepth, false);

            std::stable_sort(rootMoves.begin() + pvIdx, rootMoves.end());

            if (threads.stop) break;

            if (mainThread)
                main_manager()->pv(*this, threads, tt, rootDepth);
        }

        if (!threads.stop) {
            completedDepth = rootDepth;
            lastIterationPV = rootMoves[0].pv;
        }

        if (limits.mate && !threads.stop && 
           ((rootMoves[0].score >= VALUE_MATE_IN_MAX_PLY && VALUE_MATE - rootMoves[0].score <= 2 * limits.mate) ||
            (rootMoves[0].score <= VALUE_MATED_IN_MAX_PLY && VALUE_MATE + rootMoves[0].score <= 2 * limits.mate))) {
            threads.stop = true;
        }

        if (!mainThread) continue;

        if (limits.use_time_management() && !threads.stop && !mainThread->stopOnPonderhit) {
            auto elapsedTime = elapsed();
            if (elapsedTime > std::min(mainThread->tm.optimum(), mainThread->tm.maximum())) {
                if (mainThread->ponder) mainThread->stopOnPonderhit = true;
                else threads.stop = true;
            }
        }
    }
}

template<NodeType nodeType>
Value Worker::search(Position& pos, Stack* ss, Value alpha, Value beta, Depth depth, bool /*cutNode*/) {
    constexpr bool PvNode = nodeType != NonPV;
    constexpr bool rootNode = nodeType == Root;

    if (depth <= 0) return qsearch<PvNode ? PV : NonPV>(pos, ss, alpha, beta);
    depth = std::min(depth, MAX_PLY - 1);

    Value gameResult;
    if (pos.is_game_end(gameResult, ss->ply)) return gameResult;

    if (!rootNode) {
        if (threads.stop.load(std::memory_order_relaxed) || ss->ply >= MAX_PLY)
            return (ss->ply >= MAX_PLY && !pos.checkers()) ? Eval::evaluate(pos) : VALUE_DRAW;

        alpha = std::max(mated_in(ss->ply), alpha);
        beta = std::min(mate_in(ss->ply + 1), beta);
        if (alpha >= beta) return alpha;
    }

    Move pv[MAX_PLY + 1];
    StateInfo st;
    Key posKey = pos.key();
    Move move, bestMove = Move::none();
    Value bestValue = -VALUE_INFINITE;
    int moveCount = 0;
    
    ss->inCheck = pos.checkers().operator bool();

    if (is_mainthread()) main_manager()->check_time(*this);
    if (PvNode && selDepth < ss->ply + 1) selDepth = ss->ply + 1;

    auto [ttHit, ttData, ttWriter] = tt.probe(posKey);
    Move ttMove = rootNode ? rootMoves[pvIdx].pv[0] : ttHit ? ttData.move : Move::none();
    Value ttValue = ttHit ? value_from_tt(ttData.value, ss->ply, pos.rule50_count()) : VALUE_NONE;
    ss->ttPv = PvNode || (ttHit && ttData.is_pv);

    if (!PvNode && ttData.depth >= depth && is_valid(ttValue) &&
        (ttData.bound & (ttValue >= beta ? BOUND_LOWER : BOUND_UPPER))) {
        return ttValue;
    }

    ss->staticEval = ss->inCheck ? VALUE_NONE : Eval::evaluate(pos);

    MovePicker mp(pos, ttMove, depth);

    while ((move = mp.next_move()) != Move::none()) {
        if (!pos.legal(move)) continue;
        
        // Root move filtering logic
        if (rootNode && std::find(rootMoves.begin() + pvIdx, rootMoves.end(), move) == rootMoves.end())
            continue;

        ss->moveCount = ++moveCount;
        if (PvNode) (ss + 1)->pv = nullptr;

        pos.do_move(move, st);
        nodes++;

        Value value;
        // CORRECT RECURSION: search<Root> must call children as PV or NonPV
        if (moveCount == 1) {
            value = -search<PvNode ? PV : NonPV>(pos, ss + 1, -beta, -alpha, depth - 1, false);
        } else {
            // PVS Zero-window search
            value = -search<NonPV>(pos, ss + 1, -(alpha + 1), -alpha, depth - 1, true);
            if (PvNode && value > alpha && value < beta) {
                value = -search<PV>(pos, ss + 1, -beta, -alpha, depth - 1, false);
            }
        }

        pos.undo_move(move);

        if (threads.stop.load(std::memory_order_relaxed)) return VALUE_ZERO;

        if (rootNode) {
            RootMove& rm = *std::find(rootMoves.begin(), rootMoves.end(), move);
            if (moveCount == 1 || value > alpha) {
                rm.score = rm.uciScore = value;
                rm.selDepth = selDepth;
                rm.pv.resize(1);
                for (Move* m = (ss + 1)->pv; m && *m != Move::none(); ++m) rm.pv.push_back(*m);
            } else {
                rm.score = -VALUE_INFINITE; 
            }
        }

        if (value > bestValue) {
            bestValue = value;
            if (value > alpha) {
                bestMove = move;
                if (PvNode && !rootNode) update_pv(ss->pv, move, (ss + 1)->pv);
                if (value >= beta) break; 
                alpha = value; 
            }
        }
    }

    if (!moveCount) bestValue = ss->inCheck ? mated_in(ss->ply) : VALUE_DRAW;

    ttWriter.write(posKey, value_to_tt(bestValue, ss->ply), ss->ttPv, 
                   bestValue >= beta ? BOUND_LOWER : (PvNode && bestMove) ? BOUND_EXACT : BOUND_UPPER,
                   depth, bestMove, ss->staticEval, tt.generation());

    return bestValue;
}

template<NodeType nodeType>
Value Worker::qsearch(Position& pos, Stack* ss, Value alpha, Value beta) {
    constexpr bool PvNode = nodeType == PV;

    Value gameResult;
    if (pos.is_game_end(gameResult, ss->ply)) return gameResult;
    if (ss->ply >= MAX_PLY) return !pos.checkers() ? Eval::evaluate(pos) : VALUE_DRAW;

    Move pv[MAX_PLY + 1];
    StateInfo st;
    Key posKey = pos.key();
    Move move, bestMove = Move::none();
    int moveCount = 0;

    if (PvNode) {
        (ss + 1)->pv = pv;
        ss->pv[0] = Move::none();
        if (selDepth < ss->ply + 1) selDepth = ss->ply + 1;
    }

    ss->inCheck = pos.checkers().operator bool();

    auto [ttHit, ttData, ttWriter] = tt.probe(posKey);
    Move ttMove = ttHit ? ttData.move : Move::none();
    Value ttValue = ttHit ? value_from_tt(ttData.value, ss->ply, pos.rule50_count()) : VALUE_NONE;

    if (!PvNode && ttData.depth >= DEPTH_QS && is_valid(ttValue) &&
        (ttData.bound & (ttValue >= beta ? BOUND_LOWER : BOUND_UPPER))) {
        return ttValue;
    }

    Value bestValue = -VALUE_INFINITE;

    if (ss->inCheck) {
        ss->staticEval = VALUE_NONE;
    } else {
        ss->staticEval = bestValue = Eval::evaluate(pos);
        if (bestValue >= beta) {
            ttWriter.write(posKey, value_to_tt(bestValue, ss->ply), false, BOUND_LOWER, DEPTH_UNSEARCHED, Move::none(), ss->staticEval, tt.generation());
            return bestValue;
        }
        if (bestValue > alpha) alpha = bestValue;
    }

    MovePicker mp(pos, ttMove, DEPTH_QS); 

    while ((move = mp.next_move()) != Move::none()) {
        if (!pos.legal(move)) continue;

        moveCount++;
        pos.do_move(move, st);
        nodes++;
        Value value = -qsearch<nodeType>(pos, ss + 1, -beta, -alpha);
        pos.undo_move(move);

        if (value > bestValue) {
            bestValue = value;
            if (value > alpha) {
                bestMove = move;
                if (PvNode) update_pv(ss->pv, move, (ss + 1)->pv);
                if (value >= beta) break;
                alpha = value;
            }
        }
    }

    if (ss->inCheck && !moveCount) return mated_in(ss->ply);

    ttWriter.write(posKey, value_to_tt(bestValue, ss->ply), false, 
                   bestValue >= beta ? BOUND_LOWER : BOUND_UPPER, 
                   DEPTH_QS, bestMove, ss->staticEval, tt.generation());

    return bestValue;
}

void SearchManager::check_time(Search::Worker& worker) {
    if (--callsCnt > 0) return;
    callsCnt = 512;

    if (ponder) return;

    TimePoint elapsed = tm.elapsed([&worker]() { return worker.threads.nodes_searched(); });

    if (worker.completedDepth >= 1) {
        if (worker.limits.use_time_management() && (elapsed > tm.maximum() || stopOnPonderhit))
            worker.threads.stop = true;
        else if (worker.limits.movetime && elapsed >= worker.limits.movetime)
            worker.threads.stop = true;
        else if (worker.limits.nodes && worker.threads.nodes_searched() >= worker.limits.nodes)
            worker.threads.stop = true;
    }
}

void SearchManager::pv(Search::Worker& worker, const ThreadPool& threads, const TranspositionTable& tt, Depth depth) {
    const auto nodes = threads.nodes_searched();
    auto& rootMoves = worker.rootMoves;
    size_t multiPV = std::min(size_t(worker.options["MultiPV"]), rootMoves.size());

    for (size_t i = 0; i < multiPV; ++i) {
        if (depth == 1 && rootMoves[i].score == -VALUE_INFINITE && i > 0) continue;

        Value v = rootMoves[i].score != -VALUE_INFINITE ? rootMoves[i].score : rootMoves[i].previousScore;
        if (v == -VALUE_INFINITE) v = VALUE_ZERO;

        std::string pvStr;
        for (Move m : rootMoves[i].pv) pvStr += UCIEngine::move(m) + " ";
        if (!pvStr.empty()) pvStr.pop_back();

        InfoFull info;
        info.depth    = depth;
        info.selDepth = rootMoves[i].selDepth;
        info.multiPV  = i + 1;
        info.score    = make_score(v, v); 
        info.nodes    = nodes;
        info.timeMs   = std::max(TimePoint(1), tm.elapsed_time());
        info.nps      = nodes * 1000 / info.timeMs;
        info.pv       = pvStr;
        info.hashfull = tt.hashfull();

        updates.onUpdateFull(info);
    }
}

} // namespace Search
} // namespace Stockfish
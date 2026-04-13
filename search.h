/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Copyright (C) 2004-2026 The Stockfish developers (see AUTHORS file)

  Stockfish is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  Stockfish is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef SEARCH_H_INCLUDED
#define SEARCH_H_INCLUDED

#include <atomic>
#include <vector>
#include <string_view>
#include <functional>

#include "types.h"
#include "position.h"
#include "timeman.h"

namespace Stockfish {

class TranspositionTable;
class ThreadPool;
class OptionsMap;

namespace Search {

enum NodeType { NonPV, PV, Root };

struct Stack {
    Move* pv;
    int   ply;
    Move  currentMove;
    Move  excludedMove;
    Value staticEval;
    int   moveCount;
    bool  inCheck;
    bool  ttPv;
    bool  ttHit;
};

struct RootMove {
    explicit RootMove(Move m) : pv(1, m) {}
    bool operator==(const Move& m) const { return pv[0] == m; }
    bool operator<(const RootMove& m) const {
        return m.score != score ? m.score < score : m.previousScore < previousScore;
    }

    uint64_t          effort           = 0;
    Value             score            = -VALUE_INFINITE;
    Value             previousScore    = -VALUE_INFINITE;
    Value             uciScore         = -VALUE_INFINITE;
    int               selDepth         = 0;
    std::vector<Move> pv;
};

using RootMoves = std::vector<RootMove>;

struct LimitsType {
    LimitsType() {
        time[RED] = time[BLUE] = time[YELLOW] = time[GREEN] = 0;
        inc[RED]  = inc[BLUE]  = inc[YELLOW]  = inc[GREEN]  = 0;
        npmsec = movetime = 0;
        movestogo = depth = mate = perft = infinite = 0;
        nodes      = 0;
        ponderMode = false;
    }

    bool use_time_management() const { return time[RED] || time[BLUE] || time[YELLOW] || time[GREEN]; }

    std::vector<std::string> searchmoves;
    TimePoint                time[COLOR_NB], inc[COLOR_NB], npmsec, movetime, startTime;
    int                      movestogo, depth, mate, perft, infinite;
    uint64_t                 nodes;
    bool                     ponderMode;
};

struct SharedState {
    SharedState(const OptionsMap& optionsMap, ThreadPool& threadPool, TranspositionTable& transpositionTable) :
        options(optionsMap), threads(threadPool), tt(transpositionTable) {}

    const OptionsMap&   options;
    ThreadPool&         threads;
    TranspositionTable& tt;
};

class Worker;

class ISearchManager {
   public:
    virtual ~ISearchManager() {}
    virtual void check_time(Search::Worker&) = 0;
};

struct InfoShort { int depth; Score score; };

struct InfoFull: InfoShort {
    int              selDepth;
    size_t           multiPV;
    std::string_view wdl;
    std::string_view bound;
    size_t           timeMs;
    size_t           nodes;
    size_t           nps;
    std::string_view pv;
    int              hashfull;
};

struct InfoIteration {
    int              depth;
    std::string_view currmove;
    size_t           currmovenumber;
};

class SearchManager: public ISearchManager {
   public:
    using UpdateShort    = std::function<void(const InfoShort&)>;
    using UpdateFull     = std::function<void(const InfoFull&)>;
    using UpdateIter     = std::function<void(const InfoIteration&)>;
    using UpdateBestmove = std::function<void(std::string_view, std::string_view)>;

    struct UpdateContext {
        UpdateShort    onUpdateNoMoves;
        UpdateFull     onUpdateFull;
        UpdateIter     onIter;
        UpdateBestmove onBestmove;
    };

    SearchManager(const UpdateContext& updateContext) : updates(updateContext) {}

    void check_time(Search::Worker& worker) override;
    void pv(Search::Worker& worker, const ThreadPool& threads, const TranspositionTable& tt, Depth depth);

    TimeManagement       tm;
    int                  callsCnt = 0;
    std::atomic_bool     ponder;
    bool                 stopOnPonderhit = false;
    double               originalTimeAdjust = -1;
    double               previousTimeReduction = 0.85;
    Value                bestPreviousScore = VALUE_INFINITE;
    Value                bestPreviousAverageScore = VALUE_INFINITE;

    const UpdateContext& updates;
};

class NullSearchManager: public ISearchManager {
   public:
    void check_time(Search::Worker&) override {}
};

class Worker {
   public:
    Worker(SharedState&, std::unique_ptr<ISearchManager>, size_t);

    void clear();
    void start_searching();
    bool is_mainthread() const { return threadIdx == 0; }

   private:
    void iterative_deepening();

    template<NodeType nodeType>
    Value search(Position& pos, Stack* ss, Value alpha, Value beta, Depth depth, bool cutNode);

    template<NodeType nodeType>
    Value qsearch(Position& pos, Stack* ss, Value alpha, Value beta);

    SearchManager* main_manager() const {
        assert(threadIdx == 0);
        return static_cast<SearchManager*>(manager.get());
    }

    TimePoint elapsed() const;

    LimitsType            limits;
    size_t                pvIdx, pvLast;
    std::atomic<uint64_t> nodes;
    int                   selDepth;
    std::atomic<uint64_t> bestMoveChanges;
    int                   nmpMinPly;

    Position          rootPos;
    StateInfo         rootState;
    RootMoves         rootMoves;
    Depth             rootDepth, completedDepth;
    std::vector<Move> lastIterationPV;

    size_t                          threadIdx;
    std::unique_ptr<ISearchManager> manager;

    const OptionsMap&   options;
    ThreadPool&         threads;
    TranspositionTable& tt;

    friend class Stockfish::ThreadPool;
    friend class SearchManager;
};

} // namespace Search
} // namespace Stockfish

#endif // SEARCH_H_INCLUDED
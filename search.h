/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Search Header
*/

#ifndef SEARCH_H_INCLUDED
#define SEARCH_H_INCLUDED

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "history.h"
#include "misc.h"
#include "nnue/nnue_accumulator.h"
#include "position.h"
#include "timeman.h"
#include "types.h"

/*
#include "score.h"
*/

namespace Stockfish {

// Different node types, used as a template parameter
enum NodeType {
    NonPV,
    PV,
    Root
};

class TranspositionTable;
class ThreadPool;
class OptionsMap;

namespace Eval::NNUE {
class Network;
}

namespace Tools {
struct TrainingDataGenerator;
}

namespace Search {

extern bool prune_at_shallow_depth;

// Stack struct keeps track of the information we need to remember from nodes
// shallower and deeper in the tree during the search.
struct Stack {
    Move*                       pv;
    PieceToHistory*             continuationHistory;
    CorrectionHistory<PieceTo>* continuationCorrectionHistory;
    int                         ply;
    Move                        currentMove;
    Move                        excludedMove;
    Value                       staticEval;
    int                         statScore;
    int                         moveCount;
    bool                        inCheck;
    bool                        ttPv;
    bool                        ttHit;
    bool                        followPV;
    int                         cutoffCnt;
    int                         reduction;
};

// RootMove struct is used for moves at the root of the tree.
struct RootMove {

    explicit RootMove(Move m) :
        pv(1, m) {}
        
    /* bool extract_ponder_from_tt(const TranspositionTable& tt, Position& pos); */
    bool operator==(const Move& m) const { return pv[0] == m; }
    
    // Sort in descending order
    bool operator<(const RootMove& m) const {
        return m.score != score ? m.score < score : m.previousScore < previousScore;
    }

    uint64_t          effort           = 0;
    Value             score            = -VALUE_INFINITE;
    Value             previousScore    = -VALUE_INFINITE;
    Value             averageScore     = -VALUE_INFINITE;
    Value             meanSquaredScore = -VALUE_INFINITE * VALUE_INFINITE;
    Value             uciScore         = -VALUE_INFINITE;
    bool              scoreLowerbound  = false;
    bool              scoreUpperbound  = false;
    int               selDepth         = 0;
    std::vector<Move> pv;
};

using RootMoves = std::vector<RootMove>;

// LimitsType struct stores information sent by the caller about the analysis required.
struct LimitsType {

    // Init explicitly due to broken value-initialization of non POD in MSVC
    LimitsType() {
        time[RED] = time[BLUE] = time[YELLOW] = time[GREEN] = 0;
        inc[RED]  = inc[BLUE]  = inc[YELLOW]  = inc[GREEN]  = 0;
        npmsec = movetime = 0;
        movestogo = depth = mate = perft = infinite = 0;
        nodes      = 0;
        ponderMode = silent = false;
    }

    bool use_time_management() const { return time[RED] || time[BLUE] || time[YELLOW] || time[GREEN]; }

    std::vector<std::string> searchmoves;
    TimePoint                time[COLOR_NB], inc[COLOR_NB], npmsec, movetime, startTime;
    int                      movestogo, depth, mate, perft, infinite;
    uint64_t                 nodes;
    bool                     ponderMode, silent;
};

// The UCI stores the uci options, thread pool, and transposition table.
// This struct is used to easily forward data to the Search::Worker class.
struct SharedState {
    SharedState(const OptionsMap&   optionsMap,
                ThreadPool&         threadPool,
                TranspositionTable& transpositionTable,
                SharedHistories&    sh,
                const Eval::NNUE::Network& network) :
        options(optionsMap),
        threads(threadPool),
        tt(transpositionTable),
        sharedHistory(sh),
        nnueNetwork(network) {}

    const OptionsMap&   options;
    ThreadPool&         threads;
    TranspositionTable& tt;
    SharedHistories&    sharedHistory;
    const Eval::NNUE::Network& nnueNetwork;
};

class Worker;

// Null Object Pattern, implement a common interface for the SearchManagers.
class ISearchManager {
   public:
    virtual ~ISearchManager() {}
    virtual void check_time(Search::Worker&) = 0;
};

struct InfoShort {
    int   depth;
    Score score;
};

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

// SearchManager manages the search from the main thread.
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

    SearchManager(const UpdateContext& updateContext) :
        updates(updateContext) {}

    void check_time(Search::Worker& worker) override;

    void pv(Search::Worker&           worker,
            const ThreadPool&         threads,
            const TranspositionTable& tt,
            Depth                     depth);

    TimeManagement       tm;
    double               originalTimeAdjust = -1;
    int                  callsCnt = 0;
    std::atomic_bool     ponder;

    std::array<Value, 4> iterValue;
    double               previousTimeReduction = 0.85;
    Value                bestPreviousScore = VALUE_INFINITE;
    Value                bestPreviousAverageScore = VALUE_INFINITE;
    bool                 stopOnPonderhit = false;

    size_t               id = 0;
    const UpdateContext& updates;
};

class NullSearchManager: public ISearchManager {
   public:
    void check_time(Search::Worker&) override {}
};

// A pair of reader and evaluation value. Returned by Worker::search(), Worker::qsearch().
using ValueAndPV = std::pair<Value, std::vector<Move>>;

// Search::Worker is the class that does the actual search.
class Worker {
   public:
    Worker(SharedState&,
           std::unique_ptr<ISearchManager> sm,
           size_t threadId);

    void clear();
    void start_searching();

    // Fixed depth search used for generating training data
    ValueAndPV qsearch(Position& pos);
    ValueAndPV search(Position& pos, int depth_, size_t multiPV = 1, uint64_t nodesLimit = 0);

    bool is_mainthread() const { return threadIdx == 0; }

    // --- Search Histories ---
    ButterflyHistory mainHistory;
    CapturePieceToHistory           captureHistory;
    ContinuationHistory             continuationHistory[2][2];
    CorrectionHistory<Continuation> continuationCorrectionHistory;
    
    SharedHistories& sharedHistory;
    /*
    LowPlyHistory    lowPlyHistory;
    */
    TTMoveHistory    ttMoveHistory;

   private:
    bool iterative_deepening();
    bool init_for_search(Position& pos, Stack* ss);

    void do_move(Position& pos, const Move move, StateInfo& st, Stack* const ss);
    void do_move(Position& pos, const Move move, StateInfo& st, const bool givesCheck, Stack* const ss);
    
    void do_null_move(Position& pos, StateInfo& st, Stack* const ss);
    void undo_move(Position& pos, const Move move);
    void undo_null_move(Position& pos);

    template<NodeType nodeType>
    Value search(Position& pos, Stack* ss, Value alpha, Value beta, Depth depth, bool cutNode);

    template<NodeType nodeType>
    Value qsearch(Position& pos, Stack* ss, Value alpha, Value beta);

    int reduction(bool i, Depth d, int mn, int delta) const;

    SearchManager* main_manager() const {
        assert(threadIdx == 0);
        return static_cast<SearchManager*>(manager.get());
    }

    TimePoint elapsed() const;
    TimePoint elapsed_time() const;

    Value evaluate(const Position&);

    LimitsType            limits;
    size_t                pvIdx, pvLast;
    std::atomic<uint64_t> nodes, bestMoveChanges;
    int                   selDepth, nmpMinPly;
    uint64_t              maxNodes;

    /* Value optimism[COLOR_NB]; */

    Position          rootPos;
    StateInfo         rootState;
    RootMoves         rootMoves;
    Depth             rootDepth, completedDepth;
    Value             rootDelta;
    std::vector<Move> lastIterationPV;

    size_t                          threadIdx;
    
    // Reductions lookup table initialized at startup
    std::array<int, MAX_MOVES> reductions;  // [depth or moveNumber]

    std::unique_ptr<ISearchManager> manager;

    const OptionsMap&   options;
    ThreadPool&         threads;
    TranspositionTable& tt;
    const Eval::NNUE::Network& nnueNetwork;
    Eval::NNUE::AccumulatorStack nnueAccumulator;

    friend class Stockfish::ThreadPool;
    friend class SearchManager;
    friend struct Tools::TrainingDataGenerator;
};

}  // namespace Search
}  // namespace Stockfish

#endif  // #ifndef SEARCH_H_INCLUDED

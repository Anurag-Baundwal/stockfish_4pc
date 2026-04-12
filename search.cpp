/*
  Stockfish 4PC - Search Dummy/Stub
*/

#include "search.h"
#include "thread.h"
#include "uci.h"
#include "movegen.h"
#include "tt.h"

namespace Stockfish::Search {

void SearchManager::check_time(Search::Worker&) {
    // Stub
}

Worker::Worker(SharedState& sharedState, std::unique_ptr<ISearchManager> sm, size_t threadId)
    : threadIdx(threadId), manager(std::move(sm)), options(sharedState.options), threads(sharedState.threads), tt(sharedState.tt) {
    clear();
}

void Worker::clear() {
    // Stub for history tables / accumulators
}

void Worker::start_searching() {
    // Age out old TT entries
    if (is_mainthread()) {
        tt.new_search(); 
    }

    // Only the main thread is responsible for outputting to UCI
    if (!is_mainthread()) return;

    Move bestMove = Move::none();
    auto moves = MoveList<LEGAL>(rootPos);
    
    // Fallback pseudo-logic: instantly pick the very first legal move
    if (moves.size() > 0) {
        bestMove = *moves.begin(); 
    }

    // Pass the chosen string to the UCI updateContext
    std::string bestmoveStr = UCIEngine::move(bestMove);
    main_manager()->updates.onBestmove(bestmoveStr, "");
}

} // namespace Stockfish::Search
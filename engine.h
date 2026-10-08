/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Engine Header
*/

#ifndef ENGINE_H_INCLUDED
#define ENGINE_H_INCLUDED

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "history.h"
#include "nnue/nnue_network.h"
#include "position.h"
#include "search.h"
#include "thread.h"
#include "tt.h"
#include "types.h"
#include "ucioption.h"

namespace Stockfish {

class Engine {
   public:
    explicit Engine(const std::string& binaryPath = {});

    // Cannot be movable due to components holding backreferences
    Engine(const Engine&)            = delete;
    Engine(Engine&&)                 = delete;
    Engine& operator=(const Engine&) = delete;
    Engine& operator=(Engine&&)      = delete;

    ~Engine() { wait_for_search_finished(); }

    std::uint64_t perft(int depth);

    // Search Execution
    void go(Search::LimitsType& limits);
    void stop();
    void wait_for_search_finished();

    // UCI Update Callbacks
    void set_on_update_no_moves(std::function<void(const Search::InfoShort&)>&& f);
    void set_on_update_full(std::function<void(const Search::InfoFull&)>&& f);
    void set_on_iter(std::function<void(const Search::InfoIteration&)>&& f);
    void set_on_bestmove(std::function<void(std::string_view, std::string_view)>&& f);
    void set_on_verify_network(std::function<void(std::string_view)>&& f);

    // set a new position, moves are in UCI format
    void set_position(const std::string& fen, const std::vector<std::string>& moves);

    // modifiers
    void resize_threads();
    void set_tt_size(size_t mb);
    void set_ponderhit(bool);
    void search_clear();
    std::string load_nnue(const std::string& path);
    void verify_network(bool output = true) const;

    // utility functions
    const Position& position() const { return pos; }
    Position&       position()       { return pos; }

    std::string fen() const { return pos.fen(); }
    int         get_hashfull(int maxAge = 0) const { return tt.hashfull(maxAge); }
    
    void        trace_eval() const;

    const OptionsMap& get_options() const;
    OptionsMap&       get_options();

    std::string available_processors_information_as_string() const;
    std::string thread_allocation_information_as_string() const;
    
    // Provide TT access for the Search implementation
    TranspositionTable& get_tt() { return tt; }

    // Provide thread pool access for the training data generator
    ThreadPool& get_threads() { return threads; }

   private:
    std::string resolve_nnue_path(const std::string& path) const;

    Position           pos;
    StateListPtr       states;
    OptionsMap         options;
    TranspositionTable tt;
    Eval::NNUE::Network nnueNetwork;
    std::string         binaryDirectory;
    ThreadPool         threads;
    SharedHistories    sharedHistory;

    Search::SearchManager::UpdateContext updateContext;
    std::function<void(std::string_view)> onVerifyNetwork = [](std::string_view) {};
};

} // namespace Stockfish

#endif // ENGINE_H_INCLUDED

/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Engine Implementation
*/

#include "engine.h"

#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

#include "evaluate.h"
#include "perft.h"
#include "uci.h"

namespace Stockfish {

constexpr auto StartFEN =
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-"
    "x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/"
    "x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/"
    "x,x,x,8,x,x,x/"
    "bR,bP,10,gP,gR/"
    "bN,bP,10,gP,gN/"
    "bB,bP,10,gP,gB/"
    "bQ,bP,10,gP,gK/"
    "bK,bP,10,gP,gQ/"
    "bB,bP,10,gP,gB/"
    "bN,bP,10,gP,gN/"
    "bR,bP,10,gP,gR/"
    "x,x,x,8,x,x,x/"
    "x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/"
    "x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x";

constexpr int MaxHashMB  = 33554432;
constexpr int MaxThreads = 1024;

namespace {

std::string executable_directory(const std::string& binaryPath) {
    std::error_code ec;
    std::filesystem::path path = binaryPath.empty() ? std::filesystem::current_path(ec)
                                                     : std::filesystem::path(binaryPath);

    if (!binaryPath.empty())
    {
        path = std::filesystem::absolute(path, ec);
        if (!ec)
            path = path.parent_path();
    }

    if (ec || path.empty())
        return ".";
    return path.lexically_normal().string();
}

// All processors but one, which is left for the OS
int default_threads() {
    unsigned int hw = std::thread::hardware_concurrency();
    return hw > 1 ? int(hw - 1) : 1;
}

}  // namespace

Engine::Engine(const std::string& binaryPath) :
    states(new std::deque<StateInfo>(1)),
    binaryDirectory(executable_directory(binaryPath)) {

    pos.set(StartFEN, &states->back());

    // Initialize dummy callbacks to prevent null crashes before UCI maps them
    updateContext.onUpdateNoMoves = [](const Search::InfoShort&){};
    updateContext.onUpdateFull    = [](const Search::InfoFull&){};
    updateContext.onIter          = [](const Search::InfoIteration&){};
    updateContext.onBestmove      = [](std::string_view, std::string_view){};

    // Register Options & Callbacks
    options.add("Threads", Option(default_threads(), 1, MaxThreads, [this](const Option&) {
        resize_threads();
        return thread_allocation_information_as_string();
    }));

    options.add("Hash", Option(256, 1, MaxHashMB, [this](const Option& o) {
        set_tt_size(o);
        return std::nullopt;
    }));

    options.add("Clear Hash", Option([this](const Option&) {
        search_clear();
        return std::string("Transposition table cleared");
    }));

    options.add("Ponder", Option(false));

    options.add("MultiPV", Option(1, 1, MAX_MOVES));

    options.add("Move Overhead", Option(10, 0, 5000));

    options.add("nodestime", Option(0, 0, 10000));

    options.add("EvalFile", Option(EvalFileDefaultName, [this](const Option& o) {
        return load_nnue(std::string(o));
    }));

    // Initialize the ThreadPool with initial option values
    Search::SharedState sharedState(options, threads, tt, sharedHistory, nnueNetwork);
    threads.set(sharedState, updateContext);

    set_tt_size(options["Hash"]);

    std::string error;
    nnueNetwork.load_internal(error);
}

std::uint64_t Engine::perft(int depth) {
    return Benchmark::perft<true>(pos, depth);
}

void Engine::go(Search::LimitsType& limits) {
    verify_network(!limits.silent);
    threads.start_thinking(options, pos, states, limits);
}

void Engine::stop() {
    threads.stop = true;
}

void Engine::wait_for_search_finished() { 
    threads.main_thread()->wait_for_search_finished(); 
}

void Engine::set_position(const std::string& fen, const std::vector<std::string>& moves) {
    // Drop the old state and create a new one
    states = StateListPtr(new std::deque<StateInfo>(1));

    pos.set(fen, &states->back());

    for (const auto& moveStr : moves) {
        Move m = UCIEngine::to_move(pos, moveStr);

        if (m == Move::none()) {
            std::cout << "info string Illegal move ignored: '"
                      << moveStr << "'\n";
            break;
        }

        states->emplace_back();
        pos.do_move(m, states->back());
    }
}

// modifiers

std::string Engine::resolve_nnue_path(const std::string& path) const {
    const std::filesystem::path requested(path);
    if (requested.is_absolute())
        return requested.lexically_normal().string();

    std::error_code ec;
    if (std::filesystem::exists(requested, ec) && !ec)
        return requested.lexically_normal().string();

    return (std::filesystem::path(binaryDirectory) / requested).lexically_normal().string();
}

void Engine::resize_threads() {
    threads.wait_for_search_finished();
    Search::SharedState sharedState(options, threads, tt, sharedHistory, nnueNetwork);
    threads.set(sharedState, updateContext);
    
    // Re-clear TT with new thread count to optimize parallel memory alignment
    set_tt_size(options["Hash"]); 
}

void Engine::set_tt_size(size_t mb) {
    wait_for_search_finished();
    tt.resize(mb, threads); // Parallel Memory Clearing
}

void Engine::set_ponderhit(bool b) { threads.main_manager()->ponder = b; }

void Engine::search_clear() {
    wait_for_search_finished();
    tt.clear(threads);
    threads.clear();
}

std::string Engine::load_nnue(const std::string& path) {
    wait_for_search_finished();

    const bool        useDefault = path.empty() || path == EvalFileDefaultName;
    const std::string source = useDefault ? EvalFileDefaultName : resolve_nnue_path(path);
    std::string error;
    if (!(useDefault ? nnueNetwork.load_internal(error) : nnueNetwork.load(source, error)))
    {
        // Network::load() is transactional, but a failed requested EvalFile
        // must never leave search silently using an older network.
        search_clear();
        return "NNUE load failed: " + error;
    }

    search_clear();

    std::ostringstream message;
    message << "Loaded NNUE " << source << " (payload 0x" << std::hex
            << nnueNetwork.checksum() << std::dec << ')';
    return message.str();
}

void Engine::verify_network(bool output) const {
    const std::string path = options.count("EvalFile") ? std::string(options["EvalFile"]) : "";
    const bool useDefault = path.empty() || path == EvalFileDefaultName;
    const std::string source = useDefault ? EvalFileDefaultName : resolve_nnue_path(path);
    const std::string displayName = useDefault ? EvalFileDefaultName : path;

    if (!nnueNetwork.loaded() || nnueNetwork.metadata().sourceFile != source)
    {
        onVerifyNetwork("Network evaluation parameters compatible with the engine must be available.\n"
                        "The network file " + displayName + " was not loaded successfully.\n"
                        "The engine will be terminated now.");
        std::exit(EXIT_FAILURE);
    }

    if (output)
    {
        std::ostringstream message;
        message << "NNUE evaluation using " << displayName << " ("
                << Eval::NNUE::NetworkPayloadSize / (1024 * 1024) << "MiB, ("
                << Eval::NNUE::InputDimensions << ", " << Eval::NNUE::TransformedDimensions << ", "
                << Eval::NNUE::L1TrunkDimensions << ", " << Eval::NNUE::L2Dimensions << ", 1))";
        onVerifyNetwork(message.str());
    }
}

// Callbacks

void Engine::set_on_update_no_moves(std::function<void(const Search::InfoShort&)>&& f) { 
    updateContext.onUpdateNoMoves = std::move(f); 
}
void Engine::set_on_update_full(std::function<void(const Search::InfoFull&)>&& f) { 
    updateContext.onUpdateFull = std::move(f); 
}
void Engine::set_on_iter(std::function<void(const Search::InfoIteration&)>&& f) { 
    updateContext.onIter = std::move(f); 
}
void Engine::set_on_bestmove(std::function<void(std::string_view, std::string_view)>&& f) { 
    updateContext.onBestmove = std::move(f); 
}
void Engine::set_on_verify_network(std::function<void(std::string_view)>&& f) {
    onVerifyNetwork = std::move(f);
}

// utility functions

void Engine::trace_eval() const {
    StateListPtr trace_states(new std::deque<StateInfo>(1));
    Position     p;
    p.set(pos.fen(), &trace_states->back());
    
    verify_network();

    const Value nnueValue   = nnueNetwork.evaluate_full(p);
    const Value searchValue = nnueValue * Eval::NetworkScale / 1000;
    std::ostringstream trace;
    trace << "\nNNUE evaluation\n"
          << "Network: " << nnueNetwork.metadata().sourceFile << '\n'
          << "Payload: 0x" << std::hex << nnueNetwork.checksum() << std::dec << '\n'
          << "Raw Value: " << nnueValue << '\n'
          << "Search Value: " << searchValue << '\n'
          << "UCI centipawns: " << searchValue * 100 / Eval::NormalizeToPawnValue << '\n';
    sync_cout << trace.str() << sync_endl;
}

const OptionsMap& Engine::get_options() const { return options; }
OptionsMap&       Engine::get_options()       { return options; }

std::string Engine::available_processors_information_as_string() const {
    unsigned int hw = std::thread::hardware_concurrency();
    std::string availProcs = (hw == 0) ? "unknown" : (hw == 1 ? "0" : "0-" + std::to_string(hw - 1));
    return "Available processors: " + availProcs;
}

std::string Engine::thread_allocation_information_as_string() const {
    size_t threadsSize = threads.num_threads();
    return "Using " + std::to_string(threadsSize) + (threadsSize == 1 ? " thread" : " threads");
}

} // namespace Stockfish

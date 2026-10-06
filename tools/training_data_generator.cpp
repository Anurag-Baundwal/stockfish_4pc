/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Training Data Generator Implementation with Guided Multi-PV Openings
*/

#include "training_data_generator.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

#include "../engine.h"
#include "../misc.h"
#include "../movegen.h"
#include "../position.h"
#include "../search.h"
#include "../types.h"
#include "../uci.h"
#include "nnue_data_bin_4pc.h"
#include "opening_book.h"

namespace Stockfish::Tools {

namespace {

constexpr uint64_t REPORT_DOT_EVERY   = 5000;
constexpr uint64_t REPORT_STATS_EVERY = 200000;

struct Candidate {
    Move   move;
    int    score; // Centipawns
    size_t multiPV;
};

struct GeneratorParams {
    // Self-play search limits per ply
    int      depth = 6;
    uint64_t nodes = 0; // 0 = depth-only

    // Guided Multi-PV opening parameters (from match.py)
    int                 opening_plies     = 8;    // 8 plies = 2 full 4PC rounds
    uint64_t            opening_nodes     = 5000; // Shallow nodes for candidate evaluation
    int                 opening_max_score = 250;  // Reject candidate moves > 250 cp
    std::vector<double> opening_weights   = {60.0, 30.0, 10.0}; // Top 3 PV selection probabilities
    int                 opening_attempts  = 100;

    // Recording thresholds
    int write_min_ply = 8;   // Don't record guided opening plies
    int write_max_ply = 400; // Maximum game length before draw adjudication
    int eval_limit    = 3000; // Adjudicate game if |eval| exceeds this threshold

    uint64_t    target_count = 1000000;
    std::string book_path;
    std::string output_file = "training_data.bin";
    uint64_t    seed        = 1;
};

// Weighted random move selection
Move select_weighted(const std::vector<Move>&   candidates,
                     const std::vector<double>& weights,
                     PRNG&                      prng) {
    assert(!candidates.empty() && candidates.size() == weights.size());
    if (candidates.size() == 1)
        return candidates[0];

    double totalWeight = std::accumulate(weights.begin(), weights.end(), 0.0);
    double pick = (double(prng.rand<uint64_t>()) / double(std::numeric_limits<uint64_t>::max())) * totalWeight;

    double cumulative = 0.0;
    for (size_t i = 0; i < candidates.size(); ++i)
    {
        cumulative += weights[i];
        if (pick <= cumulative)
            return candidates[i];
    }
    return candidates.back();
}

void set_engine_option(Engine& engine, const std::string& name, const std::string& value) {
    std::istringstream ss("name " + name + " value " + value);
    engine.get_options().setoption(ss);
}

} // namespace

class TrainingDataGenerator {
   public:
    TrainingDataGenerator(Engine& eng, const GeneratorParams& p) :
        engine(eng),
        params(p),
        prng(p.seed),
        writer(p.output_file) {
        if (!params.book_path.empty())
        {
            openingBook = open_opening_book(params.book_path, prng);
            if (!openingBook)
                std::cerr << "WARNING: Could not open opening book '" << params.book_path
                          << "'. Falling back to standard StartFEN.\n";
        }
    }

    void run() {
        std::cout << "\nStarting 4PC Training Data Generation:\n"
                  << "  - Output file         : " << params.output_file << "\n"
                  << "  - Target positions    : " << params.target_count << "\n"
                  << "  - Search depth        : " << params.depth << "\n"
                  << "  - Search nodes        : " << params.nodes << "\n"
                  << "  - Opening plies       : " << params.opening_plies << "\n"
                  << "  - Opening nodes       : " << params.opening_nodes << "\n"
                  << "  - Opening max score   : " << params.opening_max_score << " cp\n"
                  << "  - Opening weights     : ";
        for (double w : params.opening_weights)
            std::cout << w << " ";
        std::cout << "\n  - Write min ply       : " << params.write_min_ply << "\n"
                  << "  - Write max ply       : " << params.write_max_ply << "\n"
                  << "  - Eval limit          : " << params.eval_limit << "\n\n";

        lastStatsTime = now();
        initialStatsTime = lastStatsTime;

        std::vector<StateInfo> states(params.write_max_ply + MAX_PLY + 1);
        uint64_t gameId = 0;

        while (writer.total_written() < params.target_count)
        {
            play_game(states, ++gameId);
        }

        writer.close();
        report_final();
    }

   private:
    Engine&                      engine;
    GeneratorParams              params;
    PRNG                         prng;
    BinWriter4PC                 writer;
    std::unique_ptr<OpeningBook> openingBook;

    TimePoint lastStatsTime;
    TimePoint initialStatsTime;
    uint64_t  lastReportCount = 0;

    // Runs a shallow Multi-PV search on the given position
    std::vector<Candidate> search_multipv(const Position& pos, size_t pvCount, uint64_t nodeLimit) {
        std::vector<Candidate> candidates;
        Move bestMoveFound = Move::none();

        // Configure engine MultiPV
        set_engine_option(engine, "MultiPV", std::to_string(pvCount));

        engine.set_on_update_full([&](const Search::InfoFull& info) {
            if (info.multiPV > 0 && !info.pv.empty())
            {
                std::istringstream pvStream{std::string(info.pv)};
                std::string firstMoveStr;
                if (pvStream >> firstMoveStr)
                {
                    Move m = UCIEngine::to_move(pos, firstMoveStr);
                    if (m != Move::none())
                    {
                        // Update or append candidate for this multiPV slot
                        auto it = std::find_if(candidates.begin(), candidates.end(),
                                               [&](const Candidate& c) { return c.multiPV == info.multiPV; });
                        int scoreCp = mg_value(info.score);
                        if (it != candidates.end())
                        {
                            it->move  = m;
                            it->score = scoreCp;
                        }
                        else
                        {
                            candidates.push_back({m, scoreCp, info.multiPV});
                        }
                    }
                }
            }
        });

        engine.set_on_bestmove([&](std::string_view bestmove, std::string_view) {
            bestMoveFound = UCIEngine::to_move(pos, std::string(bestmove));
        });

        // Search execution
        Search::LimitsType limits;
        limits.nodes     = nodeLimit;
        limits.startTime = now();
        limits.silent    = true;

        engine.set_position(pos.fen(), {});
        engine.go(limits);
        engine.wait_for_search_finished();

        // Sort candidates by MultiPV index (1, 2, 3...)
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return a.multiPV < b.multiPV; });

        // Ensure at least the best move is available if callbacks were sparse
        if (candidates.empty() && bestMoveFound != Move::none())
            candidates.push_back({bestMoveFound, 0, 1});

        return candidates;
    }

    // Runs a single-PV search to evaluate a self-play position
    std::pair<Move, int> search_position(const Position& pos) {
        Move bestMove = Move::none();
        int  evalCp   = 0;

        set_engine_option(engine, "MultiPV", "1");

        engine.set_on_update_full([&](const Search::InfoFull& info) {
            evalCp = mg_value(info.score);
        });

        engine.set_on_bestmove([&](std::string_view bestmove, std::string_view) {
            bestMove = UCIEngine::to_move(pos, std::string(bestmove));
        });

        Search::LimitsType limits;
        limits.depth     = params.depth;
        limits.nodes     = params.nodes;
        limits.startTime = now();
        limits.silent    = true;

        engine.set_position(pos.fen(), {});
        engine.go(limits);
        engine.wait_for_search_finished();

        return {bestMove, evalCp};
    }

    // Generates a balanced opening using match.py's guided Multi-PV algorithm
    bool generate_guided_opening(Position& pos, std::vector<StateInfo>& states) {
        if (params.opening_plies <= 0)
        {
            std::string startFen = openingBook ? openingBook->next_fen() : StartFEN;
            pos.set(startFen, &states[0]);
            return true;
        }

        for (int attempt = 0; attempt < params.opening_attempts; ++attempt)
        {
            std::string rootFen = openingBook ? openingBook->next_fen() : StartFEN;
            pos.set(rootFen, &states[0]);

            bool rejected = false;

            for (int ply = 0; ply < params.opening_plies; ++ply)
            {
                Value dummy;
                if (pos.is_immediate_game_end(dummy))
                {
                    rejected = true;
                    break;
                }

                auto ranked = search_multipv(pos, params.opening_weights.size(), params.opening_nodes);
                if (ranked.empty())
                {
                    rejected = true;
                    break;
                }

                // If best move (PV 1) already exceeds max score, this line is unbalanced
                if (params.opening_max_score > 0 && std::abs(ranked[0].score) > params.opening_max_score)
                {
                    rejected = true;
                    break;
                }

                // Filter candidates within max score
                std::vector<Move>   candidates;
                std::vector<double> weights;

                for (size_t r = 0; r < ranked.size() && r < params.opening_weights.size(); ++r)
                {
                    if (params.opening_max_score > 0 && std::abs(ranked[r].score) > params.opening_max_score)
                        continue;

                    candidates.push_back(ranked[r].move);
                    weights.push_back(params.opening_weights[r]);
                }

                // Fallback to PV 1 if all sub-PVs were filtered out
                if (candidates.empty())
                {
                    if (ranked[0].move.is_ok())
                    {
                        candidates.push_back(ranked[0].move);
                        weights.push_back(1.0);
                    }
                    else
                    {
                        rejected = true;
                        break;
                    }
                }

                Move chosen = select_weighted(candidates, weights, prng);
                if (!chosen.is_ok())
                {
                    rejected = true;
                    break;
                }

                pos.do_move(chosen, states[ply + 1]);
            }

            // Final balance check after full opening plies reached
            if (!rejected && params.opening_max_score > 0)
            {
                auto finalCheck = search_multipv(pos, 1, params.opening_nodes);
                if (finalCheck.empty() || std::abs(finalCheck[0].score) > params.opening_max_score)
                    rejected = true;
            }

            if (!rejected)
                return true;
        }

        std::cerr << "WARNING: Opening attempts exceeded. Falling back to startpos.\n";
        pos.set(StartFEN, &states[0]);
        return true;
    }

    // Plays one full self-play game to completion and commits recorded positions
    void play_game(std::vector<StateInfo>& states, uint64_t gameId) {
        Position pos;
        if (!generate_guided_opening(pos, states))
            return;

        std::vector<BinRecord> gameRecords;
        gameRecords.reserve(params.write_max_ply);

        Team winningTeam = TEAM_NB; // TEAM_NB represents a draw
        bool gameEnded   = false;

        for (int ply = params.opening_plies; ply < params.write_max_ply; ++ply)
        {
            // 1. Immediate termination check (King capture in 4PC)
            Value termValue;
            if (pos.is_immediate_game_end(termValue))
            {
                // The team that just moved captured a King and won
                Color prevSide = pos.side_to_move();
                --prevSide; // Previous player
                winningTeam = team_of(prevSide);
                gameEnded   = true;
                break;
            }

            // 2. Draw conditions
            if (pos.is_draw(ply) || pos.rule50_count() >= 100)
            {
                winningTeam = TEAM_NB;
                gameEnded   = true;
                break;
            }

            // 3. Evaluate position and retrieve best move
            auto [bestMove, evalCp] = search_position(pos);

            // If no legal moves available
            if (!bestMove.is_ok())
            {
                if (pos.checkers())
                {
                    // Checkmate: Opposing team wins
                    winningTeam = ~team_of(pos.side_to_move());
                }
                else
                {
                    // Stalemate: Draw
                    winningTeam = TEAM_NB;
                }
                gameEnded = true;
                break;
            }

            // 4. Record position if past write_min_ply
            if (ply >= params.write_min_ply)
            {
                BinRecord rec{};
                pack_position_record(pos, bestMove, evalCp, gameId, rec);
                gameRecords.push_back(rec);
            }

            // 5. Adjudication by score limit
            if (std::abs(evalCp) >= params.eval_limit)
            {
                winningTeam = (evalCp > 0) ? team_of(pos.side_to_move()) : ~team_of(pos.side_to_move());
                gameEnded   = true;
                break;
            }

            // 6. Execute move
            pos.do_move(bestMove, states[ply + 1]);
        }

        // If game hit max plies without a decision, adjudicate as a draw
        if (!gameEnded)
            winningTeam = TEAM_NB;

        // Backpropagate team outcomes to all positions recorded in this game
        for (auto& rec : gameRecords)
        {
            Color side = Color(rec.side);
            if (winningTeam == TEAM_NB)
                rec.result = 0; // Draw
            else if (team_of(side) == winningTeam)
                rec.result = 1; // Win
            else
                rec.result = -1; // Loss
        }

        // Commit records to disk
        if (!gameRecords.empty())
        {
            uint64_t beforeCount = writer.total_written();
            writer.write_records(gameRecords);
            uint64_t afterCount  = writer.total_written();

            maybe_report(beforeCount, afterCount);
        }
    }

    void maybe_report(uint64_t before, uint64_t after) {
        if ((before / REPORT_DOT_EVERY) != (after / REPORT_DOT_EVERY))
        {
            std::cout << "." << std::flush;
        }

        if ((before / REPORT_STATS_EVERY) != (after / REPORT_STATS_EVERY))
        {
            TimePoint nowTime = now();
            TimePoint elapsed = nowTime - lastStatsTime + 1;
            uint64_t  delta   = after - lastReportCount;

            std::cout << "\n[" << after << " / " << params.target_count << " positions] "
                      << (delta * 1000 / elapsed) << " pos/s" << std::endl;

            lastStatsTime   = nowTime;
            lastReportCount = after;
        }
    }

    void report_final() {
        TimePoint totalTime = now() - initialStatsTime + 1;
        uint64_t  totalPos  = writer.total_written();

        std::cout << "\n\nDatagen Finished Successfully:\n"
                  << "  - Total positions : " << totalPos << "\n"
                  << "  - Total time      : " << (totalTime / 1000.0) << " s\n"
                  << "  - Average speed   : " << (totalPos * 1000 / totalTime) << " pos/s\n\n";
    }
};

void generate_training_data(Engine& engine, std::istringstream& is) {
    GeneratorParams params;
    std::string token;

    while (is >> token)
    {
        if (token == "depth")
            is >> params.depth;
        else if (token == "nodes")
            is >> params.nodes;
        else if (token == "count")
            is >> params.target_count;
        else if (token == "book")
            is >> params.book_path;
        else if (token == "output_file_name" || token == "output_file")
            is >> params.output_file;
        else if (token == "opening_plies")
            is >> params.opening_plies;
        else if (token == "opening_nodes")
            is >> params.opening_nodes;
        else if (token == "opening_max_score")
            is >> params.opening_max_score;
        else if (token == "opening_attempts")
            is >> params.opening_attempts;
        else if (token == "write_min_ply")
            is >> params.write_min_ply;
        else if (token == "write_max_ply")
            is >> params.write_max_ply;
        else if (token == "eval_limit")
            is >> params.eval_limit;
        else if (token == "seed")
            is >> params.seed;
    }

    TrainingDataGenerator generator(engine, params);
    generator.run();
}

} // namespace Stockfish::Tools

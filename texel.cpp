/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Texel Tuning Implementation
*/

#include "texel.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>
#include <cmath>
#include <algorithm>
#include <random>
#include <iomanip>

#include "position.h"
#include "evaluate.h"
#include "movegen.h"
#include "psqt.h"

namespace Stockfish {

const std::string START_FEN = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','','','')}--3,yR,yN,yB,yK,yQ,yB,yN,yR,3/3,yP,yP,yP,yP,yP,yP,yP,yP,3/14/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bK,bP,10,gP,gQ/bQ,bP,10,gP,gK/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/14/3,rP,rP,rP,rP,rP,rP,rP,rP,3/3,rR,rN,rB,rQ,rK,rB,rN,rR,3";

struct TrainingPosition {
    std::string fen;
    double target; // 1.0 (Win), 0.5 (Draw), 0.0 (Loss)
};

// Sigmoid function to map evaluation to expected score [0, 1]
inline double sigmoid(double eval, double K) {
    return 1.0 / (1.0 + std::pow(10.0, -eval / K));
}

// -------------------------------------------------------------------------
// Dataset Extraction
// -------------------------------------------------------------------------

void extract_dataset(const std::string& jsonl_file, const std::string& output_file) {
    std::ifstream infile(jsonl_file);
    std::ofstream outfile(output_file);

    if (!infile.is_open() || !outfile.is_open()) {
        std::cerr << "Error: Could not open files for dataset extraction." << std::endl;
        return;
    }

    std::string line;
    int positions_saved = 0, timeouts = 0;

    std::mt19937 rgen(42);
    std::uniform_real_distribution<double> dist(0.0, 1.0);

    std::cout << "Extracting FENs from " << jsonl_file << "..." << std::endl;

    while (std::getline(infile, line)) {
        if (line.empty()) continue;

        // Skip games that ended in timeouts or errors
        if (line.find("timeout") != std::string::npos || 
            line.find("time_loss") != std::string::npos || 
            line.find("runner_error") != std::string::npos) {
            timeouts++;
            continue;
        }

        // 1. Determine the game result
        std::string result;
        if (line.find("\"result\":\"ry_win\"") != std::string::npos) result = "ry_win";
        else if (line.find("\"result\":\"bg_win\"") != std::string::npos) result = "bg_win";
        else if (line.find("\"result\":\"draw\"") != std::string::npos) result = "draw";
        if (result.empty()) continue;

        // 2. Parse initial FEN
        std::string fen = START_FEN;
        size_t fen_pos = line.find("\"fen\":\"");
        if (fen_pos != std::string::npos) {
            size_t fen_end = line.find("\"", fen_pos + 7);
            fen = line.substr(fen_pos + 7, fen_end - fen_pos - 7);
        }

        // 3. Extract moves list
        std::vector<std::string> moves;
        size_t moves_pos = line.find("\"moves\":[");
        if (moves_pos != std::string::npos) {
            size_t moves_end = line.find("]", moves_pos);
            std::string moves_str = line.substr(moves_pos + 9, moves_end - moves_pos - 9);
            std::stringstream ss(moves_str);
            std::string token;
            while (std::getline(ss, token, ',')) {
                token.erase(std::remove(token.begin(), token.end(), '\"'), token.end());
                token.erase(std::remove(token.begin(), token.end(), ' '), token.end());
                if (!token.empty()) moves.push_back(token);
            }
        }

        // 4. Replay game
        StateListPtr states(new std::deque<StateInfo>());
        states->emplace_back();
        Position pos;
        pos.set(fen, &states->back());

        int ply = 0;
        for (const auto& move_str : moves) {
            Move move = Move::none();
            for (const auto& m : MoveList<LEGAL>(pos)) {
                std::stringstream ss;
                ss << m;
                if (ss.str() == move_str) {
                    move = m;
                    break;
                }
            }

            if (move == Move::none()) break;

            // VERY IMPORTANT: Check if it's a capture BEFORE making the move
            bool is_capture = pos.capture(move);

            states->emplace_back();
            pos.do_move(move, states->back());
            ply++;

            // Save quiet, mid-to-late positions
            if (ply >= 16 && !pos.checkers() && !is_capture) {
                // Keep only ~25% of positions to prevent dataset auto-correlation
                if (dist(rgen) < 0.25) {
                    Color stm = pos.side_to_move();
                    Team stm_team = team_of(stm);

                    double target = 0.5;
                    if (result == "ry_win") target = (stm_team == TEAM_RED_YELLOW) ? 1.0 : 0.0;
                    else if (result == "bg_win") target = (stm_team == TEAM_BLUE_GREEN) ? 1.0 : 0.0;

                    outfile << pos.fen() << "|" << target << "\n";
                    positions_saved++;
                }
            }
        }
    }

    std::cout << "Skipped " << timeouts << " invalid/timeout games.\n";
    std::cout << "Done! Extracted " << positions_saved << " decorrelated quiet FENs." << std::endl;
}

// -------------------------------------------------------------------------
// Sparse Lazy AdamW Optimizer
// -------------------------------------------------------------------------

struct AdamState { 
    double m_mg = 0.0, v_mg = 0.0, m_eg = 0.0, v_eg = 0.0;
    double w_mg = 0.0, w_eg = 0.0; // Floating-point shadow weights
    int t = 0; // Local step counter prevents ghost gradients on rare squares
};

void print_psqt_tables() {
    std::cout << "\n// === Paste these tuned tables into psqt.cpp ===\n\n";

    auto print_table = [](const std::string& name, Score table[14][7]) {
        std::cout << "Score " << name << "[14][7] = {\n";
        for (int r = 0; r < 14; ++r) {
            std::cout << "  { ";
            for (int f = 0; f < 7; ++f) {
                std::cout << "S(" << std::setw(4) << mg_value(table[r][f]) << "," << std::setw(4) << eg_value(table[r][f]) << ")";
                if (f < 6) std::cout << ", ";
            }
            std::cout << " }" << (r < 13 ? "," : "") << "\n";
        }
        std::cout << "};\n\n";
    };

    print_table("KnightBonus", PSQT::KnightBonus);
    print_table("BishopBonus", PSQT::BishopBonus);
    print_table("RookBonus", PSQT::RookBonus);
    print_table("QueenBonus", PSQT::QueenBonus);
    print_table("KingBonus", PSQT::KingBonus);

    std::cout << "Score PawnBonus[14][14] = {\n";
    for (int r = 0; r < 14; ++r) {
        std::cout << "  { ";
        for (int f = 0; f < 14; ++f) {
            std::cout << "S(" << std::setw(4) << mg_value(PSQT::PawnBonus[r][f]) << "," << std::setw(4) << eg_value(PSQT::PawnBonus[r][f]) << ")";
            if (f < 13) std::cout << ", ";
        }
        std::cout << " }" << (r < 13 ? "," : "") << "\n";
    }
    std::cout << "};\n\n";
}

void texel_tune(const std::string& dataset_file, int epochs, double lr, double K) {
    std::cout << "Loading dataset..." << std::endl;
    std::ifstream file(dataset_file);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open dataset file: " << dataset_file << std::endl;
        return;
    }

    std::vector<TrainingPosition> dataset;
    std::string line;
    while (std::getline(file, line)) {
        size_t pipe_pos = line.find('|');
        if (pipe_pos != std::string::npos) {
            std::string fen = line.substr(0, pipe_pos);
            double target = std::stod(line.substr(pipe_pos + 1));
            dataset.push_back({fen, target});
        }
    }

    if (dataset.empty()) return;
    std::cout << "Loaded " << dataset.size() << " positions. Starting Adam optimization..." << std::endl;

    // Adam hyper-parameters
    const double beta1 = 0.9, beta2 = 0.999, epsilon = 1e-8;
    const double weight_decay = 0.001; // AdamW L2 penalty

    AdamState adam_Knight[14][7] = {}, adam_Bishop[14][7] = {}, adam_Rook[14][7] = {}, adam_Queen[14][7] = {}, adam_King[14][7] = {};
    AdamState adam_Pawn[14][14] = {};

    // Initialize shadow weights from the current integer PSQTs
    for (int d = 0; d < 14; ++d) {
        for (int f = 0; f < 7; ++f) {
            adam_Knight[d][f].w_mg = mg_value(PSQT::KnightBonus[d][f]); adam_Knight[d][f].w_eg = eg_value(PSQT::KnightBonus[d][f]);
            adam_Bishop[d][f].w_mg = mg_value(PSQT::BishopBonus[d][f]); adam_Bishop[d][f].w_eg = eg_value(PSQT::BishopBonus[d][f]);
            adam_Rook[d][f].w_mg   = mg_value(PSQT::RookBonus[d][f]);   adam_Rook[d][f].w_eg   = eg_value(PSQT::RookBonus[d][f]);
            adam_Queen[d][f].w_mg  = mg_value(PSQT::QueenBonus[d][f]);  adam_Queen[d][f].w_eg  = eg_value(PSQT::QueenBonus[d][f]);
            adam_King[d][f].w_mg   = mg_value(PSQT::KingBonus[d][f]);   adam_King[d][f].w_eg   = eg_value(PSQT::KingBonus[d][f]);
        }
        for (int f = 0; f < 14; ++f) {
            adam_Pawn[d][f].w_mg = mg_value(PSQT::PawnBonus[d][f]); adam_Pawn[d][f].w_eg = eg_value(PSQT::PawnBonus[d][f]);
        }
    }

    int batch_size = 16384;
    Position pos;
    StateInfo si;

    // Game Phase Constants from evaluate.cpp
    constexpr int MidgameLimit = 24966;
    constexpr int EndgameLimit =  1693;

    std::mt19937 rgen(42);

    for (int epoch = 1; epoch <= epochs; ++epoch) {
        std::shuffle(dataset.begin(), dataset.end(), rgen);
        double total_loss = 0.0;

        for (size_t i = 0; i < dataset.size(); i += batch_size) {
            size_t batch_end = std::min(i + batch_size, dataset.size());
            size_t current_batch_size = batch_end - i;

            // Gradient accumulators
            AdamState grad_Knight[14][7] = {}, grad_Bishop[14][7] = {}, grad_Rook[14][7] = {}, grad_Queen[14][7] = {}, grad_King[14][7] = {};
            AdamState grad_Pawn[14][14] = {};

            for (size_t j = i; j < batch_end; ++j) {
                pos.set(dataset[j].fen, &si);
                
                // Static Evaluation & Sigmoid Loss
                double eval_cp = static_cast<double>(Eval::evaluate(pos));
                double pred = sigmoid(eval_cp, K);
                double err = dataset[j].target - pred;
                total_loss += err * err;

                // Chain rule: dL/dEval
                double dL_deval = -2.0 * err * (std::log(10.0) / K) * pred * (1.0 - pred);

                // Compute exact game phase weights
                int nonPawnMat = pos.non_pawn_material();
                int phase = (nonPawnMat >= MidgameLimit) ? 128 :
                            (nonPawnMat <= EndgameLimit) ? 0 :
                            ((nonPawnMat - EndgameLimit) * 128) / std::max(1, MidgameLimit - EndgameLimit);

                double w_mg = phase / 128.0;
                double w_eg = (128.0 - phase) / 128.0;

                Team usTeam = team_of(pos.side_to_move());

                // Exact Analytical Gradients based on Board Occupancy
                for (int s = 0; s < SQUARE_NB; ++s) {
                    Square sq = Square(s);
                    if (!is_ok(sq)) continue;
                    
                    Piece pc = pos.piece_on(sq);
                    if (pc == NO_PIECE) continue;

                    Color c = color_of(pc);
                    PieceType pt = type_of(pc);

                    // Perspective check
                    double sign = (team_of(c) == usTeam) ? 1.0 : -1.0;
                    double grad_mg = dL_deval * sign * w_mg;
                    double grad_eg = dL_deval * sign * w_eg;

                    int depth = std::clamp(int(relative_rank(c, sq)), 0, 13);
                    int file  = std::clamp(int(relative_file(c, sq)), 0, 13);
                    int mirroredFile = std::min(file, 13 - file);

                    if (pt == PAWN)   { grad_Pawn[depth][file].m_mg += grad_mg; grad_Pawn[depth][file].m_eg += grad_eg; }
                    if (pt == KNIGHT) { grad_Knight[depth][mirroredFile].m_mg += grad_mg; grad_Knight[depth][mirroredFile].m_eg += grad_eg; }
                    if (pt == BISHOP) { grad_Bishop[depth][mirroredFile].m_mg += grad_mg; grad_Bishop[depth][mirroredFile].m_eg += grad_eg; }
                    if (pt == ROOK)   { grad_Rook[depth][mirroredFile].m_mg += grad_mg; grad_Rook[depth][mirroredFile].m_eg += grad_eg; }
                    if (pt == QUEEN)  { grad_Queen[depth][mirroredFile].m_mg += grad_mg; grad_Queen[depth][mirroredFile].m_eg += grad_eg; }
                    if (pt == KING)   { grad_King[depth][mirroredFile].m_mg += grad_mg; grad_King[depth][mirroredFile].m_eg += grad_eg; }
                }
            }

            // Lazy Sparse AdamW with continuous shadow weights
            #define APPLY_ADAM(TABLE, GRAD, ADAM, D, F) { \
                double g_mg = GRAD[D][F].m_mg / current_batch_size; \
                double g_eg = GRAD[D][F].m_eg / current_batch_size; \
                if (g_mg != 0.0 || g_eg != 0.0) { \
                    ADAM[D][F].t++; \
                    int t_local = ADAM[D][F].t; \
                    ADAM[D][F].m_mg = beta1 * ADAM[D][F].m_mg + (1.0 - beta1) * g_mg; \
                    ADAM[D][F].v_mg = beta2 * ADAM[D][F].v_mg + (1.0 - beta2) * (g_mg * g_mg); \
                    ADAM[D][F].m_eg = beta1 * ADAM[D][F].m_eg + (1.0 - beta1) * g_eg; \
                    ADAM[D][F].v_eg = beta2 * ADAM[D][F].v_eg + (1.0 - beta2) * (g_eg * g_eg); \
                    double m_hat_mg = ADAM[D][F].m_mg / (1.0 - std::pow(beta1, t_local)); \
                    double v_hat_mg = ADAM[D][F].v_mg / (1.0 - std::pow(beta2, t_local)); \
                    double m_hat_eg = ADAM[D][F].m_eg / (1.0 - std::pow(beta1, t_local)); \
                    double v_hat_eg = ADAM[D][F].v_eg / (1.0 - std::pow(beta2, t_local)); \
                    \
                    /* Update floating-point shadow weights */ \
                    ADAM[D][F].w_mg -= lr * (m_hat_mg / (std::sqrt(v_hat_mg) + epsilon)) + lr * weight_decay * ADAM[D][F].w_mg; \
                    ADAM[D][F].w_eg -= lr * (m_hat_eg / (std::sqrt(v_hat_eg) + epsilon)) + lr * weight_decay * ADAM[D][F].w_eg; \
                    \
                    /* Round and clamp into Stockfish Score table */ \
                    int mg = std::clamp(static_cast<int>(std::round(ADAM[D][F].w_mg)), -500, 500); \
                    int eg = std::clamp(static_cast<int>(std::round(ADAM[D][F].w_eg)), -500, 500); \
                    TABLE[D][F] = make_score(mg, eg); \
                } \
            }

            for (int d = 0; d < 14; ++d) {
                for (int f = 0; f < 7; ++f) {
                    APPLY_ADAM(PSQT::KnightBonus, grad_Knight, adam_Knight, d, f);
                    APPLY_ADAM(PSQT::BishopBonus, grad_Bishop, adam_Bishop, d, f);
                    APPLY_ADAM(PSQT::RookBonus, grad_Rook, adam_Rook, d, f);
                    APPLY_ADAM(PSQT::QueenBonus, grad_Queen, adam_Queen, d, f);
                    APPLY_ADAM(PSQT::KingBonus, grad_King, adam_King, d, f);
                }
                for (int f = 0; f < 14; ++f) {
                    APPLY_ADAM(PSQT::PawnBonus, grad_Pawn, adam_Pawn, d, f);
                }
            }

            // Sync arrays to Stockfish Evaluation Core
            PSQT::init(); 
        }

        std::cout << "Epoch [" << epoch << "/" << epochs << "] Loss: " << (total_loss / dataset.size()) << std::endl;
    }

    print_psqt_tables();
}

} // namespace Stockfish
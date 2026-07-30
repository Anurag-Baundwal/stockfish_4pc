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

struct BatchData {
    Position pos;
    StateInfo si;
    double target;
};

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

        // Skip timeouts and errors
        if (line.find("timeout") != std::string::npos || 
            line.find("time_loss") != std::string::npos || 
            line.find("runner_error") != std::string::npos) {
            timeouts++;
            continue;
        }

        std::string result;
        if (line.find("\"result\":\"ry_win\"") != std::string::npos) result = "ry_win";
        else if (line.find("\"result\":\"bg_win\"") != std::string::npos) result = "bg_win";
        else if (line.find("\"result\":\"draw\"") != std::string::npos) result = "draw";
        if (result.empty()) continue;

        std::string fen = START_FEN;
        size_t fen_pos = line.find("\"fen\":\"");
        if (fen_pos != std::string::npos) {
            size_t fen_end = line.find("\"", fen_pos + 7);
            fen = line.substr(fen_pos + 7, fen_end - fen_pos - 7);
        }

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

        StateListPtr states(new std::deque<StateInfo>());
        states->emplace_back();
        Position pos;
        pos.set(fen, &states->back());

        int ply = 0;
        for (const auto& move_str : moves) {
            Move move = Move::none();
            for (const auto& m : MoveList<LEGAL>(pos)) {
                std::stringstream ss; ss << m;
                if (ss.str() == move_str) { move = m; break; }
            }
            if (move == Move::none()) break;

            bool is_capture = pos.capture(move);
            states->emplace_back();
            pos.do_move(move, states->back());
            ply++;

            if (ply >= 16 && !pos.checkers() && !is_capture) {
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
    std::cout << "Extracted " << positions_saved << " decorrelated quiet FENs." << std::endl;
}

// -------------------------------------------------------------------------
// Optimizer
// -------------------------------------------------------------------------

struct AdamState { 
    double m_mg = 0.0, v_mg = 0.0, m_eg = 0.0, v_eg = 0.0;
    double w_mg = 0.0, w_eg = 0.0; 
    int t = 0;
};

void print_tuned_parameters() {
    std::cout << "\n// ================== COPY PASTE INTO evaluate.cpp ==================\n\n";
    
    std::cout << "namespace Params {\n"
              << "  int MidgameLimit = " << Params::MidgameLimit << ";\n"
              << "  int EndgameLimit = " << Params::EndgameLimit << ";\n"
              << "  int KingAttackWeights[PIECE_TYPE_NB] = { 0, 0, " << Params::KingAttackWeights[2] << ", " 
              << Params::KingAttackWeights[3] << ", " << Params::KingAttackWeights[4] << ", " << Params::KingAttackWeights[5] << " };\n"
              << "  int QueenSafeCheck  = " << std::setw(4) << Params::QueenSafeCheck << ";\n"
              << "  int RookSafeCheck   = " << std::setw(4) << Params::RookSafeCheck << ";\n"
              << "  int BishopSafeCheck = " << std::setw(4) << Params::BishopSafeCheck << ";\n"
              << "  int KnightSafeCheck = " << std::setw(4) << Params::KnightSafeCheck << ";\n"
              << "  int DangerDivisor             = " << Params::DangerDivisor << ";\n"
              << "  int DangerMaxPenalty          = " << Params::DangerMaxPenalty << ";\n"
              << "  int DangerThreshold           = " << Params::DangerThreshold << ";\n"
              << "  int KingAttackCountWeight     = " << Params::KingAttackCountWeight << ";\n"
              << "  int MultiColorAttackPenalty   = " << Params::MultiColorAttackPenalty << ";\n"
              << "  int NoPawnShieldPenalty       = " << Params::NoPawnShieldPenalty << ";\n"
              << "  int NoQueenSafetyReduction    = " << Params::NoQueenSafetyReduction << ";\n"
              << "  int SafetyEgDivisor           = " << Params::SafetyEgDivisor << ";\n"
              << "  int UndefendedKingRingPenalty = " << Params::UndefendedKingRingPenalty << ";\n"
              << "  int UnsafeCheckPenalty        = " << Params::UnsafeCheckPenalty << ";\n"
              << "  int WeakKingRingPenalty       = " << Params::WeakKingRingPenalty << ";\n"
              << "  int WeakPawnShieldPenalty     = " << Params::WeakPawnShieldPenalty << ";\n"
              << "  int StrongerTeammateWeightMg = " << Params::StrongerTeammateWeightMg << ";\n"
              << "  int StrongerTeammateWeightEg = " << Params::StrongerTeammateWeightEg << ";\n"
              << "  int WeakerTeammateWeightMg   = " << Params::WeakerTeammateWeightMg << ";\n"
              << "  int WeakerTeammateWeightEg   = " << Params::WeakerTeammateWeightEg << ";\n\n";

    std::cout << "#define S(mg, eg) make_score(mg, eg)\n"
              << "  Score MobilityBonus[4][32] = {\n";
    const int max_idx[] = {9, 14, 15, 28};
    for(int i=0; i<4; ++i) {
        std::cout << "    { ";
        for(int j=0; j<max_idx[i]; ++j) {
            std::cout << "S(" << std::setw(3) << mg_value(Params::MobilityBonus[i][j]) << ", " 
                      << std::setw(3) << eg_value(Params::MobilityBonus[i][j]) << ")";
            if(j < max_idx[i]-1) std::cout << ", ";
        }
        std::cout << " },\n";
    }
    std::cout << "  };\n";

    std::cout << "  Score RookOnFile[2] = { S(" << mg_value(Params::RookOnFile[0]) << ", " << eg_value(Params::RookOnFile[0]) << "), S("
              << mg_value(Params::RookOnFile[1]) << ", " << eg_value(Params::RookOnFile[1]) << ") };\n";
              
    std::cout << "  Score ThreatByMinor[PIECE_TYPE_NB] = { S(0, 0), S(6, 25), S(" 
              << mg_value(Params::ThreatByMinor[2]) << ", " << eg_value(Params::ThreatByMinor[2]) << "), S("
              << mg_value(Params::ThreatByMinor[3]) << ", " << eg_value(Params::ThreatByMinor[3]) << "), S("
              << mg_value(Params::ThreatByMinor[4]) << ", " << eg_value(Params::ThreatByMinor[4]) << "), S("
              << mg_value(Params::ThreatByMinor[5]) << ", " << eg_value(Params::ThreatByMinor[5]) << "), S(0, 0), S(0, 0) };\n";

    std::cout << "  Score ThreatByRook[PIECE_TYPE_NB] = { S(0, 0), S(3, 41), S(" 
              << mg_value(Params::ThreatByRook[2]) << ", " << eg_value(Params::ThreatByRook[2]) << "), S("
              << mg_value(Params::ThreatByRook[3]) << ", " << eg_value(Params::ThreatByRook[3]) << "), S("
              << mg_value(Params::ThreatByRook[4]) << ", " << eg_value(Params::ThreatByRook[4]) << "), S("
              << mg_value(Params::ThreatByRook[5]) << ", " << eg_value(Params::ThreatByRook[5]) << "), S(0, 0), S(0, 0) };\n";

    std::cout << "  Score PawnThreat[3][2] = {\n"
              << "    { S(" << mg_value(Params::PawnThreat[0][0]) << ", " << eg_value(Params::PawnThreat[0][0]) << "), S(" 
              << mg_value(Params::PawnThreat[0][1]) << ", " << eg_value(Params::PawnThreat[0][1]) << ") },\n"
              << "    { S(" << mg_value(Params::PawnThreat[1][0]) << ", " << eg_value(Params::PawnThreat[1][0]) << "), S(" 
              << mg_value(Params::PawnThreat[1][1]) << ", " << eg_value(Params::PawnThreat[1][1]) << ") },\n"
              << "    { S(" << mg_value(Params::PawnThreat[2][0]) << ", " << eg_value(Params::PawnThreat[2][0]) << "), S(" 
              << mg_value(Params::PawnThreat[2][1]) << ", " << eg_value(Params::PawnThreat[2][1]) << ") }\n  };\n";

    std::cout << "  Score Hanging            = S(" << std::setw(3) << mg_value(Params::Hanging) << ", " << std::setw(3) << eg_value(Params::Hanging) << ");\n"
              << "  Score KingInCheckPenalty = S(" << std::setw(3) << mg_value(Params::KingInCheckPenalty) << ", " << std::setw(3) << eg_value(Params::KingInCheckPenalty) << ");\n"
              << "  Score KingProtector      = S(" << std::setw(3) << mg_value(Params::KingProtector) << ", " << std::setw(3) << eg_value(Params::KingProtector) << ");\n"
              << "#undef S\n} // namespace Params\n\n";

    std::cout << "// ================== COPY PASTE INTO types.h ==================\n\n"
              << "inline Value PawnValueMg   = " << PawnValueMg << ",   PawnValueEg   = " << PawnValueEg << ";\n"
              << "inline Value KnightValueMg = " << KnightValueMg << ",   KnightValueEg = " << KnightValueEg << ";\n"
              << "inline Value BishopValueMg = " << BishopValueMg << ",   BishopValueEg = " << BishopValueEg << ";\n"
              << "inline Value RookValueMg   = " << RookValueMg << ",   RookValueEg   = " << RookValueEg << ";\n"
              << "inline Value QueenValueMg  = " << QueenValueMg << ",  QueenValueEg  = " << QueenValueEg << ";\n\n";

    std::cout << "// ================== COPY PASTE INTO psqt.cpp ==================\n\n"
              << "Score Bonus[PIECE_TYPE_NB][14][7] = {\n  { }, // NO_PIECE_TYPE\n  { }, // PAWN\n";

    const std::string pt_names[] = { "", "", "KNIGHT", "BISHOP", "ROOK", "QUEEN", "KING" };
    for (int pt = KNIGHT; pt <= KING; ++pt) {
        std::cout << "  { // " << pt_names[pt] << "\n";
        for (int r = 0; r < 14; ++r) {
            std::cout << "    { ";
            for (int f = 0; f < 7; ++f) {
                std::cout << "S(" << std::setw(4) << mg_value(PSQT::Bonus[pt][r][f]) << ", " << std::setw(4) << eg_value(PSQT::Bonus[pt][r][f]) << ")";
                if (f < 6) std::cout << ", ";
            }
            std::cout << " }" << (r < 13 ? "," : "") << "\n";
        }
        std::cout << "  }" << (pt < KING ? ",\n" : "\n");
    }
    std::cout << "};\n\n";

    std::cout << "Score PBonus[14][14] = { \n";
    for (int r = 0; r < 14; ++r) {
        std::cout << "  { ";
        for (int f = 0; f < 14; ++f) {
            std::cout << "S(" << std::setw(4) << mg_value(PSQT::PBonus[r][f]) << ", " << std::setw(4) << eg_value(PSQT::PBonus[r][f]) << ")";
            if (f < 13) std::cout << ", ";
        }
        std::cout << " }" << (r < 13 ? "," : "") << "\n";
    }
    std::cout << "};\n\n";
}

void texel_tune(const std::string& dataset_file, int epochs, double lr, double K) {
    std::cout << "Loading dataset..." << std::endl;
    std::ifstream file(dataset_file);
    if (!file.is_open()) return;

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
    std::cout << "Loaded " << dataset.size() << " positions.\n";

    // Register Pointers for Finite Differences (Eval Params)
    std::vector<Score*> score_params = {
        &Params::RookOnFile[0], &Params::RookOnFile[1],
        &Params::Hanging, &Params::KingInCheckPenalty, &Params::KingProtector
    };
    const int max_idx[] = {9, 14, 15, 28};
    for(int i=0; i<4; ++i) for(int j=0; j<max_idx[i]; ++j) score_params.push_back(&Params::MobilityBonus[i][j]);
    for(int i=2; i<=5; ++i) score_params.push_back(&Params::ThreatByMinor[i]);
    for(int i=2; i<=5; ++i) score_params.push_back(&Params::ThreatByRook[i]);
    for(int i=0; i<3; ++i) { score_params.push_back(&Params::PawnThreat[i][0]); score_params.push_back(&Params::PawnThreat[i][1]); }

    std::vector<int*> int_params = {
        &Params::QueenSafeCheck, &Params::RookSafeCheck, &Params::BishopSafeCheck, &Params::KnightSafeCheck,
        &Params::DangerDivisor, &Params::DangerMaxPenalty, &Params::DangerThreshold, &Params::KingAttackCountWeight,
        &Params::MultiColorAttackPenalty, &Params::NoPawnShieldPenalty, &Params::NoQueenSafetyReduction, &Params::SafetyEgDivisor,
        &Params::UndefendedKingRingPenalty, &Params::UnsafeCheckPenalty, &Params::WeakKingRingPenalty, &Params::WeakPawnShieldPenalty,
        &Params::KingAttackWeights[2], &Params::KingAttackWeights[3], &Params::KingAttackWeights[4], &Params::KingAttackWeights[5]
    };
    std::vector<AdamState> adam_scores(score_params.size()), adam_ints(int_params.size());

    // Analytics for Material & PSQT
    AdamState adam_Mat[5]; 
    Value* mat_vars[5] = { &PawnValueMg, &KnightValueMg, &BishopValueMg, &RookValueMg, &QueenValueMg };
    Value* mat_vars_eg[5] = { &PawnValueEg, &KnightValueEg, &BishopValueEg, &RookValueEg, &QueenValueEg };
    
    AdamState adam_PSQT[PIECE_TYPE_NB][14][7] = {};
    AdamState adam_Pawn[14][14] = {};

    auto load_weights = [&]() {
        for(int i=0; i<5; ++i) { adam_Mat[i].w_mg = *mat_vars[i]; adam_Mat[i].w_eg = *mat_vars_eg[i]; }
        for (int pt = KNIGHT; pt <= KING; ++pt) {
            for (int d = 0; d < 14; ++d) {
                for (int f = 0; f < 7; ++f) {
                    adam_PSQT[pt][d][f].w_mg = mg_value(PSQT::Bonus[pt][d][f]);
                    adam_PSQT[pt][d][f].w_eg = eg_value(PSQT::Bonus[pt][d][f]);
                }
            }
        }
        for (int d = 0; d < 14; ++d) {
            for (int f = 0; f < 14; ++f) {
                adam_Pawn[d][f].w_mg = mg_value(PSQT::PBonus[d][f]);
                adam_Pawn[d][f].w_eg = eg_value(PSQT::PBonus[d][f]);
            }
        }
        for(size_t i=0; i<score_params.size(); ++i) { adam_scores[i].w_mg = mg_value(*score_params[i]); adam_scores[i].w_eg = eg_value(*score_params[i]); }
        for(size_t i=0; i<int_params.size(); ++i) { adam_ints[i].w_mg = *int_params[i]; }
    };
    load_weights();

    const double beta1 = 0.9, beta2 = 0.999, epsilon = 1e-8, weight_decay = 0.001;
    int batch_size = 16384;
    std::mt19937 rgen(42);

    for (int epoch = 1; epoch <= epochs; ++epoch) {
        std::shuffle(dataset.begin(), dataset.end(), rgen);
        double total_loss = 0.0;

        for (size_t i = 0; i < dataset.size(); i += batch_size) {
            size_t batch_end = std::min(i + batch_size, dataset.size());
            size_t cbs = batch_end - i;

            std::vector<BatchData> batch(cbs);
            for (size_t j = i; j < batch_end; ++j) {
                batch[j - i].target = dataset[j].target;
                batch[j - i].pos.set(dataset[j].fen, &batch[j - i].si); // Set calculates fresh non-pawn material
            }

            // --- PHASE 1: Analytic Gradients for Material & PSQT ---
            AdamState grad_Mat[5] = {}, grad_PSQT[PIECE_TYPE_NB][14][7] = {}, grad_Pawn[14][14] = {};
            
            for (auto& b : batch) {
                double eval_cp = static_cast<double>(Eval::evaluate(b.pos));
                double pred = sigmoid(eval_cp, K);
                double err = b.target - pred;
                total_loss += err * err;

                double dL_deval = -2.0 * err * (std::log(10.0) / K) * pred * (1.0 - pred);
                
                int nPawnMat = b.pos.non_pawn_material();
                int phase = (nPawnMat >= Params::MidgameLimit) ? 128 : (nPawnMat <= Params::EndgameLimit) ? 0 : ((nPawnMat - Params::EndgameLimit) * 128) / std::max(1, Params::MidgameLimit - Params::EndgameLimit);
                double w_mg = phase / 128.0;
                double w_eg = (128.0 - phase) / 128.0;

                Team usTeam = team_of(b.pos.side_to_move());

                // Material Gradients
                for (int c = 0; c < COLOR_NB; ++c) {
                    double sign = (team_of(Color(c)) == usTeam) ? 1.0 : -1.0;
                    double g_mg = dL_deval * sign * w_mg;
                    double g_eg = dL_deval * sign * w_eg;
                    grad_Mat[0].m_mg += g_mg * b.pos.count<PAWN>(Color(c));   grad_Mat[0].m_eg += g_eg * b.pos.count<PAWN>(Color(c));
                    grad_Mat[1].m_mg += g_mg * b.pos.count<KNIGHT>(Color(c)); grad_Mat[1].m_eg += g_eg * b.pos.count<KNIGHT>(Color(c));
                    grad_Mat[2].m_mg += g_mg * b.pos.count<BISHOP>(Color(c)); grad_Mat[2].m_eg += g_eg * b.pos.count<BISHOP>(Color(c));
                    grad_Mat[3].m_mg += g_mg * b.pos.count<ROOK>(Color(c));   grad_Mat[3].m_eg += g_eg * b.pos.count<ROOK>(Color(c));
                    grad_Mat[4].m_mg += g_mg * b.pos.count<QUEEN>(Color(c));  grad_Mat[4].m_eg += g_eg * b.pos.count<QUEEN>(Color(c));
                }

                // PSQT Gradients
                for (int s = 0; s < SQUARE_NB; ++s) {
                    Square sq = Square(s);
                    if (!is_ok(sq)) continue;
                    Piece pc = b.pos.piece_on(sq);
                    if (pc == NO_PIECE) continue;

                    Color c = color_of(pc);
                    PieceType pt = type_of(pc);
                    double sign = (team_of(c) == usTeam) ? 1.0 : -1.0;
                    double grad_mg = dL_deval * sign * w_mg;
                    double grad_eg = dL_deval * sign * w_eg;

                    int depth = std::clamp(int(relative_rank(c, sq)), 0, 13);
                    int file  = std::clamp(int(relative_file(c, sq)), 0, 13);
                    int mirroredFile = std::min(file, 13 - file);

                    if (pt == PAWN) { 
                        grad_Pawn[depth][file].m_mg += grad_mg; 
                        grad_Pawn[depth][file].m_eg += grad_eg; 
                    } else {
                        grad_PSQT[pt][depth][mirroredFile].m_mg += grad_mg; 
                        grad_PSQT[pt][depth][mirroredFile].m_eg += grad_eg; 
                    }
                }
            }

            // --- PHASE 2: Finite Difference for Eval Params ---
            auto calc_batch_loss = [&]() {
                double loss = 0;
                for (auto& b : batch) {
                    double p = sigmoid(static_cast<double>(Eval::evaluate(b.pos)), K);
                    loss += (b.target - p) * (b.target - p);
                }
                return loss;
            };

            std::vector<double> grad_score_mg(score_params.size()), grad_score_eg(score_params.size());
            for(size_t p = 0; p < score_params.size(); ++p) {
                int o_mg = mg_value(*score_params[p]), o_eg = eg_value(*score_params[p]);
                *score_params[p] = make_score(o_mg + 1, o_eg);
                double lp_mg = calc_batch_loss();
                *score_params[p] = make_score(o_mg - 1, o_eg);
                double lm_mg = calc_batch_loss();
                grad_score_mg[p] = (lp_mg - lm_mg) / 2.0;

                *score_params[p] = make_score(o_mg, o_eg + 1);
                double lp_eg = calc_batch_loss();
                *score_params[p] = make_score(o_mg, o_eg - 1);
                double lm_eg = calc_batch_loss();
                grad_score_eg[p] = (lp_eg - lm_eg) / 2.0;
                
                *score_params[p] = make_score(o_mg, o_eg); // Restore
            }

            std::vector<double> grad_int(int_params.size());
            for(size_t p = 0; p < int_params.size(); ++p) {
                int orig = *int_params[p];
                *int_params[p] = orig + 1;
                double lp = calc_batch_loss();
                *int_params[p] = orig - 1;
                double lm = calc_batch_loss();
                grad_int[p] = (lp - lm) / 2.0;
                *int_params[p] = orig;
            }

            // --- ADAM UPDATES ---
            auto apply_adam = [&](double g_mg, double g_eg, AdamState& a, auto& val_mg, auto& val_eg, bool is_int) {
                g_mg /= cbs; g_eg /= cbs;
                if (g_mg != 0.0 || g_eg != 0.0) {
                    a.t++;
                    a.m_mg = beta1 * a.m_mg + (1.0 - beta1) * g_mg;
                    a.v_mg = beta2 * a.v_mg + (1.0 - beta2) * (g_mg * g_mg);
                    a.m_eg = beta1 * a.m_eg + (1.0 - beta1) * g_eg;
                    a.v_eg = beta2 * a.v_eg + (1.0 - beta2) * (g_eg * g_eg);
                    double m_hat_mg = a.m_mg / (1.0 - std::pow(beta1, a.t));
                    double v_hat_mg = a.v_mg / (1.0 - std::pow(beta2, a.t));
                    double m_hat_eg = a.m_eg / (1.0 - std::pow(beta1, a.t));
                    double v_hat_eg = a.v_eg / (1.0 - std::pow(beta2, a.t));
                    a.w_mg -= lr * (m_hat_mg / (std::sqrt(v_hat_mg) + epsilon)) + lr * weight_decay * a.w_mg;
                    a.w_eg -= lr * (m_hat_eg / (std::sqrt(v_hat_eg) + epsilon)) + lr * weight_decay * a.w_eg;
                    
                    if (is_int) {
                        val_mg = std::clamp(static_cast<int>(std::round(a.w_mg)), 0, 5000);
                    } else {
                        val_mg = std::clamp(static_cast<int>(std::round(a.w_mg)), -500, 500);
                        val_eg = std::clamp(static_cast<int>(std::round(a.w_eg)), -500, 500);
                    }
                }
            };

            for(int i=0; i<5; ++i) apply_adam(grad_Mat[i].m_mg, grad_Mat[i].m_eg, adam_Mat[i], *mat_vars[i], *mat_vars_eg[i], false);
            update_piece_values(); // Sync material globally

            for (int pt = KNIGHT; pt <= KING; ++pt) {
                for (int d = 0; d < 14; ++d) {
                    for (int f = 0; f < 7; ++f) {
                        int dump = 0;
                        apply_adam(grad_PSQT[pt][d][f].m_mg, grad_PSQT[pt][d][f].m_eg, adam_PSQT[pt][d][f], dump, dump, false);
                        PSQT::Bonus[pt][d][f] = make_score(std::round(adam_PSQT[pt][d][f].w_mg), std::round(adam_PSQT[pt][d][f].w_eg));
                    }
                }
            }
            for (int d = 0; d < 14; ++d) {
                for (int f = 0; f < 14; ++f) {
                    int dump = 0;
                    apply_adam(grad_Pawn[d][f].m_mg, grad_Pawn[d][f].m_eg, adam_Pawn[d][f], dump, dump, false);
                    PSQT::PBonus[d][f] = make_score(std::round(adam_Pawn[d][f].w_mg), std::round(adam_Pawn[d][f].w_eg));
                }
            }
            PSQT::init(); 

            for(size_t p = 0; p < score_params.size(); ++p) {
                int dump = 0;
                apply_adam(grad_score_mg[p], grad_score_eg[p], adam_scores[p], dump, dump, false);
                *score_params[p] = make_score(std::round(adam_scores[p].w_mg), std::round(adam_scores[p].w_eg));
            }
            for(size_t p = 0; p < int_params.size(); ++p) {
                int dump = 0;
                apply_adam(grad_int[p], 0, adam_ints[p], *int_params[p], dump, true);
            }
        }
        std::cout << "Epoch [" << epoch << "/" << epochs << "] Loss: " << (total_loss / dataset.size()) << std::endl;
    }

    print_tuned_parameters();
}

} // namespace Stockfish
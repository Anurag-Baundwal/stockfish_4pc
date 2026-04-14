#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <chrono>

#include "bitboard.h"
#include "position.h"
#include "uci.h"
#include "movegen.h"

using namespace Stockfish;

void run_see_benchmark() {
    std::cout << "--- Starting SEE Benchmark ---" << std::endl;

    Bitboards::init();
    Position::init();

    // Select 3 test FENs
    std::vector<std::string> testFens = {
        // FEN 1
        "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-{'enPassant':('','c5:d5','','')}-x,x,x,yR,7,x,x,x/x,x,x,yP,1,yP,1,yQ,yP,yP,yP,x,x,x/x,x,x,1,yP,yN,1,yP,3,x,x,x/bR,bP,4,yP,5,gP,gR/1,yB,2,yB,1,rP,rP,3,gP,2/1,bP,bN,3,yR,3,yN,gN,gP,1/1,bB,5,bQ,1,bP,2,gP,gK/bK,bP,10,gP,1/bB,1,bP,5,yK,3,gP,gB/bN,1,gQ,bP,7,gP,1,gN/bR,bP,1,rP,gB,4,rP,2,gP,gR/x,x,x,rN,1,rP,1,rB,rN,2,x,x,x/x,x,x,1,rP,3,rP,rB,rP,x,x,x/x,x,x,rR,2,rQ,rK,2,rR,x,x,x",
        
        // FEN 2
        "Y-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,1,yB,yK,3,yR,x,x,x/x,x,x,yP,yP,yP,3,yP,yP,x,x,x/x,x,x,3,yP,1,yP,2,x,x,x/bR,1,bP,2,yQ,1,yP,yN,1,gP,2,gR/2,yN,bP,8,gP,gN/bB,bP,bN,8,gQ,gP,1/1,bP,9,gP,1,gK/bK,1,bP,9,gP,1/1,bP,bN,8,gP,1,gB/1,bP,3,bQ,6,gP,gN/bR,bP,2,rP,6,gP,1,gR/x,x,x,2,rP,1,rP,1,rP,1,x,x,x/x,x,x,rP,1,rP,2,rP,1,rP,x,x,x/x,x,x,rR,1,rB,1,rK,rB,1,rR,x,x,x",
        
        // FEN 3
        "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-10-x,x,x,yR,yN,yB,yK,1,yB,1,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,1,yP,yP,x,x,x/x,x,x,3,yP,1,yP,1,yN,x,x,x/bR,bP,8,gP,2,gR/bN,bP,8,gQ,1,gP,gN/bB,1,bP,9,gP,1/1,bP,5,yQ,3,gP,gB,gK/bK,bB,bP,3,rQ,5,gP,1/1,bP,bQ,8,gN,gP,gB/bN,bP,10,gP,1/bR,2,bP,8,gP,gR/x,x,x,2,rP,1,rP,3,x,x,x/x,x,x,rP,rP,1,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,rB,rN,rR,x,x,x"
    };

    StateInfo st;
    Position pos;
    const int ITERATIONS = 10000;
    
    // We test multiple thresholds simultaneously to test diverse pathing
    const int THRESHOLDS[] = {0, 100, -100, 200, -200, 1000, -1000};

    long long total_time_1 = 0;
    long long total_time_2 = 0;
    uint64_t dummy_sum = 0; // Accumulated sum to prevent compiler optimizing out the loop

    for (size_t f = 0; f < testFens.size(); ++f) {
        pos.set(testFens[f], &st);

        // Gather all legal moves
        std::vector<Move> test_moves;
        for (const auto& m : MoveList<LEGAL>(pos)) {
            test_moves.push_back(m);
        }

        std::cout << "\nFEN " << f + 1 << ": " << test_moves.size() << " moves to test." << std::endl;

        // --- Correctness Check ---
        bool all_match = true;
        for (Move m : test_moves) {
            for (int t : THRESHOLDS) {
                bool res1 = pos.see_ge(m, t);
                bool res2 = pos.see_ge_2(m, t);
                if (res1 != res2) {
                    std::cout << "  Mismatch! Move: " << UCIEngine::move(m) 
                              << " | Threshold: " << t 
                              << " | see_ge: " << res1 << " | see_ge_2: " << res2 << std::endl;
                    all_match = false;
                }
            }
        }
        
        if (all_match) {
            std::cout << "  Success: see_ge and see_ge_2 results are 100% identical." << std::endl;
        } else {
            std::cout << "  WARNING: Mismatches found! See above." << std::endl;
        }

        // --- Benchmarking see_ge ---
        auto start1 = std::chrono::steady_clock::now();
        for (int i = 0; i < ITERATIONS; ++i) {
            for (Move m : test_moves) {
                for (int t : THRESHOLDS) {
                    dummy_sum += pos.see_ge(m, t);
                }
            }
        }
        auto end1 = std::chrono::steady_clock::now();
        auto duration1 = std::chrono::duration_cast<std::chrono::microseconds>(end1 - start1).count();
        total_time_1 += duration1;

        // --- Benchmarking see_ge_2 ---
        auto start2 = std::chrono::steady_clock::now();
        for (int i = 0; i < ITERATIONS; ++i) {
            for (Move m : test_moves) {
                for (int t : THRESHOLDS) {
                    dummy_sum += pos.see_ge_2(m, t);
                }
            }
        }
        auto end2 = std::chrono::steady_clock::now();
        auto duration2 = std::chrono::duration_cast<std::chrono::microseconds>(end2 - start2).count();
        total_time_2 += duration2;
        
        std::cout << "  see_ge   time: " << duration1 << " us" << std::endl;
        std::cout << "  see_ge_2 time: " << duration2 << " us" << std::endl;
    }

    std::cout << "\n=============================================" << std::endl;
    std::cout << "FINAL RESULTS (Iterations per FEN: " << ITERATIONS << ")" << std::endl;
    std::cout << "Total time see_ge   : " << total_time_1 << " us" << std::endl;
    std::cout << "Total time see_ge_2 : " << total_time_2 << " us" << std::endl;
    
    if (total_time_1 > 0 && total_time_2 > 0) {
        if (total_time_2 < total_time_1) {
            double speedup = (double(total_time_1 - total_time_2) / total_time_1) * 100.0;
            std::cout << ">>> see_ge_2 is " << speedup << "% FASTER than see_ge." << std::endl;
        } else {
            double slowdown = (double(total_time_2 - total_time_1) / total_time_1) * 100.0;
            std::cout << ">>> see_ge_2 is " << slowdown << "% SLOWER than see_ge." << std::endl;
        }
    }
    
    // Print dummy_sum so the compiler isn't allowed to optimize out the loops
    std::cout << "(Checksum: " << dummy_sum << ")" << std::endl;
    std::cout << "=============================================\n" << std::endl;
}

int main(int argc, char* argv[]) {
    // Run benchmark if the first argument is "test"
    if (argc > 1 && std::string(argv[1]) == "test") {
        run_see_benchmark();
        return 0;
    }

    std::cout << "Stockfish 4PC" << std::endl;
    Bitboards::init();
    Position::init();

    auto uci = std::make_unique<UCIEngine>(argc, argv);
    uci->loop();

    return 0;
}
#include "uci.h"
#include "perft.h"
#include "misc.h"
#include "position.h"
#include <iostream>
#include <sstream>
#include <chrono>

namespace Stockfish::UCI {

void loop(int argc, char* argv[]) {
    Position pos;
    StateInfo st;
    std::string cmd, token;

    // A default 4PC FEN for fallback
    std::string current_fen = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','','','')}-"
                              "14/14/14/14/14/14/14/14/14/14/14/14/4,rP,9/4,rK,9"; 
    pos.set(current_fen, &st);

    // Command line arguments for one-shot execution
    for (int i = 1; i < argc; ++i)
        cmd += std::string(argv[i]) + " ";

    do {
        if (argc == 1 && !std::getline(std::cin, cmd)) // Wait for input
            cmd = "quit";

        std::istringstream is(cmd);
        token.clear();
        is >> std::skipws >> token;

        if (token == "quit" || token == "stop") {
            break;
        } else if (token == "uci") {
            sync_cout << "id name Stockfish 4PC\nuciok" << sync_endl;
        } else if (token == "isready") {
            sync_cout << "readyok" << sync_endl;
        } else if (token == "position") {
            is >> token;
            if (token == "fen") {
                std::string fen;
                while (is >> token && token != "moves") {
                    fen += token + " ";
                }
                current_fen = fen;
                pos.set(current_fen, &st);
            }
            // In the future: Add move parsing loop here (is >> token for "moves")
        } else if (token == "go") {
            is >> token;
            if (token == "perft") {
                int depth;
                is >> depth;
                
                auto start = std::chrono::steady_clock::now();
                uint64_t nodes = Benchmark::perft(current_fen, depth);
                auto end = std::chrono::steady_clock::now();
                std::chrono::duration<double> diff = end - start;
                double seconds = diff.count();
                uint64_t nps = (seconds > 0) ? static_cast<uint64_t>(nodes / seconds) : 0; // Avoid division by zero
                
                sync_cout << "\nNodes searched: " << nodes 
                          << "\nTime taken: " << seconds << "s"
                          << "\nNodes per second (NPS): " << nps 
                          << sync_endl;
            }
        } else if (token == "d") {
            sync_cout << pos << sync_endl;
        } else if (!token.empty()) {
            sync_cout << "Unknown command: '" << cmd << "'" << sync_endl;
        }

    } while (token != "quit" && argc == 1);
}

} // namespace Stockfish::UCI
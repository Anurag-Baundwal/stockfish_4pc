/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Main
*/

#include <iostream>
#include <memory>
#include <string>

#include "bitboard.h"
#include "misc.h"
#include "position.h"
#include "psqt.h"
#include "texel.h"
#include "tune.h"
#include "uci.h"

using namespace Stockfish;

int main(int argc, char* argv[]) {
    std::cout << engine_info() << std::endl;

    PSQT::init();
    Bitboards::init();
    Position::init();

    // Dataset Extraction Hook
    if (argc > 1 && std::string(argv[1]) == "extract") {
        std::string jsonl_input = (argc > 2) ? argv[2] : "games.jsonl";
        std::string dataset_out = (argc > 3) ? argv[3] : "dataset.txt";
        
        Stockfish::extract_dataset(jsonl_input, dataset_out);
        return 0;
    }

    // Texel Tuning Hook
    if (argc > 1 && std::string(argv[1]) == "texel") {
        std::string dataset = (argc > 2) ? argv[2] : "dataset.txt";
        int epochs = (argc > 3) ? std::stoi(argv[3]) : 100;    // 100 passes
        double lr = (argc > 4) ? std::stod(argv[4]) : 2.0;     // Adam Learning Rate
        double K = (argc > 5) ? std::stod(argv[5]) : 400.0;    // Sigmoid Scale
        
        Stockfish::texel_tune(dataset, epochs, lr, K);
        return 0;
    }

    auto uci = std::make_unique<UCIEngine>(argc, argv);

    Tune::init(uci->engine_options());

    uci->loop();

    return 0;
}

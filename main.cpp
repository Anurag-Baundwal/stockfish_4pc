/*
  Stockfish 4PC
  A 4-Player Chess Engine based on Stockfish Architecture
*/

#include <iostream>
#include <memory>

#include "bitboard.h"
#include "position.h"
#include "uci.h"

using namespace Stockfish;

int main(int argc, char* argv[]) {
    std::cout << "Stockfish 4PC" << std::endl;

    Bitboards::init();
    Position::init();

    auto uci = std::make_unique<UCIEngine>(argc, argv);
    uci->loop();

    return 0;
}
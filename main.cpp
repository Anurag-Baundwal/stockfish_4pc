/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Main
*/

#include <iostream>
#include <memory>

#include "bitboard.h"
#include "misc.h"
#include "position.h"
#include "psqt.h"
#include "tune.h"
#include "uci.h"

using namespace Stockfish;

int main(int argc, char* argv[]) {
    std::cout << engine_info() << std::endl;

    PSQT::init();
    Bitboards::init();
    Position::init();

    auto uci = std::make_unique<UCIEngine>(argc, argv);

    Tune::init(uci->engine_options());

    uci->loop();

    return 0;
}

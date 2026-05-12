/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Copyright (C) 2004-2026 The Stockfish developers (see AUTHORS file)

  Stockfish is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.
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
    PSQT::init();
    Position::init();

    auto uci = std::make_unique<UCIEngine>(argc, argv);
    uci->loop();

    return 0;
}
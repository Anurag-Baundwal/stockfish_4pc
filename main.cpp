/*
  Stockfish 4PC
  A 4-Player Chess Engine based on Stockfish Architecture
*/

#include <iostream>
#include "types.h"
#include "bitboard.h"
#include "misc.h"

using namespace Stockfish;

int main(int argc, char* argv[]) {
    std::cout << "Stockfish 4PC (HCE Version)" << std::endl;
    
    Bitboards::init();
    std::cout << "Bitboards initialized." << std::endl;
    
    // Test Attack lookups
    Bitboard b = Bitboard::zero();
    Square s = SQ_E1; // E1 is index 1*16 + 5 = 21
    
    std::cout << "Rook attacks from E1 (empty board): \n" 
              << Bitboards::pretty(attacks_bb<ROOK>(s, b)) << std::endl;
              
    std::cout << "Bishop attacks from E1 (empty board): \n" 
              << Bitboards::pretty(attacks_bb<BISHOP>(s, b)) << std::endl;

    return 0;
}
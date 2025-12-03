/*
  Stockfish 4PC
  A 4-Player Chess Engine based on Stockfish Architecture
*/

#include <iostream>
#include <vector>

#include "types.h"
#include "misc.h"
#include "FastUint256.h"

using namespace Stockfish;

int main(int argc, char* argv[]) {
    std::cout << "Stockfish 4PC (HCE Version)" << std::endl;
    std::cout << "Target: 14x14 Board on 16x16 Grid" << std::endl;
    
    // Basic Type Verification
    static_assert(sizeof(Bitboard) == 32, "Bitboard must be 256 bits (32 bytes)");
    static_assert(sizeof(Move) == 4, "Move must be 32 bits");
    
    Bitboard b = Bitboard::zero();
    b.set_bit(SQ_A1);
    
    std::cout << "Bitboard test (A1 set): " << b << std::endl;
    
    // Simple coordinate test
    Square s = make_square(FILE_A, RANK_1);
    std::cout << "Square A1 Index: " << s << " (Expected 17)" << std::endl;
    
    Move m = Move::make<NORMAL>(SQ_A1, SQ_N14);
    std::cout << "Move A1->N14 raw: " << m.raw() << std::endl;
    
    std::cout << "Initialization complete." << std::endl;

    // TODO: 
    // Bitboards::init();
    // Position::init();
    // UCIEngine loop...

    return 0;
}
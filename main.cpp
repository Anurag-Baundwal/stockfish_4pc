/*
  Stockfish 4PC
  A 4-Player Chess Engine based on Stockfish Architecture
*/

#include <iostream>
#include "types.h"
#include "bitboard.h"
#include "misc.h"
#include "position.h"
#include "movegen.h" 

using namespace Stockfish;

int main(int argc, char* argv[]) {
    std::cout << "Stockfish 4PC (HCE Version)" << std::endl;
    
    Bitboards::init();
    Position::init();
    
    std::cout << "Tables initialized." << std::endl;

    Position pos;
    StateInfo st;

    // Rich position for testing movegen
    std::string fen = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','c5:d5','','l5:k5')}-"
                      "x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/"
                      "x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/"
                      "x,x,x,8,x,x,x/"
                      "bR,bP,3,bN,6,gP,gR/"
                      "1,bP,4,rP,5,gP,gN/"
                      "bB,bP,10,gP,gB/"
                      "bQ,bP,5,rQ,4,gP,gK/"
                      "bK,bP,10,gP,1/"
                      "bB,bP,10,gP,1/"
                      "bN,1,gQ,bP,5,rN,gP,2,gN/"
                      "bR,bP,1,rP,rP,rB,3,gB,rP,1,gP,gR/"
                      "x,x,x,2,rN,1,rP,3,x,x,x/"
                      "x,x,x,1,rB,rP,2,rP,rP,1,x,x,x/"
                      "x,x,x,rR,3,rK,2,rR,x,x,x";

    pos.set(fen, &st);
    
    std::cout << pos << std::endl;

    // Sanity check: Ensure Red King exists
    if (pos.count<KING>(RED) != 1) {
        std::cerr << "Error: Red King not found or duplicated!" << std::endl;
        return 1;
    }

    std::cout << "Generating moves..." << std::endl;
    
    MoveList<LEGAL> list(pos);
    
    std::cout << "Found " << list.size() << " moves:" << std::endl;
    
    for (const auto& m : list) {
        // Direct print uses the new operator<< in types.h to print as LAN (e.g. "e2e4")
        std::cout << "Move: " << m << std::endl;
    }

    return 0;
}
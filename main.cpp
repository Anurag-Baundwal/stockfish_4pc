/*
  Stockfish 4PC
  A 4-Player Chess Engine based on Stockfish Architecture
*/

#include <iostream>

// Include Windows API to fix console output encoding
#ifdef _WIN32
#include <windows.h>
#endif

#include "types.h"
#include "bitboard.h"
#include "misc.h"
#include "position.h"
#include "movegen.h" 

using namespace Stockfish;

int main(int argc, char* argv[]) {
    // Enable UTF-8 Output on Windows Console
    #ifdef _WIN32
    SetConsoleOutputCP(65001);
    #endif

    std::cout << "Stockfish 4PC (HCE Version)" << std::endl;
    
    Bitboards::init();
    Position::init();
    
    std::cout << "Tables initialized." << std::endl;

    // 1. Setup a Position
    Position pos;
    StateInfo st;
    
    // Standard starting position string (New setup, red to move)
    std::string fen = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x";

    pos.set(fen, &st);
    
    std::cout << pos << std::endl;

    // 2. Generate Legal Moves
    std::cout << "Generating moves..." << std::endl;
    
    MoveList<LEGAL> list(pos);
    
    std::cout << "Found " << list.size() << " moves:" << std::endl;
    
    for (const auto& m : list) {
        Square from = m.from_sq();
        Square to = m.to_sq();
        std::cout << "Move: " << from << " -> " << to << std::endl;
    }

    return 0;
}
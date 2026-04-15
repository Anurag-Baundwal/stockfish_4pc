#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "bitboard.h"
#include "position.h"
#include "uci.h"
#include "movegen.h"

using namespace Stockfish;

// Helper to find the exact SEE value by probing see_ge with different thresholds
int get_see_value(const Position& pos, Move m) {
    // We check thresholds from +2500 down to -2500
    for (int v = 3000; v > -3000; --v) {
        if (pos.see_ge(m, v)) return v;
    }
    return -3000;
}

void run_see_test() {
    std::cout << "--- Starting SEE Logic Test ---" << std::endl;

    Bitboards::init();
    Position::init();

    // Custom 4PC FEN
    std::string testFen = 
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,1,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,1,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/1,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,7,yP,1,gP,1,gB/bN,bP,3,bQ,4,gP,2,gN/bR,bP,3,rP,6,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,1,rP,rB,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,1,rN,rR,x,x,x";

    StateInfo st;
    Position pos;
    pos.set(testFen, &st);

    std::cout << "Board state initialized." << std::endl;
    std::cout << pos << std::endl;

    // Find the Bishop takes Pawn move
    Move testMove = Move::none();
    for (const auto& m : MoveList<CAPTURES>(pos)) {
        if (type_of(pos.piece_on(m.from_sq())) == BISHOP && 
            type_of(pos.piece_on(m.to_sq())) == PAWN) {
            testMove = m;
            break;
        }
    }

    if (testMove == Move::none()) {
        std::cout << "Error: Could not find the capture move in the generator!" << std::endl;
        return;
    }

    // Perform Tests
    int value = get_see_value(pos, testMove);
    bool isGood = pos.see_ge(testMove, 0);

    std::cout << "Move: " << UCIEngine::move(testMove) << " (Red Bishop takes Green Pawn)" << std::endl;
    std::cout << "Calculated SEE Value: " << value << std::endl;
    std::cout << "Is it a 'Good' capture (Value >= 0)? " << (isGood ? "YES" : "NO") << std::endl;
}

int main(int argc, char* argv[]) {
    // If you run the engine with the argument "test", it runs the SEE test.
    // Otherwise, it starts the normal UCI loop.
    if (argc > 1 && std::string(argv[1]) == "test") {
        run_see_test();
        return 0;
    }

    std::cout << "Stockfish 4PC" << std::endl;
    Bitboards::init();
    Position::init();

    auto uci = std::make_unique<UCIEngine>(argc, argv);
    uci->loop();

    return 0;
}
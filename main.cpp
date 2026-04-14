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

    // Custom 4PC FEN: 
    // Red to move (R). 
    // Red Queen on D4 (File 4, Rank 4).
    // Yellow Pawn on D11 (File 4, Rank 11).
    // Yellow Rook on D12 (File 4, Rank 12) -> Defending the pawn!
    std::string testFen = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,yP,yP,yP,x,x,x/x,x,x,3,yP,4,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,1,bP,9,gP,gQ/bB,bP,9,gP,1,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x";

    StateInfo st;
    Position pos;
    pos.set(testFen, &st);

    std::cout << "Board state initialized." << std::endl;
    std::cout << pos << std::endl;

    // Find the Queen takes Pawn move
    Move testMove = Move::none();
    for (const auto& m : MoveList<CAPTURES>(pos)) {
        if (type_of(pos.piece_on(m.from_sq())) == QUEEN && 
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

    std::cout << "Move: " << UCIEngine::move(testMove) << " (Red Queen takes Yellow Pawn)" << std::endl;
    std::cout << "Calculated SEE Value: " << value << std::endl;
    std::cout << "Is it a 'Good' capture (Value >= 0)? " << (isGood ? "YES" : "NO") << std::endl;

    std::cout << "\n--- Expected Result ---" << std::endl;
    std::cout << "Gain Pawn (+128), Lose Queen (-2538). Expected Value: -2410" << std::endl;
    std::cout << "------------------------\n" << std::endl;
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
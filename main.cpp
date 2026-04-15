#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "bitboard.h"
#include "position.h"
#include "uci.h"
#include "movegen.h"

using namespace Stockfish;

// --- Helpers for the test output ---

static std::string color_to_string(Color c) {
    switch (c) {
        case RED:    return "Red";
        case BLUE:   return "Blue";
        case YELLOW: return "Yellow";
        case GREEN:  return "Green";
        default:     return "Unknown";
    }
}

static std::string piece_to_string(Piece p) {
    if (p == NO_PIECE) return "None";
    std::string typeNames[] = { "None", "Pawn", "Knight", "Bishop", "Rook", "Queen", "King" };
    return color_to_string(color_of(p)) + " " + typeNames[type_of(p)];
}

// Helper to find the exact SEE value by probing see_ge with different thresholds
int get_see_value(const Position& pos, Move m) {
    // We check thresholds from +3000 down to -3000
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
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,1,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,3,yN,6,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x";

    StateInfo st;
    Position pos;
    pos.set(testFen, &st);

    std::cout << "Board state initialized." << std::endl;
    std::cout << pos << std::endl;

    // --- The move for which you want to calculate SEE ---
    std::string targetMoveStr = "i1e5"; 
    // ---------------------------------------

    Move testMove = UCIEngine::to_move(pos, targetMoveStr);

    if (testMove == Move::none()) {
        std::cout << "Error: Move " << targetMoveStr << " is not a legal move for " 
                  << color_to_string(pos.side_to_move()) << "!" << std::endl;
        return;
    }

    // Perform Tests
    int value = get_see_value(pos, testMove);
    bool isGood = pos.see_ge(testMove, 0);

    Piece pc = pos.piece_on(testMove.from_sq());
    Piece target = pos.piece_on(testMove.to_sq());

    std::cout << "Move: " << targetMoveStr << " (" << piece_to_string(pc) << " to " 
              << (target == NO_PIECE ? "Empty Square" : piece_to_string(target)) << ")" << std::endl;
    std::cout << "Calculated SEE Value: " << value << std::endl;
    std::cout << "Is it a 'Good' move (Value >= 0)? " << (isGood ? "YES" : "NO") << std::endl;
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
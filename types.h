/*
  Stockfish 4PC - Derived from Stockfish 17 & 11
*/

#ifndef TYPES_H_INCLUDED
#define TYPES_H_INCLUDED

#include <cassert>
#include <cstdint>
#include <climits>
#include <algorithm>
#include <type_traits>

#include "FastUint256.h"

// Define macros for compilation switches if Makefile isn't used
#if defined(_MSC_VER)
    #pragma warning(disable: 4127)
    #pragma warning(disable: 4146)
    #pragma warning(disable: 4800)
#endif

// Detect PEXT support
#if defined(USE_PEXT)
    #include <immintrin.h> 
    #define pext(b, m) _pext_u64(b, m)
#else
    #define pext(b, m) 0
#endif

namespace Stockfish {

#ifdef USE_PEXT
constexpr bool HasPext = true;
#else
constexpr bool HasPext = false;
#endif

// ------------------------------------
//  Basic Types & Constants
// ------------------------------------

// Use the 256-bit integer library for Bitboards
using Bitboard = my_math::FastUint256;

// For Zobrist hashing
using Key = uint64_t; 

constexpr int MAX_MOVES = 512; // Increased for 4PC (more pieces, more open board)
constexpr int MAX_PLY   = 246;

// ------------------------------------
//  Color & Player Definitions
// ------------------------------------

enum Color : int {
    RED,
    BLUE,
    YELLOW,
    GREEN,
    COLOR_NB = 4,
    
    // Helpers for iteration
    WHITE = RED, // Alias for codebase compatibility if needed
    BLACK = YELLOW
};

// 4PC Teams
enum Team : int {
    TEAM_RED_YELLOW,
    TEAM_BLUE_GREEN,
    TEAM_NB
};

// ------------------------------------
//  Castling Rights
// ------------------------------------

enum CastlingRights : int {
    NO_CASTLING,
    
    RED_OO     = 1 << 0,
    RED_OOO    = 1 << 1,
    BLUE_OO    = 1 << 2,
    BLUE_OOO   = 1 << 3,
    YELLOW_OO  = 1 << 4,
    YELLOW_OOO = 1 << 5,
    GREEN_OO   = 1 << 6,
    GREEN_OOO  = 1 << 7,

    RED_CASTLING    = RED_OO | RED_OOO,
    BLUE_CASTLING   = BLUE_OO | BLUE_OOO,
    YELLOW_CASTLING = YELLOW_OO | YELLOW_OOO,
    GREEN_CASTLING  = GREEN_OO | GREEN_OOO,

    ANY_CASTLING    = RED_CASTLING | BLUE_CASTLING | YELLOW_CASTLING | GREEN_CASTLING,
    CASTLING_RIGHT_NB = 256 // 8 bits used
};

// ------------------------------------
//  Score / Value (From Stockfish 11 HCE)
// ------------------------------------

using Value = int;

constexpr Value VALUE_ZERO      = 0;
constexpr Value VALUE_DRAW      = 0;
constexpr Value VALUE_KNOWN_WIN = 10000;
constexpr Value VALUE_MATE      = 32000;
constexpr Value VALUE_INFINITE  = 32001;
constexpr Value VALUE_NONE      = 32002;

constexpr Value VALUE_MATE_IN_MAX_PLY  =  VALUE_MATE - 2 * MAX_PLY;
constexpr Value VALUE_MATED_IN_MAX_PLY = -VALUE_MATE + 2 * MAX_PLY;

// HCE Material Values
constexpr Value PawnValueMg   = 128,   PawnValueEg   = 213;
constexpr Value KnightValueMg = 781,   KnightValueEg = 854;
constexpr Value BishopValueMg = 825,   BishopValueEg = 915;
constexpr Value RookValueMg   = 1276,  RookValueEg   = 1380;
constexpr Value QueenValueMg  = 2538,  QueenValueEg  = 2682;

enum Score : int { SCORE_ZERO };

constexpr Score make_score(int mg, int eg) {
  return Score((int)((unsigned int)eg << 16) + mg);
}

inline Value eg_value(Score s) {
  union { uint16_t u; int16_t s; } eg = { uint16_t(unsigned(s + 0x8000) >> 16) };
  return Value(eg.s);
}

inline Value mg_value(Score s) {
  union { uint16_t u; int16_t s; } mg = { uint16_t(unsigned(s)) };
  return Value(mg.s);
}

// ------------------------------------
//  Pieces
// ------------------------------------

enum PieceType : int {
    NO_PIECE_TYPE, PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING,
    ALL_PIECES = 0,
    PIECE_TYPE_NB = 8
};

// Encoding: Color (2 bits) << 3 | PieceType (3 bits)
enum Piece : int {
    NO_PIECE,
    R_PAWN = (RED << 3) | PAWN, R_KNIGHT, R_BISHOP, R_ROOK, R_QUEEN, R_KING,
    B_PAWN = (BLUE << 3) | PAWN, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING,
    Y_PAWN = (YELLOW << 3) | PAWN, Y_KNIGHT, Y_BISHOP, Y_ROOK, Y_QUEEN, Y_KING,
    G_PAWN = (GREEN << 3) | PAWN, G_KNIGHT, G_BISHOP, G_ROOK, G_QUEEN, G_KING,
    PIECE_NB = 32 // 4 colors * 8 slots (though 6 used)
};

constexpr Value PieceValue[PIECE_NB] = {
    // Red (Indices 0-7)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO,
    // Blue (Indices 8-15)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO,
    // Yellow (Indices 16-23)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO,
    // Green (Indices 24-31)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO
};

// ------------------------------------
//  Squares & Board Layout
// ------------------------------------
// 16x16 Grid. Active board is 14x14 centered.
// Index = Rank * 16 + File.

using Depth = int;

enum Square : int {
    SQ_A1 = 17, SQ_B1, SQ_C1, SQ_D1, SQ_E1, SQ_F1, SQ_G1, SQ_H1, SQ_I1, SQ_J1, SQ_K1, SQ_L1, SQ_M1, SQ_N1,
    // ... we won't enumerate all 196+border squares manually here, helper functions are used.
    
    // Helper markers
    SQ_A14 = 225, SQ_N14 = 238,

    SQ_NONE = 256,
    SQUARE_ZERO = 0,
    SQUARE_NB = 256
};

enum Direction : int {
    NORTH = 16,
    EAST  = 1,
    SOUTH = -NORTH,
    WEST  = -EAST,

    NORTH_EAST = NORTH + EAST,
    SOUTH_EAST = SOUTH + EAST,
    SOUTH_WEST = SOUTH + WEST,
    NORTH_WEST = NORTH + WEST
};

enum File : int {
    FILE_A = 1, FILE_B, FILE_C, FILE_D, FILE_E, FILE_F, FILE_G, 
    FILE_H, FILE_I, FILE_J, FILE_K, FILE_L, FILE_M, FILE_N,
    FILE_NB = 16 // Including borders
};

enum Rank : int {
    RANK_1 = 1, RANK_2, RANK_3, RANK_4, RANK_5, RANK_6, RANK_7, 
    RANK_8, RANK_9, RANK_10, RANK_11, RANK_12, RANK_13, RANK_14,
    RANK_NB = 16 // Including borders
};

// ------------------------------------
//  Moves
// ------------------------------------

enum MoveType {
    NORMAL,
    PROMOTION = 1 << 20, // Shifted for 32-bit move
    EN_PASSANT = 2 << 20,
    CASTLING   = 3 << 20
};

// 4PC Move: Needs 32 bits.
// 0-7:   To (8 bits)
// 8-15:  From (8 bits)
// 16-19: Promotion Piece Type (4 bits) - or special flags
// 20-21: MoveType flags (2 bits)
// 22-29: Victim/Extra data (Used for 4PC EP victim location)
class Move {
   public:
    Move() = default;
    constexpr explicit Move(uint32_t d) : data(d) {}

    constexpr Move(Square from, Square to) : data((from << 8) | to) {}

    template<MoveType T>
    static constexpr Move make(Square from, Square to, PieceType pt = KNIGHT) {
        return Move(T + ((pt - KNIGHT) << 16) + (from << 8) + to);
    }

    // Special Make for EP which might need victim location (common in 4PC)
    static constexpr Move make_ep(Square from, Square to, Square victim) {
        return Move(EN_PASSANT + (from << 8) + to + (victim << 22));
    }

    constexpr Square from_sq() const { return Square((data >> 8) & 0xFF); }
    constexpr Square to_sq() const   { return Square(data & 0xFF); }
    constexpr MoveType type_of() const { return MoveType(data & (3 << 20)); }
    
    constexpr PieceType promotion_type() const { 
        return PieceType(((data >> 16) & 0xF) + KNIGHT); 
    }

    // 4PC specific: Extract victim square from upper bits for En Passant
    constexpr Square ep_victim_sq() const {
        return Square((data >> 22) & 0xFF);
    }

    constexpr bool is_ok() const { return none().data != data && null().data != data; }

    static constexpr Move null() { return Move(65); } // Placeholder
    static constexpr Move none() { return Move(0); }

    constexpr bool operator==(const Move& m) const { return data == m.data; }
    constexpr bool operator!=(const Move& m) const { return data != m.data; }
    constexpr explicit operator bool() const { return data != 0; }
    constexpr uint32_t raw() const { return data; }

   private:
    uint32_t data;
};

// ------------------------------------
//  Operators & Helpers
// ------------------------------------

#define ENABLE_INCR_OPERATORS_ON(T) \
    constexpr T& operator++(T& d) { return d = T(int(d) + 1); } \
    constexpr T& operator--(T& d) { return d = T(int(d) - 1); }

ENABLE_INCR_OPERATORS_ON(PieceType)
ENABLE_INCR_OPERATORS_ON(Square)
ENABLE_INCR_OPERATORS_ON(File)
ENABLE_INCR_OPERATORS_ON(Rank)

constexpr Direction operator+(Direction d1, Direction d2) { return Direction(int(d1) + int(d2)); }
constexpr Direction operator*(int i, Direction d) { return Direction(i * int(d)); }

constexpr Square  operator+(Square s, Direction d) { return Square(int(s) + int(d)); }
constexpr Square  operator-(Square s, Direction d) { return Square(int(s) - int(d)); }
constexpr Square& operator+=(Square& s, Direction d) { return s = s + d; }
constexpr Square& operator-=(Square& s, Direction d) { return s = s - d; }

// Next player: Red->Blue->Yellow->Green->Red
constexpr Color operator++(Color& c) { return c = Color((int(c) + 1) % 4); }

// Previous player
constexpr Color operator--(Color& c) { return c = Color((int(c) + 3) % 4); }

// Team logic
constexpr Team team_of(Color c) { return (c == RED || c == YELLOW) ? TEAM_RED_YELLOW : TEAM_BLUE_GREEN; }
constexpr Team operator~(Team t) { return Team(t ^ 1); }

constexpr Piece make_piece(Color c, PieceType pt) { return Piece((c << 3) + pt); }
constexpr PieceType type_of(Piece pc) { return PieceType(pc & 7); }
inline Color color_of(Piece pc) { return Color(pc >> 3); }

constexpr bool is_ok(Square s) { 
    // Rough bounds check, real check involves checking if square is dead corner
    return s >= 0 && s < SQUARE_NB; 
}

constexpr File file_of(Square s) { return File(s & 0xF); }
constexpr Rank rank_of(Square s) { return Rank(s >> 4); }
constexpr Square make_square(File f, Rank r) { return Square((r << 4) + f); }

// 4PC specific relative rank logic (Standard Chess has Rank 1 and 8).
// We'll implement specific relative logic in position.cpp or movegen.cpp
// as it depends on player orientation (NESW).

} // namespace Stockfish

#endif // TYPES_H_INCLUDED
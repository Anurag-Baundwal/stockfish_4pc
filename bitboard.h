#ifndef BITBOARD_H_INCLUDED
#define BITBOARD_H_INCLUDED

#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>
#include <string>

#include "types.h"
#include "FastUint256.h"

namespace Stockfish {

namespace Bitboards {

    void init();
    std::string pretty(const Bitboard& b);

} // namespace Bitboards

// ------------------------------
//  Global Bitboard Constants
// ------------------------------

// 16-wide grid specific masks (borders vs active board)
// Note: Actual legal squares are defined by LegalSquaresBB
extern Bitboard LegalSquaresBB;
extern Bitboard File0BB;  // First File (A/0) - used for wrapping checks
extern Bitboard File15BB; // Last File (P/15) - used for wrapping checks

// Lookup tables
extern uint8_t SquareDistance[SQUARE_NB][SQUARE_NB];
extern Bitboard LineBB[SQUARE_NB][SQUARE_NB];
extern Bitboard BetweenBB[SQUARE_NB][SQUARE_NB];
extern Bitboard PseudoAttacks[PIECE_TYPE_NB][SQUARE_NB];
extern Bitboard PawnAttacks[COLOR_NB][SQUARE_NB];

// ------------------------------
//  Basic Operations
// ------------------------------

constexpr Bitboard square_bb(Square s) {
    Bitboard b = Bitboard::zero();
    b.set_bit(s);
    return b;
}

inline Bitboard  operator&(const Bitboard& b, Square s) { return b & square_bb(s); }
inline Bitboard  operator|(const Bitboard& b, Square s) { return b | square_bb(s); }
inline Bitboard  operator^(const Bitboard& b, Square s) { return b ^ square_bb(s); }
inline Bitboard& operator|=(Bitboard& b, Square s) { return b |= square_bb(s); }
inline Bitboard& operator^=(Bitboard& b, Square s) { return b ^= square_bb(s); }

inline Bitboard operator&(Square s, const Bitboard& b) { return b & s; }
inline Bitboard operator|(Square s, const Bitboard& b) { return b | s; }
inline Bitboard operator^(Square s, const Bitboard& b) { return b ^ s; }

inline Bitboard operator|(Square s1, Square s2) { return square_bb(s1) | s2; }

inline bool more_than_one(const Bitboard& b) { 
    // b & (b - 1) is non-zero if more than one bit is set
    // FastUint256 subtraction and bitwise AND are efficient
    // Let's rely on popcount for correctness now, or explicit sub:
    return b.popcount() > 1; 
}

// ------------------------------
//  Bit Manipulation Wrappers
// ------------------------------

inline int popcount(const Bitboard& b) { return b.popcount(); }

inline Square lsb(const Bitboard& b) {
    assert(b);
    return Square(b.ctz());
}

inline Square msb(const Bitboard& b) {
    assert(b);
    return Square(255 - b.clz()); // 256-bit specific
}

inline Bitboard least_significant_square_bb(const Bitboard& b) {
    assert(b);
    return square_bb(lsb(b));
}

inline Square pop_lsb(Bitboard& b) {
    assert(b);
    const Square s = lsb(b);
    b.clear_bit(s);
    return s;
}

// ------------------------------
//  Geometry & Distance
// ------------------------------

inline int distance(Square x, Square y) {
    return SquareDistance[x][y];
}

inline Bitboard line_bb(Square s1, Square s2) {
    return LineBB[s1][s2];
}

inline Bitboard between_bb(Square s1, Square s2) {
    return BetweenBB[s1][s2];
}

// Moves a bitboard one step along direction D.
// 4PC Note: We must mask files to prevent wrapping around the 16x16 grid
// (e.g. moving East from File 15 to File 0 of next rank).
template<Direction D>
constexpr Bitboard shift(const Bitboard& b) {
    if constexpr (D == NORTH) return b << 16;
    if constexpr (D == SOUTH) return b >> 16;
    if constexpr (D == NORTH + NORTH) return b << 32;
    if constexpr (D == SOUTH + SOUTH) return b >> 32;
    
    if constexpr (D == EAST) return (b & ~File15BB) << 1;
    if constexpr (D == WEST) return (b & ~File0BB) >> 1;
    
    if constexpr (D == NORTH_EAST) return (b & ~File15BB) << 17;
    if constexpr (D == NORTH_WEST) return (b & ~File0BB) << 15;
    if constexpr (D == SOUTH_EAST) return (b & ~File15BB) >> 15;
    if constexpr (D == SOUTH_WEST) return (b & ~File0BB) >> 17;
    
    return Bitboard::zero();
}

// ------------------------------
//  Attacks
// ------------------------------

// Forward declaration of the magics/pext lookup
Bitboard get_rook_attacks(Square sq, const Bitboard& blockers);
Bitboard get_bishop_attacks(Square sq, const Bitboard& blockers);

template<PieceType Pt>
inline Bitboard attacks_bb(Square s, const Bitboard& occupied) {
    assert((Pt != PAWN) && (is_ok(s)));

    switch (Pt)
    {
    case BISHOP : return get_bishop_attacks(s, occupied);
    case ROOK   : return get_rook_attacks(s, occupied);
    case QUEEN  : return get_bishop_attacks(s, occupied) | get_rook_attacks(s, occupied);
    default     : return PseudoAttacks[Pt][s];
    }
}

// Non-template wrapper
inline Bitboard attacks_bb(PieceType pt, Square s, const Bitboard& occupied) {
    assert((pt != PAWN) && (is_ok(s)));
    switch (pt)
    {
    case BISHOP : return get_bishop_attacks(s, occupied);
    case ROOK   : return get_rook_attacks(s, occupied);
    case QUEEN  : return get_bishop_attacks(s, occupied) | get_rook_attacks(s, occupied);
    default     : return PseudoAttacks[pt][s];
    }
}

// Pawn attacks are direction/color specific
template<Color C>
inline Bitboard pawn_attacks_bb(const Bitboard& b) {
    // 4PC: Pawn attacks depend on color orientation.
    // Red (0) moves North (+16). Captures NW (+15), NE (+17).
    // Blue (1) moves East (+1). Captures NE (+17), SE (-15).
    // Yellow (2) moves South (-16). Captures SE (-15), SW (-17).
    // Green (3) moves West (-1). Captures SW (-17), NW (+15).
    
    // Note: We use the safe 'shift' template which handles edge wrapping logic internally.
    
    if constexpr (C == RED) {
        return shift<NORTH_WEST>(b) | shift<NORTH_EAST>(b);
    } 
    else if constexpr (C == BLUE) {
        return shift<NORTH_EAST>(b) | shift<SOUTH_EAST>(b);
    }
    else if constexpr (C == YELLOW) {
        return shift<SOUTH_EAST>(b) | shift<SOUTH_WEST>(b);
    }
    else if constexpr (C == GREEN) {
        return shift<SOUTH_WEST>(b) | shift<NORTH_WEST>(b);
    }
}

} // namespace Stockfish

#endif // BITBOARD_H_INCLUDED
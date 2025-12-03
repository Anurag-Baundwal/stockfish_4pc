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
    std::string pretty(Bitboard b);

} // namespace Bitboards

// ------------------------------
//  Global Bitboard Constants
// ------------------------------

// 16-wide grid specific masks (borders vs active board)
// Note: Actual legal squares are defined by LegalSquaresBB
extern Bitboard LegalSquaresBB; 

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

inline Bitboard  operator&(Bitboard b, Square s) { return b & square_bb(s); }
inline Bitboard  operator|(Bitboard b, Square s) { return b | square_bb(s); }
inline Bitboard  operator^(Bitboard b, Square s) { return b ^ square_bb(s); }
inline Bitboard& operator|=(Bitboard& b, Square s) { return b |= square_bb(s); }
inline Bitboard& operator^=(Bitboard& b, Square s) { return b ^= square_bb(s); }

inline Bitboard operator&(Square s, Bitboard b) { return b & s; }
inline Bitboard operator|(Square s, Bitboard b) { return b | s; }
inline Bitboard operator^(Square s, Bitboard b) { return b ^ s; }

inline Bitboard operator|(Square s1, Square s2) { return square_bb(s1) | s2; }

inline bool more_than_one(Bitboard b) { 
    // b & (b - 1) is non-zero if more than one bit is set
    // FastUint256 subtraction and bitwise AND are efficient
    Bitboard temp = b; 
    // We don't have b - 1 operator optimized for const refs in FastUint yet that returns temporary easily without copy
    // Let's rely on popcount for correctness now, or explicit sub:
    return b.popcount() > 1; 
}

// ------------------------------
//  Bit Manipulation Wrappers
// ------------------------------

inline int popcount(Bitboard b) { return b.popcount(); }

inline Square lsb(Bitboard b) {
    assert(b);
    return Square(b.ctz());
}

inline Square msb(Bitboard b) {
    assert(b);
    return Square(255 - b.clz()); // 256-bit specific
}

inline Bitboard least_significant_square_bb(Bitboard b) {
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

// ------------------------------
//  Attacks
// ------------------------------

// Forward declaration of the magics/pext lookup
Bitboard get_rook_attacks(Square sq, Bitboard blockers);
Bitboard get_bishop_attacks(Square sq, Bitboard blockers);

template<PieceType Pt>
inline Bitboard attacks_bb(Square s, Bitboard occupied) {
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
inline Bitboard attacks_bb(PieceType pt, Square s, Bitboard occupied) {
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
inline Bitboard pawn_attacks_bb(Bitboard b) {
    // 4PC: Pawn attacks depend on color orientation.
    // Red (0) moves North (-16). Captures NW (-17), NE (-15).
    // Blue (1) moves East (+1). Captures NE (-15), SE (+17).
    // Yellow (2) moves South (+16). Captures SE (+17), SW (+15).
    // Green (3) moves West (-1). Captures SW (+15), NW (-17).
    
    // Note: FastUint256 shifts handle the bit movement, but we must be careful 
    // about wrapping around board edges. kLegalSquares mask handles this implicitly mostly.
    
    if constexpr (C == RED) {
        // North-West (-17), North-East (-15)
        // Shifting RIGHT (>> 17, >> 15) because index 0 is top-left? 
        // Wait, standard mapping: A1=17 (bottom-left). North is +16.
        // Red is Bottom. Moves North (+16).
        // Captures: +16-1 (NW +15), +16+1 (NE +17).
        return (b << 15) | (b << 17);
    } 
    else if constexpr (C == BLUE) {
        // Blue is Left. Moves East (+1).
        // Captures: +1+16 (NE +17), +1-16 (SE -15).
        return (b << 17) | (b >> 15);
    }
    else if constexpr (C == YELLOW) {
        // Yellow is Top. Moves South (-16).
        // Captures: -16+1 (SE -15), -16-1 (SW -17).
        return (b >> 15) | (b >> 17);
    }
    else if constexpr (C == GREEN) {
        // Green is Right. Moves West (-1).
        // Captures: -1-16 (SW -17), -1+16 (NW +15).
        return (b >> 17) | (b << 15);
    }
}

} // namespace Stockfish

#endif // BITBOARD_H_INCLUDED
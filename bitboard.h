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
    Square s = lsb(b);
    b.limbs[s >> 6] &= b.limbs[s >> 6] - 1; 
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

// ------------------------------
//  Magic / PEXT Data Structures
// ------------------------------
struct PextEntry {
    Bitboard mask;
    uint32_t offset;
    uint8_t  shifts[4]; // precomputed: shifts[i] = popcount(mask.limbs[0..i-1])
};

extern PextEntry kRookHorizPext[SQUARE_NB];
extern PextEntry kRookVertPext[SQUARE_NB];
extern PextEntry kBishopDiagPext[SQUARE_NB];
extern PextEntry kBishopAntiDiagPext[SQUARE_NB];

extern const Bitboard* g_RookHorizAttacksRaw;
extern const Bitboard* g_RookVertAttacksRaw;
extern const Bitboard* g_BishopDiagAttacksRaw;
extern const Bitboard* g_BishopAntiDiagAttacksRaw;

enum RayDirection { D_NE, D_NW, D_SE, D_SW, D_N, D_E, D_S, D_W };
extern Bitboard RayAttacks[SQUARE_NB][8];

inline uint64_t pext_256(const Bitboard& source, const PextEntry& entry) {
    uint64_t result;
    result  =  pext(source.limbs[0], entry.mask.limbs[0]);
    result |= (pext(source.limbs[1], entry.mask.limbs[1]) << entry.shifts[1]);
    result |= (pext(source.limbs[2], entry.mask.limbs[2]) << entry.shifts[2]);
    result |= (pext(source.limbs[3], entry.mask.limbs[3]) << entry.shifts[3]);
    return result;
}

inline Bitboard get_ray_attack(int sq, RayDirection dir, const Bitboard& blockers) {
    Bitboard ray = RayAttacks[sq][dir];
    Bitboard b = ray & blockers;
    
    if (!b.is_zero()) {
        int blocker_idx;
        if (dir == D_N || dir == D_E || dir == D_NE || dir == D_NW) 
             blocker_idx = lsb(b); 
         else 
             blocker_idx = msb(b); 

        return ray & ~RayAttacks[blocker_idx][dir];
    }
    return ray;
}

inline Bitboard get_rook_attacks(Square sq, const Bitboard& blockers) {
    if constexpr (HasPext) {
        const PextEntry& h = kRookHorizPext[sq];
        const PextEntry& v = kRookVertPext[sq];
        return g_RookHorizAttacksRaw[h.offset + pext_256(blockers, h)] |
               g_RookVertAttacksRaw [v.offset + pext_256(blockers, v)];
    } else {
        return get_ray_attack(sq, D_E, blockers) | get_ray_attack(sq, D_W, blockers) |
               get_ray_attack(sq, D_N, blockers) | get_ray_attack(sq, D_S, blockers);
    }
}

inline Bitboard get_bishop_attacks(Square sq, const Bitboard& blockers) {
    if constexpr (HasPext) {
        const PextEntry& d = kBishopDiagPext[sq];
        const PextEntry& a = kBishopAntiDiagPext[sq];
        return g_BishopDiagAttacksRaw[d.offset + pext_256(blockers, d)] |
               g_BishopAntiDiagAttacksRaw[a.offset + pext_256(blockers, a)];
    } else {
        return get_ray_attack(sq, D_NE, blockers) | get_ray_attack(sq, D_SW, blockers) |
               get_ray_attack(sq, D_NW, blockers) | get_ray_attack(sq, D_SE, blockers);
    }
}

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
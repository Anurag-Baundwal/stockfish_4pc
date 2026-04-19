#ifndef BITBOARD_H_INCLUDED
#define BITBOARD_H_INCLUDED

#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>
#include <string>
#include <iostream>
#include <cstdlib>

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
    // If more than one 64-bit limb has data, we definitely have >1 bits.
    int populated_limbs = (b.limbs[0] != 0) + (b.limbs[1] != 0) + (b.limbs[2] != 0) + (b.limbs[3] != 0);
    if (populated_limbs > 1) return true;
    
    // Otherwise, squash them together and use the standard bit-clearing trick
    uint64_t l = b.limbs[0] | b.limbs[1] | b.limbs[2] | b.limbs[3];
    return (l & (l - 1)) != 0;
}

// ------------------------------
//  Bit Manipulation Wrappers
// ------------------------------

inline int popcount(const Bitboard& b) { return b.popcount(); }

#define lsb(b) lsb_impl(b, __FILE__, __LINE__)
#define msb(b) msb_impl(b, __FILE__, __LINE__)
#define least_significant_square_bb(b) least_significant_square_bb_impl(b, __FILE__, __LINE__)
#define pop_lsb(b) pop_lsb_impl(b, __FILE__, __LINE__)

inline Square lsb_impl(const Bitboard& b, const char* file, int line) {
    if (!b) {
        std::cerr << "Assertion failed: b is empty in lsb() at " << file << ":" << line << std::endl;
        std::abort();
    }
    return Square(b.ctz());
}

inline Square msb_impl(const Bitboard& b, const char* file, int line) {
    if (!b) {
        std::cerr << "Assertion failed: b is empty in msb() at " << file << ":" << line << std::endl;
        std::abort();
    }
    return Square(255 - b.clz()); // 256-bit specific
}

inline Bitboard least_significant_square_bb_impl(const Bitboard& b, const char* file, int line) {
    if (!b) {
        std::cerr << "Assertion failed: b is empty in least_significant_square_bb() at " << file << ":" << line << std::endl;
        std::abort();
    }
    return square_bb(lsb_impl(b, file, line));
}

inline Square pop_lsb_impl(Bitboard& b, const char* file, int line) {
    if (!b) {
        std::cerr << "Assertion failed: b is empty in pop_lsb() at " << file << ":" << line << std::endl;
        std::abort();
    }
#if defined(__BMI__) || defined(__GNUC__)
    // Instantly find and clear the lowest bit without recalculating indices
    if (b.limbs[0]) { int s = __builtin_ctzll(b.limbs[0]); b.limbs[0] &= b.limbs[0] - 1; return Square(s); }
    if (b.limbs[1]) { int s = __builtin_ctzll(b.limbs[1]); b.limbs[1] &= b.limbs[1] - 1; return Square(s + 64); }
    if (b.limbs[2]) { int s = __builtin_ctzll(b.limbs[2]); b.limbs[2] &= b.limbs[2] - 1; return Square(s + 128); }
    if (b.limbs[3]) { int s = __builtin_ctzll(b.limbs[3]); b.limbs[3] &= b.limbs[3] - 1; return Square(s + 192); }
#else
    const Square s = lsb_impl(b, file, line);
    b.clear_bit(s);
    return s;
#endif
    return SQ_NONE;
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
inline Bitboard shift(const Bitboard& b) {
    Bitboard res = Bitboard::zero();
    
    if constexpr (D == NORTH) { // << 16
        res.limbs[0] = b.limbs[0] << 16;
        res.limbs[1] = (b.limbs[1] << 16) | (b.limbs[0] >> 48);
        res.limbs[2] = (b.limbs[2] << 16) | (b.limbs[1] >> 48);
        res.limbs[3] = (b.limbs[3] << 16) | (b.limbs[2] >> 48);
        return res;
    }
    if constexpr (D == SOUTH) { // >> 16
        res.limbs[0] = (b.limbs[0] >> 16) | (b.limbs[1] << 48);
        res.limbs[1] = (b.limbs[1] >> 16) | (b.limbs[2] << 48);
        res.limbs[2] = (b.limbs[2] >> 16) | (b.limbs[3] << 48);
        res.limbs[3] = b.limbs[3] >> 16;
        return res;
    }
    if constexpr (D == NORTH + NORTH) { // << 32
        res.limbs[0] = b.limbs[0] << 32;
        res.limbs[1] = (b.limbs[1] << 32) | (b.limbs[0] >> 32);
        res.limbs[2] = (b.limbs[2] << 32) | (b.limbs[1] >> 32);
        res.limbs[3] = (b.limbs[3] << 32) | (b.limbs[2] >> 32);
        return res;
    }
    if constexpr (D == SOUTH + SOUTH) { // >> 32
        res.limbs[0] = (b.limbs[0] >> 32) | (b.limbs[1] << 32);
        res.limbs[1] = (b.limbs[1] >> 32) | (b.limbs[2] << 32);
        res.limbs[2] = (b.limbs[2] >> 32) | (b.limbs[3] << 32);
        res.limbs[3] = b.limbs[3] >> 32;
        return res;
    }

    // East/West movements require masking the board edges to prevent wrapping
    Bitboard m;
    if constexpr (D == EAST) { // << 1
        m = b & ~File15BB;
        res.limbs[0] = m.limbs[0] << 1;
        res.limbs[1] = (m.limbs[1] << 1) | (m.limbs[0] >> 63);
        res.limbs[2] = (m.limbs[2] << 1) | (m.limbs[1] >> 63);
        res.limbs[3] = (m.limbs[3] << 1) | (m.limbs[2] >> 63);
        return res;
    }
    if constexpr (D == WEST) { // >> 1
        m = b & ~File0BB;
        res.limbs[0] = (m.limbs[0] >> 1) | (m.limbs[1] << 63);
        res.limbs[1] = (m.limbs[1] >> 1) | (m.limbs[2] << 63);
        res.limbs[2] = (m.limbs[2] >> 1) | (m.limbs[3] << 63);
        res.limbs[3] = m.limbs[3] >> 1;
        return res;
    }
    if constexpr (D == NORTH_EAST) { // << 17
        m = b & ~File15BB;
        res.limbs[0] = m.limbs[0] << 17;
        res.limbs[1] = (m.limbs[1] << 17) | (m.limbs[0] >> 47);
        res.limbs[2] = (m.limbs[2] << 17) | (m.limbs[1] >> 47);
        res.limbs[3] = (m.limbs[3] << 17) | (m.limbs[2] >> 47);
        return res;
    }
    if constexpr (D == NORTH_WEST) { // << 15
        m = b & ~File0BB;
        res.limbs[0] = m.limbs[0] << 15;
        res.limbs[1] = (m.limbs[1] << 15) | (m.limbs[0] >> 49);
        res.limbs[2] = (m.limbs[2] << 15) | (m.limbs[1] >> 49);
        res.limbs[3] = (m.limbs[3] << 15) | (m.limbs[2] >> 49);
        return res;
    }
    if constexpr (D == SOUTH_EAST) { // >> 15
        m = b & ~File15BB;
        res.limbs[0] = (m.limbs[0] >> 15) | (m.limbs[1] << 49);
        res.limbs[1] = (m.limbs[1] >> 15) | (m.limbs[2] << 49);
        res.limbs[2] = (m.limbs[2] >> 15) | (m.limbs[3] << 49);
        res.limbs[3] = m.limbs[3] >> 15;
        return res;
    }
    if constexpr (D == SOUTH_WEST) { // >> 17
        m = b & ~File0BB;
        res.limbs[0] = (m.limbs[0] >> 17) | (m.limbs[1] << 47);
        res.limbs[1] = (m.limbs[1] >> 17) | (m.limbs[2] << 47);
        res.limbs[2] = (m.limbs[2] >> 17) | (m.limbs[3] << 47);
        res.limbs[3] = m.limbs[3] >> 17;
        return res;
    }

    return res;
}

// ----------------------------------------
//  Attacks & Magic / PEXT Data Structures
// ----------------------------------------
struct PextEntry {
    uint64_t mask[4];
    uint32_t offset;
    uint8_t shift[3]; // Precalculated shift offsets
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

// ------------------------------
//  Raycasting & PEXT Helpers
// ------------------------------

// Helper: 256-bit PEXT simulation using AVX2 64-bit PEXT (_pext_u64).
// Requires -mbmi2. This is used in the attack lookup hot-path if HasPext 
// is enabled. It iterates limbs but is faster than fallback raycasting.
inline uint64_t pext_256(const Bitboard& source, const PextEntry& entry) {
    uint64_t res = pext(source.limbs[0], entry.mask[0]);
    res |= pext(source.limbs[1], entry.mask[1]) << entry.shift[0];
    res |= pext(source.limbs[2], entry.mask[2]) << entry.shift[1];
    res |= pext(source.limbs[3], entry.mask[3]) << entry.shift[2];
    return res;
}

// Core Ray Casting Logic.
// This looks up the precomputed full ray, masks it with occupied squares,
// finds the first blocker, and masks off the part of the ray behind the blocker.
inline Bitboard get_ray_attack(int sq, RayDirection dir, const Bitboard& blockers) {
    Bitboard ray = RayAttacks[sq][dir];
    Bitboard b = ray & blockers;
    
    if (!b.is_zero()) {
        int blocker_idx;
        
        // Determine direction of index increase/decrease for LSB/MSB
        // North (+16), East (+1), NE (+17), NW (+15) -> Indices Increase -> LSB is first hit
        // South (-16), West (-1), SE (-15), SW (-17) -> Indices Decrease -> MSB is first hit
        if (dir == D_N || dir == D_E || dir == D_NE || dir == D_NW) 
            blocker_idx = lsb(b); // First blocker encountered going up
        else 
            blocker_idx = msb(b); // First blocker encountered going down (D_S, D_W, D_SE, D_SW)

        // Masking out the part of the ray starting from the blocker.
        // Stockfish standard: RayAttacks[sq] excludes sq.
        // So RayAttacks[blocker_idx] is the "tail" and excludes blocker_idx.
        // 'ray' (from sq) includes blocker_idx. 
        // ray & ~tail removes the tail, keeping the segment from sq to blocker_idx (inclusive).
        return ray & ~RayAttacks[blocker_idx][dir];
    }
    return ray;
}

// ------------------------------
//  Attacks
// ------------------------------

inline Bitboard get_rook_attacks(Square sq, const Bitboard& blockers) {
    if constexpr (HasPext) {
        const PextEntry& h = kRookHorizPext[sq];
        const PextEntry& v = kRookVertPext[sq];
        return g_RookHorizAttacksRaw[h.offset + pext_256(blockers, h)] |
               g_RookVertAttacksRaw[v.offset + pext_256(blockers, v)];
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
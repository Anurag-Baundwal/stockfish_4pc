/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Types Header
*/

#ifndef TYPES_H_INCLUDED
#define TYPES_H_INCLUDED

#include <cassert>
#include <cstdint>
#include <climits>
#include <algorithm>
#include <type_traits>
#include <iostream>
#include <string>

#include "FastUint256.h"

// Define macros for compilation switches if Makefile isn't used
#if defined(_MSC_VER)
    #pragma warning(disable: 4127)
    #pragma warning(disable: 4146)
    #pragma warning(disable: 4800)
#endif

// Detect PEXT support. Native PEXT is x86 BMI2-only; other targets use
// ray-casting rather than the PEXT lookup path.
#if defined(USE_PEXT) && defined(__BMI2__) && (defined(__i386__) || defined(__x86_64__))
    #include <immintrin.h>
    #define pext(b, m) _pext_u64(b, m)
    #define STOCKFISH_HAS_NATIVE_PEXT 1
#else
    #define STOCKFISH_HAS_NATIVE_PEXT 0
    inline uint64_t pext(uint64_t b, uint64_t m) {
        uint64_t res = 0;
        for (uint64_t bb = 1; m; bb <<= 1) {
            uint64_t lowest = m & -m;
            if (b & lowest)
                res |= bb;
            m &= m - 1;
        }
        return res;
    }
#endif

namespace Stockfish {

constexpr bool HasPext = STOCKFISH_HAS_NATIVE_PEXT;

// ------------------------------------
//  Basic Types & Constants
// ------------------------------------

// Use the 256-bit integer library for Bitboards
using Bitboard = my_math::FastUint256;

// For Zobrist hashing
using Key = uint64_t; 
using Depth = int;

constexpr int MAX_MOVES = 256;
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

    KING_SIDE       = RED_OO | BLUE_OO | YELLOW_OO | GREEN_OO,
    QUEEN_SIDE      = RED_OOO | BLUE_OOO | YELLOW_OOO | GREEN_OOO,

    ANY_CASTLING    = RED_CASTLING | BLUE_CASTLING | YELLOW_CASTLING | GREEN_CASTLING,
    CASTLING_RIGHT_NB = 256 // 8 bits used
};

// ------------------------------------
//  Search & Transposition Table
// ------------------------------------

enum Bound : uint8_t {
    BOUND_NONE,
    BOUND_UPPER,
    BOUND_LOWER,
    BOUND_EXACT = BOUND_UPPER | BOUND_LOWER
};

// Depth constants for TT and Quiescence search
constexpr Depth DEPTH_QS = 0;
constexpr Depth DEPTH_UNSEARCHED   = -2;
constexpr Depth DEPTH_ENTRY_OFFSET = -3;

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

constexpr Value VALUE_MATE_IN_MAX_PLY  =  VALUE_MATE - MAX_PLY;
constexpr Value VALUE_MATED_IN_MAX_PLY = -VALUE_MATE_IN_MAX_PLY;

constexpr Value mate_in(int ply) {
    return VALUE_MATE - ply;
}

constexpr Value mated_in(int ply) {
    return -VALUE_MATE + ply;
}

constexpr Value convert_mate_value(Value v, int ply) {
    return  v ==  VALUE_MATE ? mate_in(ply)
          : v == -VALUE_MATE ? mated_in(ply)
          : v;
}

constexpr bool is_valid(Value value) { return value != VALUE_NONE; }

constexpr bool is_win(Value value) {
    assert(is_valid(value));
    return value >= VALUE_MATE_IN_MAX_PLY;
}

constexpr bool is_loss(Value value) {
    assert(is_valid(value));
    return value <= VALUE_MATED_IN_MAX_PLY;
}

constexpr bool is_decisive(Value value) { return is_win(value) || is_loss(value); }

// HCE Material Values - Changed from constexpr to inline for tuning
inline Value PawnValueMg   = 127,   PawnValueEg   = 219;
inline Value KnightValueMg = 569,   KnightValueEg = 679;
inline Value BishopValueMg = 751,   BishopValueEg = 908;
inline Value RookValueMg   = 822,   RookValueEg   = 1418;
inline Value QueenValueMg  = 2361,  QueenValueEg  = 2721;

// Score enum enforces type safety when dealing with MiddleGame/EndGame pairs packed into an int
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

constexpr Score operator+(Score s1, Score s2) { return Score(int(s1) + int(s2)); }
constexpr Score operator-(Score s1, Score s2) { return Score(int(s1) - int(s2)); }
constexpr Score operator*(int i, Score s) { return Score(i * int(s)); }
constexpr Score operator*(Score s, int i) { return Score(int(s) * i); }
constexpr Score operator/(Score s, int i) { return Score(int(s) / i); }
constexpr Score operator-(Score s) { return Score(-int(s)); }
inline Score& operator+=(Score& s1, Score s2) { return s1 = s1 + s2; }
inline Score& operator-=(Score& s1, Score s2) { return s1 = s1 - s2; }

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

// Changed to inline so SPSA tuner can overwrite it via the update function below
inline Value PieceValue[PIECE_NB] = {
    // Red (Indices 0-7)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO,
    // Blue (Indices 8-15)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO,
    // Yellow (Indices 16-23)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO,
    // Green (Indices 24-31)
    VALUE_ZERO, PawnValueMg, KnightValueMg, BishopValueMg, RookValueMg, QueenValueMg, VALUE_ZERO, VALUE_ZERO
};

// This function syncs the main piece array whenever the tuner modifies the base material values
inline void update_piece_values() {
    PieceValue[R_PAWN]   = PieceValue[B_PAWN]   = PieceValue[Y_PAWN]   = PieceValue[G_PAWN]   = PawnValueMg;
    PieceValue[R_KNIGHT] = PieceValue[B_KNIGHT] = PieceValue[Y_KNIGHT] = PieceValue[G_KNIGHT] = KnightValueMg;
    PieceValue[R_BISHOP] = PieceValue[B_BISHOP] = PieceValue[Y_BISHOP] = PieceValue[G_BISHOP] = BishopValueMg;
    PieceValue[R_ROOK]   = PieceValue[B_ROOK]   = PieceValue[Y_ROOK]   = PieceValue[G_ROOK]   = RookValueMg;
    PieceValue[R_QUEEN]  = PieceValue[B_QUEEN]  = PieceValue[Y_QUEEN]  = PieceValue[G_QUEEN]  = QueenValueMg;
}

// ------------------------------------
//  Squares & Board Layout
// ------------------------------------
// 16x16 Grid. Active board is 14x14 centered. Indices 0-255.
// Index = Rank * 16 + File.

enum Square : int {
    SQ_A1 = 17, SQ_B1, SQ_C1, SQ_D1, SQ_E1, SQ_F1, SQ_G1, SQ_H1, SQ_I1, SQ_J1, SQ_K1, SQ_L1, SQ_M1, SQ_N1,
    SQ_A2 = 33, SQ_B2, SQ_C2, SQ_D2, SQ_E2, SQ_F2, SQ_G2, SQ_H2, SQ_I2, SQ_J2, SQ_K2, SQ_L2, SQ_M2, SQ_N2,
    SQ_A3 = 49, SQ_B3, SQ_C3, SQ_D3, SQ_E3, SQ_F3, SQ_G3, SQ_H3, SQ_I3, SQ_J3, SQ_K3, SQ_L3, SQ_M3, SQ_N3,
    SQ_A4 = 65, SQ_B4, SQ_C4, SQ_D4, SQ_E4, SQ_F4, SQ_G4, SQ_H4, SQ_I4, SQ_J4, SQ_K4, SQ_L4, SQ_M4, SQ_N4,
    SQ_A5 = 81, SQ_B5, SQ_C5, SQ_D5, SQ_E5, SQ_F5, SQ_G5, SQ_H5, SQ_I5, SQ_J5, SQ_K5, SQ_L5, SQ_M5, SQ_N5,
    SQ_A6 = 97, SQ_B6, SQ_C6, SQ_D6, SQ_E6, SQ_F6, SQ_G6, SQ_H6, SQ_I6, SQ_J6, SQ_K6, SQ_L6, SQ_M6, SQ_N6,
    SQ_A7 = 113, SQ_B7, SQ_C7, SQ_D7, SQ_E7, SQ_F7, SQ_G7, SQ_H7, SQ_I7, SQ_J7, SQ_K7, SQ_L7, SQ_M7, SQ_N7,
    SQ_A8 = 129, SQ_B8, SQ_C8, SQ_D8, SQ_E8, SQ_F8, SQ_G8, SQ_H8, SQ_I8, SQ_J8, SQ_K8, SQ_L8, SQ_M8, SQ_N8,
    SQ_A9 = 145, SQ_B9, SQ_C9, SQ_D9, SQ_E9, SQ_F9, SQ_G9, SQ_H9, SQ_I9, SQ_J9, SQ_K9, SQ_L9, SQ_M9, SQ_N9,
    SQ_A10 = 161, SQ_B10, SQ_C10, SQ_D10, SQ_E10, SQ_F10, SQ_G10, SQ_H10, SQ_I10, SQ_J10, SQ_K10, SQ_L10, SQ_M10, SQ_N10,
    SQ_A11 = 177, SQ_B11, SQ_C11, SQ_D11, SQ_E11, SQ_F11, SQ_G11, SQ_H11, SQ_I11, SQ_J11, SQ_K11, SQ_L11, SQ_M11, SQ_N11,
    SQ_A12 = 193, SQ_B12, SQ_C12, SQ_D12, SQ_E12, SQ_F12, SQ_G12, SQ_H12, SQ_I12, SQ_J12, SQ_K12, SQ_L12, SQ_M12, SQ_N12,
    SQ_A13 = 209, SQ_B13, SQ_C13, SQ_D13, SQ_E13, SQ_F13, SQ_G13, SQ_H13, SQ_I13, SQ_J13, SQ_K13, SQ_L13, SQ_M13, SQ_N13,
    SQ_A14 = 225, SQ_B14, SQ_C14, SQ_D14, SQ_E14, SQ_F14, SQ_G14, SQ_H14, SQ_I14, SQ_J14, SQ_K14, SQ_L14, SQ_M14, SQ_N14,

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
// 16-19: Promotion Piece Type (4 bits)
//        0 = NO_PIECE_TYPE = not a promotion
//        Non-zero = PieceType of the promotion piece (KNIGHT=2..QUEEN=5)
//        This field is valid for both PROMOTION and EN_PASSANT move types,
//        enabling EP-promotion combos.
// 20-21: MoveType flags (2 bits)
// 22-31: Unused/Reserved
class Move {
   public:
    Move() = default;
    constexpr explicit Move(uint32_t d) : data(d) {}

    constexpr Move(Square from, Square to) : data((from << 8) | to) {}

    // pt defaults to NO_PIECE_TYPE (0) so non-promotion moves store 0 in bits 16-19.
    // Both PROMOTION and EN_PASSANT moves may carry a non-zero pt.
    template<MoveType T>
    static constexpr Move make(Square from, Square to, PieceType pt = NO_PIECE_TYPE) {
        return Move(T + (pt << 16) + (from << 8) + to);
    }

    constexpr Square from_sq()        const { return Square((data >> 8) & 0xFF); }
    constexpr Square to_sq()          const { return Square(data & 0xFF); }
    constexpr MoveType type_of()      const { return MoveType(data & (3 << 20)); }

    // Returns the promotion piece type, or NO_PIECE_TYPE (0) if not a promotion.
    // Valid for both PROMOTION and EN_PASSANT move types.
    constexpr PieceType promotion_type() const {
        return PieceType((data >> 16) & 0xF);
    }

    // True if this move results in a pawn promotion (regardless of whether
    // it is also an en passant capture). Prefer this over checking
    // type_of() == PROMOTION so that EP-promotion combos are covered.
    constexpr bool is_promotion() const {
        return (data >> 16) & 0xF;
    }

    constexpr bool is_ok() const { return none().data != data && null().data != data; }

    static constexpr Move null() { return Move(257); }
    static constexpr Move none() { return Move(0); }

    constexpr bool operator==(const Move& m) const { return data == m.data; }
    constexpr bool operator!=(const Move& m) const { return data != m.data; }
    constexpr explicit operator bool() const { return data != 0; }
    constexpr uint32_t raw() const { return data; }

    struct MoveHash {
        std::size_t operator()(const Move& m) const {
            return m.data * 6364136223846793005ULL + 1442695040888963407ULL;
        }
    };

   protected:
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

#undef ENABLE_INCR_OPERATORS_ON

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

// 256-bit mask representing all legal squares on the 16x16 board.
// Broken down into 4 x 64-bit limbs.
constexpr uint64_t IsOkMask[4] = {
    0x0FF00FF00FF00000ULL, // Ranks 0-3  (Rank 0 is dead, 1-3 have files 4-11)
    0x7FFE7FFE7FFE7FFEULL, // Ranks 4-7  (Files 1-14 are active)
    0x7FFE7FFE7FFE7FFEULL, // Ranks 8-11 (Files 1-14 are active)
    0x00000FF00FF00FF0ULL  // Ranks 12-15(Rank 15 is dead, 12-14 have files 4-11)
};

constexpr bool is_ok(Square s) { 
    // 1. Cast to unsigned ensures SQ_NONE (256) or negatives return false.
    // 2. We shift by 6 (divide by 64) to find the limb, and bitwise AND the remainder.
    return static_cast<unsigned>(s) < 256 && (IsOkMask[s >> 6] & (1ULL << (s & 63)));
}

constexpr File file_of(Square s) { return File(s & 0xF); }
constexpr Rank rank_of(Square s) { return Rank(s >> 4); }
constexpr Square make_square(File f, Rank r) { return Square((r << 4) + f); }

// 4PC Pawn Direction Logic
constexpr Direction pawn_push(Color c) {
    // RED (Player 0) moves North (+16)
    // BLUE (Player 1) moves East (+1)
    // YELLOW (Player 2) moves South (-16)
    // GREEN (Player 3) moves West (-1)
    return c == RED ? NORTH : c == BLUE ? EAST : c == YELLOW ? SOUTH : WEST;
}

// 4PC Relative Rank Helper (Crucial for Evaluation)
constexpr Rank relative_rank(Color c, Square s) {
    // Returns how far 's' is from the player's back rank (0-based relative)
    // Red (South): Rank 1 is back. relative = rank - 1.
    // Yellow (North): Rank 14 is back. relative = 14 - rank.
    // Blue (West): File 1 is back. relative = file - 1.
    // Green (East): File 14 is back. relative = 14 - file.
    if (c == RED) return Rank(rank_of(s) - 1);
    if (c == YELLOW) return Rank(14 - rank_of(s));
    if (c == BLUE) return Rank(file_of(s) - 1);
    return Rank(14 - file_of(s)); 
}

constexpr Rank relative_rank(Color c, Rank r) {
    // Only valid for Red/Yellow standard ranks (fallback for templated logic)
    if (c == RED) return Rank(r - 1);
    if (c == YELLOW) return Rank(14 - r);
    return r; 
}

constexpr File relative_file(Color c, Square s) {
    if (c == RED) return File(file_of(s) - 1);
    if (c == YELLOW) return File(14 - file_of(s));
    if (c == BLUE) return File(14 - rank_of(s));
    return File(rank_of(s) - 1);
}

// ------------------------------------
//  IO & Printing
// ------------------------------------

inline std::ostream& operator<<(std::ostream& os, Square s) {
    if (!is_ok(s) && s != SQ_NONE) return os << "inv";
    if (s == SQ_NONE) return os << "-";
    char f = 'a' + file_of(s) - 1;
    int r = rank_of(s);
    return os << f << r;
}

inline std::ostream& operator<<(std::ostream& os, Move m) {
    if (m == Move::none()) return os << "(none)";
    if (m == Move::null()) return os << "0000";

    os << m.from_sq() << m.to_sq();

    // Print promotion suffix for any move carrying a promotion piece type,
    // including EN_PASSANT moves that also promote.
    if (m.is_promotion()) {
        const char promoChar[] = {' ', ' ', 'n', 'b', 'r', 'q', 'k'};
        PieceType pt = m.promotion_type();
        if (pt >= KNIGHT && pt <= KING)
            os << promoChar[pt];
    }
    return os;
}

}  // namespace Stockfish

#endif  // TYPES_H_INCLUDED

#include "tune.h"  // Global visibility to tuning setup

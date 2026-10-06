/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Packed Sfen and NNUEDAT2 Binary Record Definitions
*/

#ifndef TOOLS_PACKED_SFEN_H_INCLUDED
#define TOOLS_PACKED_SFEN_H_INCLUDED

#include <cassert>
#include <cstdint>
#include <vector>

#include "../position.h"
#include "../types.h"

namespace Stockfish::Tools {

constexpr size_t   DENSE_SQUARE_NB  = 160;
constexpr uint64_t NNUEDAT2_SCHEMA  = 0x4650434654303031ULL; // ASCII: "FPCFT001"

#pragma pack(push, 1)

// 32-byte header for NNUEDAT2 binary shard files
struct BinHeader {
    char     magic[8];   // "NNUEDAT2"
    uint64_t count;      // Total record count in payload
    uint64_t schema;     // 0x4650434654303031ULL
    uint64_t checksum;   // 64-bit FNV-1a checksum of the payload
};

// 188-byte record per training position, matching nnue-pytorch-4pc exactly
struct PackedSfenValue {
    uint8_t  board[DENSE_SQUARE_NB]; // 0 = empty, 1..6 Red, 7..12 Blue, 13..18 Yellow, 19..24 Green
    uint8_t  side;                   // 0 = RED, 1 = BLUE, 2 = YELLOW, 3 = GREEN
    int8_t   game_result;            // +1 (team win), -1 (team loss), 0 (draw)
    uint16_t flags;                  // bit 0: isCapture, bit 1: inCheck
    int32_t  score;                  // Search evaluation in centipawns
    uint32_t gamePly;                // Game ply
    uint64_t gameId;                 // Unique game ID
    uint16_t move_from;              // Dense square 0..159 (0xFFFF if none)
    uint16_t move_to;                // Dense square 0..159 (0xFFFF if none)
    uint32_t move_promo;             // Promotion piece type (0 if none)
};

#pragma pack(pop)

static_assert(sizeof(BinHeader) == 32, "BinHeader must be 32 bytes");
static_assert(sizeof(PackedSfenValue) == 188, "PackedSfenValue must be 188 bytes");

using PSVector = std::vector<PackedSfenValue>;

// Map 16x16 Square to the 160-square dense index (0..159)
inline uint16_t square_to_dense(Square s) {
    if (s == SQ_NONE || !is_ok(s))
        return static_cast<uint16_t>(0xFFFF);

    int f = int(file_of(s)) - 1; // 0..13
    int r = int(rank_of(s)) - 1; // 0..13

    if (r < 3)
        return static_cast<uint16_t>(r * 8 + (f - 3));
    if (r < 11)
        return static_cast<uint16_t>(24 + (r - 3) * 14 + f);
    return static_cast<uint16_t>(136 + (r - 11) * 8 + (f - 3));
}

// Map 160 dense index (0..159) back to 16x16 Square
inline Square dense_to_square(uint16_t dense) {
    assert(dense < DENSE_SQUARE_NB);
    int f = 0, r = 0;
    if (dense < 24)
    {
        r = dense / 8;
        f = (dense % 8) + 3;
    }
    else if (dense < 136)
    {
        int d = dense - 24;
        r = (d / 14) + 3;
        f = d % 14;
    }
    else
    {
        int d = dense - 136;
        r = (d / 8) + 11;
        f = (d % 8) + 3;
    }
    return make_square(File(f + 1), Rank(r + 1));
}

inline uint8_t piece_to_dense(Piece pc) {
    if (pc == NO_PIECE)
        return 0;
    Color     c  = color_of(pc);
    PieceType pt = type_of(pc);
    assert(pt >= PAWN && pt <= KING);
    assert(c >= RED && c <= GREEN);
    return static_cast<uint8_t>(c * 6 + pt);
}

inline Piece dense_to_piece(uint8_t dense) {
    if (dense == 0 || dense > 24)
        return NO_PIECE;
    int idx = dense - 1;
    Color     c  = Color(idx / 6);
    PieceType pt = PieceType((idx % 6) + 1);
    return make_piece(c, pt);
}

// Serializes a Position and search evaluation into a PackedSfenValue record
inline void pack_into_sfen(const Position& pos,
                           Move            bestMove,
                           int32_t         score,
                           uint64_t        gameId,
                           PackedSfenValue& psv) {
    for (size_t i = 0; i < DENSE_SQUARE_NB; ++i)
    {
        Square s = dense_to_square(uint16_t(i));
        psv.board[i] = piece_to_dense(pos.piece_on(s));
    }

    psv.side        = static_cast<uint8_t>(pos.side_to_move());
    psv.game_result = 0; // Assigned upon game termination
    psv.score       = score;
    psv.gamePly     = static_cast<uint32_t>(pos.game_ply());
    psv.gameId      = gameId;

    uint16_t flags = 0;
    if (bestMove.is_ok() && pos.capture(bestMove))
        flags |= 1;
    if (pos.checkers())
        flags |= 2;
    psv.flags = flags;

    if (bestMove.is_ok())
    {
        psv.move_from  = square_to_dense(bestMove.from_sq());
        psv.move_to    = square_to_dense(bestMove.to_sq());
        psv.move_promo = bestMove.is_promotion() ? static_cast<uint32_t>(bestMove.promotion_type()) : 0;
    }
    else
    {
        psv.move_from  = 0xFFFF;
        psv.move_to    = 0xFFFF;
        psv.move_promo = 0;
    }
}

} // namespace Stockfish::Tools

#endif // TOOLS_PACKED_SFEN_H_INCLUDED

#ifndef _PACKED_SFEN_H_
#define _PACKED_SFEN_H_

#include <vector>
#include <cstdint>

namespace Stockfish::Tools {

    // packed sfen
    // One byte for each of the 160 squares, then the side to move. (see sfen_packer.cpp)
    struct PackedSfen { std::uint8_t data[161]; };

    // packed move
    // The squares in the order of the packed sfen, and the promotion piece type.
    struct PackedMove { std::uint16_t from, to; std::uint32_t promotion; };

    // packed state
    // What the board does not show: castling rights, en passant squares and rule 50.
    // With them a position can be set up exactly, for example to rescore it.
    // The network does not use them. (see sfen_packer.cpp)
#pragma pack(push, 1)
    struct PackedState
    {
        // The CastlingRights bits, bit 0 RED_OO to bit 7 GREEN_OOO.
        std::uint8_t castling;

        // The en passant square of each color (Red, Blue, Yellow, Green),
        // in the order of the squares of the packed sfen. 255 if there is none.
        std::uint8_t enPassant[4];

        // Plies since the last capture or pawn move.
        std::uint16_t rule50;

        // Always 0.
        std::uint8_t padding;
    };
#pragma pack(pop)

    static_assert(sizeof(PackedState) == 8);

    // Structure in which PackedSfen and evaluation value are integrated
    // If you write different contents for each option, it will be a problem when reusing the teacher game
    // For the time being, write all the following members regardless of the options.
    // The members are in the order of the entries of the NNUEDAT3 files read by nnue-pytorch-4pc.
#pragma pack(push, 1)
    struct PackedSfenValue
    {
        // phase
        PackedSfen sfen;

        // 1 if the team of the player on this side ultimately wins the game. -1 if it is losing.
        // 0 if a draw is reached.
        // The draw is in the teacher position generation command gensfen,
        // Only write if LEARN_GENSFEN_DRAW_RESULT is enabled.
        std::int8_t game_result;

        // Bit 0 is set if the PV first move is a capture, bit 1 if the side to move is in check.
        // The trainer uses them to skip such positions.
        std::uint16_t flags;

        // Evaluation value returned from Search::Worker::search()
        std::int32_t score;

        // Trouble of the phase from the initial phase.
        std::uint32_t gamePly;

        // The game this phase is taken from.
        std::uint64_t gameId;

        // PV first move
        // Used when finding the match rate with the teacher
        PackedMove move;

        // Castling rights, en passant squares and rule 50
        PackedState state;

        // 161 + 1 + 2 + 4 + 4 + 8 + 8 + 8 = 196bytes
    };
#pragma pack(pop)

    // When exchanging the file that wrote the teacher aspect with other people
    // Because this structure size is not fixed, pack it so that it is 196 bytes in any environment.
    static_assert(sizeof(PackedSfenValue) == 196);

    // Phase array: PSVector stands for packed sfen vector.
    using PSVector = std::vector<PackedSfenValue>;
}
#endif

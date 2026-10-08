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

    // Structure in which PackedSfen and evaluation value are integrated
    // If you write different contents for each option, it will be a problem when reusing the teacher game
    // For the time being, write all the following members regardless of the options.
    // The members are in the order of the entries of the NNUEDAT2 files read by nnue-pytorch-4pc.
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

        // 161 + 1 + 2 + 4 + 4 + 8 + 8 = 188bytes
    };
#pragma pack(pop)

    // When exchanging the file that wrote the teacher aspect with other people
    // Because this structure size is not fixed, pack it so that it is 188 bytes in any environment.
    static_assert(sizeof(PackedSfenValue) == 188);

    // Phase array: PSVector stands for packed sfen vector.
    using PSVector = std::vector<PackedSfenValue>;
}
#endif

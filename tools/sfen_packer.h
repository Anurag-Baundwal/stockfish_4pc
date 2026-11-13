#ifndef _SFEN_PACKER_H_
#define _SFEN_PACKER_H_

#include "../types.h"

#include "packed_sfen.h"

#include <cstdint>

namespace Stockfish {
    class Position;
}

namespace Stockfish::Tools {

    PackedSfen sfen_pack(const Position& pos);
    PackedMove move_pack(Move move);
    PackedState state_pack(const Position& pos);
}

#endif

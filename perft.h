/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Perft Header
*/

#ifndef PERFT_H_INCLUDED
#define PERFT_H_INCLUDED

#include <cstdint>

#include "misc.h"
#include "movegen.h"
#include "position.h"
#include "types.h"

namespace Stockfish::Benchmark {

// Utility to verify move generation. All the leaf nodes up
// to the given depth are generated and counted, and the sum is returned.
template<bool Root>
uint64_t perft(Position& pos, Depth depth) {
    StateInfo st;
    uint64_t cnt, nodes = 0;

    const bool leaf = (depth == 2);

    for (const auto& m : MoveList<LEGAL>(pos)) {
        if (Root && depth <= 1) {
            cnt = 1;
            nodes++;
        } else {
            pos.do_move(m, st);

            // --- HASH VERIFICATION ---
            assert(pos.check_hash() && "Zobrist Hash incrementally updated incorrectly!");

            cnt = leaf ? MoveList<LEGAL>(pos).size() : perft<false>(pos, depth - 1);
            nodes += cnt;
            pos.undo_move(m);
        }

        if (Root)
            sync_cout << m << ": " << cnt << sync_endl;
    }
    return nodes;
}

} // namespace Stockfish::Benchmark

#endif // PERFT_H_INCLUDED
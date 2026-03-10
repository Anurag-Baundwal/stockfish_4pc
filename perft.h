#ifndef PERFT_H_INCLUDED
#define PERFT_H_INCLUDED

#include <cstdint>
#include <string>

#include "movegen.h"
#include "position.h"
#include "types.h"
#include "misc.h"

namespace Stockfish::Benchmark {

// Utility to verify move generation. All the leaf nodes up
// to the given depth are generated and counted, and the sum is returned.
template<bool Root>
uint64_t perft(Position& pos, Depth depth) {
    StateInfo st;
    uint64_t cnt, nodes = 0;
    
    // Bulk counting optimization: if we are 1 depth away from the leaf, 
    // we can just count the size of the legal move list instead of executing the moves.
    const bool leaf = (depth == 2);

    for (const auto& m : MoveList<LEGAL>(pos)) {
        if (Root && depth <= 1) {
            cnt = 1;
            nodes++;
        } else {
            pos.do_move(m, st);
            cnt = leaf ? MoveList<LEGAL>(pos).size() : perft<false>(pos, depth - 1);
            nodes += cnt;
            pos.undo_move(m);
        }
        
        if (Root) {
            sync_cout << m << ": " << cnt << sync_endl;
        }
    }
    return nodes;
}

inline uint64_t perft(const std::string& fen, Depth depth) {
    StateInfo st;
    Position p;
    p.set(fen, &st);

    return perft<true>(p, depth);
}

} // namespace Stockfish::Benchmark

#endif // PERFT_H_INCLUDED
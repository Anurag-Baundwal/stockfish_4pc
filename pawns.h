/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Pawn Structure Evaluation Header
*/

#ifndef PAWNS_H_INCLUDED
#define PAWNS_H_INCLUDED

#include <cstdint>
#include <vector>

#include "types.h"

namespace Stockfish {

class Position;

namespace Pawns {

// Pawns::Entry contains the pawn structure scores of the four colors for a
// pawn configuration, keyed by the position's pawn key.
struct Entry {
    Score pawn_score(Color c) const { return scores[c]; }

    Key   key;
    Score scores[COLOR_NB];
};

// Each search thread has its own pawn hash table
class Table {
   public:
    Entry* operator[](Key key) { return &entries[uint32_t(key) & (Size - 1)]; }

   private:
    static constexpr int Size = 16384;
    std::vector<Entry>   entries = std::vector<Entry>(Size);
};

Entry* probe(const Position& pos, Table& table);

} // namespace Pawns
} // namespace Stockfish

#endif // PAWNS_H_INCLUDED

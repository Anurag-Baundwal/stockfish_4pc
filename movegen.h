/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Movegen Header
*/

#ifndef MOVEGEN_H_INCLUDED
#define MOVEGEN_H_INCLUDED

#include "types.h"

namespace Stockfish {

class Position;

enum GenType {
    CAPTURES,
    QUIETS,
    EVASIONS,
    NON_EVASIONS,
    LEGAL
};

struct ExtMove : public Move {
    int value; // For sorting (history/SEE)
    void operator=(Move m) { data = m.raw(); }
    operator float() const = delete;
};

inline bool operator<(const ExtMove& f, const ExtMove& s) { return f.value < s.value; }

template<GenType Type>
ExtMove* generate(const Position& pos, ExtMove* moveList);

// The move list wrapper
template<GenType T>
struct MoveList {
    explicit MoveList(const Position& pos) : last(generate<T>(pos, moveList)) {}
    const ExtMove* begin() const { return moveList; }
    const ExtMove* end() const { return last; }
    size_t size() const { return last - moveList; }
    bool contains(Move move) const { return std::find(begin(), end(), move) != end(); }

    // returns the i th element
    const ExtMove at(size_t i) const {
        assert(i < size());
        return begin()[i];
    }

   private:
    ExtMove moveList[MAX_MOVES], *last;
};

} // namespace Stockfish

#endif // MOVEGEN_H_INCLUDED
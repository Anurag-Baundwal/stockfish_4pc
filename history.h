/*
  Stockfish 4PC - History Header
*/

#ifndef HISTORY_H_INCLUDED
#define HISTORY_H_INCLUDED

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <vector>

#include "misc.h"
#include "position.h"
#include "types.h"

namespace Stockfish {

constexpr int MOVE_HISTORY_SIZE        = 65536;
constexpr int LOW_PLY_HISTORY_SIZE     = 10;

// StatsEntry is the container of various numerical statistics. We use a class
// instead of a naked value to directly call history update operator<<() on
// the entry. The first template parameter T is the base type of the array,
// and the second template parameter D limits the range of updates in [-D, D]
// when we update values with the << operator
template<typename T, int D, bool Atomic = false>
struct StatsEntry {
    static_assert(std::is_arithmetic_v<T>, "Not an arithmetic type");

   private:
    std::conditional_t<Atomic, std::atomic<T>, T> entry;

   public:
    void operator=(const T& v) {
        if constexpr (Atomic)
            entry.store(v, std::memory_order_relaxed);
        else
            entry = v;
    }

    operator T() const {
        if constexpr (Atomic)
            return entry.load(std::memory_order_relaxed);
        else
            return entry;
    }

    void operator<<(int bonus) {
        // Make sure that bonus is in range [-D, D]
        int clampedBonus = std::clamp(bonus, -D, D);
        T   val          = *this;
        *this            = val + clampedBonus - val * std::abs(clampedBonus) / D;

        assert(std::abs(T(*this)) <= D);
    }
};

template<typename T, int D, std::size_t... Sizes>
using Stats = MultiArray<StatsEntry<T, D>, Sizes...>;

// ButterflyHistory records how often quiet moves have been successful or unsuccessful
using ButterflyHistory = Stats<std::int16_t, 7183, COLOR_NB, MOVE_HISTORY_SIZE>;

// LowPlyHistory is addressed by ply and move's from and to squares, used
// to improve move ordering near the root
using LowPlyHistory = Stats<std::int16_t, 7183, LOW_PLY_HISTORY_SIZE, MOVE_HISTORY_SIZE>;

// CapturePieceToHistory is addressed by a move's [moved piece][to][captured piece type]
using CapturePieceToHistory = Stats<std::int16_t, 10692, PIECE_NB, SQUARE_NB, PIECE_TYPE_NB>;

constexpr int DENSE_PIECE_NB = 13; // 1 sentinel (index 0) + 12 valid pieces

// Compresses a 4PC Piece into a 1-12 index for continuation history.
// Index 0 is reserved as a sentinel for null moves; valid pieces map to 1-12
// using the formula: 1 + (team * 6) + (piece_type - PAWN)
inline int dense_piece(Piece pc) {
    return 1 + (team_of(color_of(pc)) * 6) + (type_of(pc) - PAWN);
}

// PieceToHistory is addressed by a move's [dense piece][to]
using PieceToHistory = Stats<std::int16_t, 30000, DENSE_PIECE_NB, SQUARE_NB>;

// ContinuationHistory is the combined history of a given pair of moves, usually
// the current one given a previous one. The nested history table is based on
// PieceToHistory instead of ButterflyBoards.
using ContinuationHistory = MultiArray<PieceToHistory, DENSE_PIECE_NB, SQUARE_NB>;

}  // namespace Stockfish

#endif  // HISTORY_H_INCLUDED
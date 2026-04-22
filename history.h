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

constexpr int PAWN_HISTORY_BASE_SIZE   = 8192;    
constexpr int MOVE_HISTORY_SIZE        = 65536;
constexpr int LOW_PLY_HISTORY_SIZE     = 5;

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

enum StatsType {
    NoCaptures,
    Captures
};

template<typename T, int D, std::size_t... Sizes>
using Stats = MultiArray<StatsEntry<T, D>, Sizes...>;

template<typename T, int D, std::size_t... Sizes>
using AtomicStats = MultiArray<StatsEntry<T, D, true>, Sizes...>;

// DynStats is a dynamically sized array of Stats, used for thread-shared histories
template<typename T, int SizeMultiplier>
struct DynStats {
    explicit DynStats(size_t s) {
        size = s * SizeMultiplier;
        data = std::make_unique<T[]>(size);
    }
    
    // Sets all values in the range to 0
    void clear_range(int value, size_t threadIdx, size_t totalThreads) {
        size_t start = uint64_t(threadIdx) * size / totalThreads;
        assert(start < size);
        size_t end = threadIdx + 1 == totalThreads ? size : uint64_t(threadIdx + 1) * size / totalThreads;

        while (start < end)
            data[start++].fill(value);
    }

    size_t get_size() const { return size; }
    T&     operator[](size_t index) { return data[index]; }
    const T& operator[](size_t index) const { return data[index]; }

   private:
    size_t size;
    std::unique_ptr<T[]> data;
};

// ButterflyHistory records how often quiet moves have been successful or unsuccessful
using ButterflyHistory = Stats<std::int16_t, 7183, COLOR_NB, MOVE_HISTORY_SIZE>;

// LowPlyHistory is used to improve move ordering near the root
using LowPlyHistory = Stats<std::int16_t, 7183, LOW_PLY_HISTORY_SIZE, MOVE_HISTORY_SIZE>;

// CapturePieceToHistory is addressed by a move's [piece][to][captured piece type]
using CapturePieceToHistory = Stats<std::int16_t, 10692, PIECE_NB, SQUARE_NB, PIECE_TYPE_NB>;

// PieceToHistory is addressed by a move's [piece type][to]
using PieceToHistory = Stats<std::int16_t, 30000, PIECE_TYPE_NB, SQUARE_NB>;

// ContinuationHistory is the combined history of a given pair of moves
using ContinuationHistory = MultiArray<PieceToHistory, PIECE_TYPE_NB, SQUARE_NB>;

// PawnHistory is addressed by the pawn structure and a move's [piece][to]
using PawnHistory = DynStats<AtomicStats<std::int16_t, 8192, PIECE_NB, SQUARE_NB>, PAWN_HISTORY_BASE_SIZE>;

using TTMoveHistory = StatsEntry<std::int16_t, 8192>;

// Set of histories shared between threads
struct SharedHistories {
    SharedHistories() : pawnHistory(1) {}

    auto& pawn_entry(const Position& pos) {
        return pawnHistory[pos.pawn_key() & (pawnHistory.get_size() - 1)];
    }
    const auto& pawn_entry(const Position& pos) const {
        return pawnHistory[pos.pawn_key() & (pawnHistory.get_size() - 1)];
    }

    PawnHistory pawnHistory;
};

}  // namespace Stockfish

#endif  // HISTORY_H_INCLUDED
/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  History Header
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
constexpr int UINT_16_HISTORY_SIZE     = std::numeric_limits<uint16_t>::max() + 1;
constexpr int CORRHIST_BASE_SIZE       = UINT_16_HISTORY_SIZE;
constexpr int CORRECTION_HISTORY_LIMIT = 1024;
constexpr int PAWN_HISTORY_BASE_SIZE   = 4096;  // has to be a power of 2

static_assert((PAWN_HISTORY_BASE_SIZE & (PAWN_HISTORY_BASE_SIZE - 1)) == 0,
              "PAWN_HISTORY_BASE_SIZE has to be a power of 2");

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

// PawnHistory is addressed by the pawn structure and the mover's color, then by
// the moved piece's type and the move's to square: Stockfish's [piece][to], with
// the color folded into the hash so that a 4PC entry stays near Stockfish's size.
// It is shared by the threads, so its entries are atomic.
using PawnHistory = MultiArray<StatsEntry<std::int16_t, 8192, true>,
                               PAWN_HISTORY_BASE_SIZE, KING + 1, SQUARE_NB>;

// Correction histories record differences between the static evaluation of
// positions and their search score. It is used to improve the static evaluation
// used by some search heuristics.
// see https://www.chessprogramming.org/Static_Evaluation_Correction_History
enum CorrHistType {
    Pawn,          // By color and pawn structure
    Minor,         // By color and positions of minor pieces (Knight, Bishop)
    NonPawn,       // By non-pawn material positions and color
    PieceTo,       // By [piece][to] move
    Continuation,  // Combined history of move pairs
};

template<typename T, int D>
struct CorrectionBundle {
    StatsEntry<T, D, true> pawn;
    StatsEntry<T, D, true> minor;
    StatsEntry<T, D, true> nonPawn[COLOR_NB];

    void operator=(T val) {
        pawn = val;
        minor = val;
        for (int i = 0; i < COLOR_NB; ++i) {
            nonPawn[i] = val;
        }
    }
};

using UnifiedCorrectionHistory = MultiArray<CorrectionBundle<std::int16_t, CORRECTION_HISTORY_LIMIT>, CORRHIST_BASE_SIZE, COLOR_NB>;

using TTMoveHistory = StatsEntry<std::int16_t, 8192>;

struct SharedHistories {
    auto& pawn_correction_entry(const Position& pos) {
        return correctionHistory[pos.pawn_key() & (CORRHIST_BASE_SIZE - 1)];
    }
    const auto& pawn_correction_entry(const Position& pos) const {
        return correctionHistory[pos.pawn_key() & (CORRHIST_BASE_SIZE - 1)];
    }

    auto& minor_piece_correction_entry(const Position& pos) {
        return correctionHistory[pos.minor_piece_key() & (CORRHIST_BASE_SIZE - 1)];
    }
    const auto& minor_piece_correction_entry(const Position& pos) const {
        return correctionHistory[pos.minor_piece_key() & (CORRHIST_BASE_SIZE - 1)];
    }

    auto& nonpawn_correction_entry(Color c, const Position& pos) {
        return correctionHistory[pos.non_pawn_key(c) & (CORRHIST_BASE_SIZE - 1)];
    }
    const auto& nonpawn_correction_entry(Color c, const Position& pos) const {
        return correctionHistory[pos.non_pawn_key(c) & (CORRHIST_BASE_SIZE - 1)];
    }

    auto& pawn_entry(const Position& pos, Color c) {
        return pawnHistory[pawn_index(pos, c)];
    }
    const auto& pawn_entry(const Position& pos, Color c) const {
        return pawnHistory[pawn_index(pos, c)];
    }

    UnifiedCorrectionHistory correctionHistory;
    PawnHistory              pawnHistory;

   private:
    static std::size_t pawn_index(const Position& pos, Color c) {
        return (pos.pawn_key() ^ (Key(c) * 0x9E3779B97F4A7C15ULL)) & (PAWN_HISTORY_BASE_SIZE - 1);
    }
};

namespace Detail {

template<CorrHistType>
struct CorrHistTypedef {
};

template<>
struct CorrHistTypedef<Pawn> {
    using type = Stats<std::int16_t, CORRECTION_HISTORY_LIMIT, CORRHIST_BASE_SIZE, COLOR_NB>;
};

template<>
struct CorrHistTypedef<PieceTo> {
    using type = Stats<std::int16_t, CORRECTION_HISTORY_LIMIT, DENSE_PIECE_NB, SQUARE_NB>;
};

template<>
struct CorrHistTypedef<Continuation> {
    using type = MultiArray<typename CorrHistTypedef<PieceTo>::type, DENSE_PIECE_NB, SQUARE_NB>;
};

template<>
struct CorrHistTypedef<NonPawn> {
    using type = Stats<std::int16_t, CORRECTION_HISTORY_LIMIT, CORRHIST_BASE_SIZE, COLOR_NB, COLOR_NB>;
};

} // namespace Detail

template<CorrHistType T>
using CorrectionHistory = typename Detail::CorrHistTypedef<T>::type;

}  // namespace Stockfish

#endif  // HISTORY_H_INCLUDED
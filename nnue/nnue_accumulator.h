/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  NNUE Accumulator Interfaces
*/

#ifndef NNUE_ACCUMULATOR_H_INCLUDED
#define NNUE_ACCUMULATOR_H_INCLUDED

#include <array>
#include <cstddef>
#include <cstdint>

#include "nnue_architecture.h"

namespace Stockfish {

class Position;
struct StateInfo;

namespace Eval::NNUE {

class Network;

struct FeatureChange {
    Piece       piece  = NO_PIECE;
    Square      square = SQ_NONE;
    std::int8_t delta  = 0;
};

// Four changes cover all current 4PC move forms, including a promoted pawn
// moving away, its promoted piece arriving, an occupied destination capture,
// and a separate en-passant victim.
struct DirtyFeatures {
    static constexpr std::size_t MaxChanges = 4;

    std::array<FeatureChange, MaxChanges> changes{};
    std::uint8_t                          count = 0;

    void clear() noexcept { count = 0; }
    bool push(Piece piece, Square square, int delta) noexcept;
    bool add(Piece piece, Square square) noexcept { return push(piece, square, 1); }
    bool remove(Piece piece, Square square) noexcept { return push(piece, square, -1); }
    bool empty() const noexcept { return count == 0; }
};

class alignas(CacheLineSize) Accumulator {
   public:
    using Lane  = std::array<std::int16_t, AccumulatorDimensions>;
    using Lanes = std::array<Lane, COLOR_NB>;
    using PsqtLane = std::array<std::int32_t, PsqtBucketCount>;
    using PsqtLanes = std::array<PsqtLane, COLOR_NB>;

    Accumulator() = default;

    void invalidate() noexcept;
    bool computed() const noexcept { return computed_; }
    bool valid_for(const Network& network) const noexcept;

    void refresh(const Position& pos, const Network& network);
    // Requires previous.valid_for(network) and a dirty list built by push().
    void update_from(const Accumulator& previous,
                     const DirtyFeatures& dirty,
                     const Network&       network);

    const Lanes& lanes() const noexcept { return accumulation_; }
    const PsqtLanes& psqt_lanes() const noexcept { return psqtAccumulation_; }

   private:
    Lanes         accumulation_{};
    PsqtLanes     psqtAccumulation_{};
    std::uint64_t networkChecksum_ = 0;
    bool          computed_        = false;

    friend class Network;
};

// A worker-owned, lazy accumulator stack. Search records a DirtyFeatures list
// while pushing. Evaluation walks forward from the latest valid ancestor; if
// none exists it safely refreshes the current Position.
class AccumulatorStack {
   public:
    static constexpr std::size_t Capacity = MAX_PLY + 1;

    AccumulatorStack() = default;

    void reset() noexcept;
    void reset(const Position& pos, const Network& network);

    bool push(const DirtyFeatures& dirty) noexcept;
    bool push(const StateInfo& state) noexcept;
    bool push_null() noexcept { return push(DirtyFeatures{}); }
    bool pop() noexcept;

    Value evaluate(const Position& pos, const Network& network);

    std::size_t depth() const noexcept { return depth_; }
    Accumulator& current() noexcept { return entries_[depth_].accumulator; }
    const Accumulator& current() const noexcept { return entries_[depth_].accumulator; }

   private:
    struct Entry {
        Accumulator   accumulator;
        DirtyFeatures dirty;
    };

    std::array<Entry, Capacity> entries_{};
    std::size_t                 depth_ = 0;
};

}  // namespace Eval::NNUE
}  // namespace Stockfish

#endif  // NNUE_ACCUMULATOR_H_INCLUDED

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

class RefreshCache;

class alignas(CacheLineSize) Accumulator {
   public:
    using Lane  = std::array<std::int16_t, AccumulatorDimensions>;
    using Lanes = std::array<Lane, COLOR_NB>;
    using PsqtLane = std::array<std::int32_t, PsqtBucketCount>;
    using PsqtLanes = std::array<PsqtLane, COLOR_NB>;

    Accumulator() = default;

    // Each view is computed on its own: a king that changes bucket changes
    // every feature of its view only.
    void invalidate() noexcept;
    bool computed(Color view) const noexcept { return computed_ & (1 << view); }
    bool valid_for(const Network& network) const noexcept;
    bool valid_for(const Network& network, Color view) const noexcept;
    int  king_bucket(Color view) const noexcept { return kingBuckets_[view]; }

    void refresh(const Position& pos, const Network& network);
    void refresh(const Position& pos, const Network& network, Color view, RefreshCache& cache);
    // Updates the views in the mask. Requires previous.valid_for(network,
    // view) for each of them and a dirty list built by push() that keeps
    // their kings in their buckets. Backward, previous is the position after
    // the dirty list's move and this one the position before it.
    void update_from(const Accumulator& previous,
                     const DirtyFeatures& dirty,
                     const Network&       network,
                     std::uint8_t         views,
                     bool                 backward = false);

    const Lanes& lanes() const noexcept { return accumulation_; }
    const PsqtLanes& psqt_lanes() const noexcept { return psqtAccumulation_; }

   private:
    // Forgets the computed views if they belong to another network
    void track(const Network& network) noexcept;

    Lanes                              accumulation_{};
    PsqtLanes                          psqtAccumulation_{};
    std::array<std::uint8_t, COLOR_NB> kingBuckets_{};
    std::uint64_t                      networkChecksum_ = 0;
    std::uint8_t                       computed_        = 0;

    friend class Network;
};

// Stockfish's accumulator cache ("Finny tables"): for each view and king
// bucket, the accumulation of the pieces it last held. A refresh adds and
// removes only the pieces that differ from those, instead of adding them all.
class RefreshCache {
   private:
    struct Entry {
        Accumulator::Lane               accumulation;
        Accumulator::PsqtLane           psqtAccumulation;
        std::array<Bitboard, PIECE_NB> pieces;
    };

    // Empty boards of the network
    void clear(const Network& network);

    std::array<std::array<Entry, KingBuckets>, COLOR_NB> entries_{};
    std::uint64_t                                        networkChecksum_ = 0;

    friend class Accumulator;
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
        Key           key = 0;
        bool          hasKey = false;
    };

    std::array<Entry, Capacity> entries_{};
    std::size_t                 depth_ = 0;
    RefreshCache                cache_;
};

}  // namespace Eval::NNUE
}  // namespace Stockfish

#endif  // NNUE_ACCUMULATOR_H_INCLUDED

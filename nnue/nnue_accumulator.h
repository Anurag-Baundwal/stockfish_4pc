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

// Threat-input cost simulation: the attack edges (attacker piece and square,
// target piece and square) that a move removed or added. Bit 31 marks a
// removal. Only the speed of updating them is measured: the threat
// accumulator is masked out of the evaluation by a runtime zero.
struct ThreatChanges {
    static constexpr std::size_t MaxChanges = 64;

    std::array<std::uint32_t, MaxChanges> keys;
    std::uint8_t                          count = 0;

    void push(std::uint32_t key, bool removed) noexcept {
        if (count < MaxChanges)
            keys[count++] = key | (std::uint32_t(removed) << 31);
    }
};

// Appends the edges between the piece pc on s and the pieces it attacks or
// is attacked by, under the old trainer's Full_Threats target rules.
void append_piece_threats(const Position& pos, Square s, Piece pc, bool removed, ThreatChanges& out);

extern volatile int ThreatMask;

// Four changes cover all current 4PC move forms, including a promoted pawn
// moving away, its promoted piece arriving, an occupied destination capture,
// and a separate en-passant victim.
struct DirtyFeatures {
    static constexpr std::size_t MaxChanges = 4;

    std::array<FeatureChange, MaxChanges> changes{};
    std::uint8_t                          count = 0;
    ThreatChanges                         threats;

    void clear() noexcept { count = 0; threats.count = 0; }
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
    void apply_threats(const Accumulator& previous, const ThreatChanges& threats, int viewpoint);

    Lanes         accumulation_{};
    PsqtLanes     psqtAccumulation_{};
    Lanes         threatAccumulation_{};
    PsqtLanes     threatPsqt_{};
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
    void set_threats(const ThreatChanges& threats) noexcept {
        ThreatChanges& dst = entries_[depth_].dirty.threats;
        for (std::size_t i = 0; i < threats.count; ++i)
            dst.keys[i] = threats.keys[i];
        dst.count = threats.count;
    }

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

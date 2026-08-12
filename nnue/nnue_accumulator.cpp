/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  NNUE Accumulator Implementation
*/

#include "nnue_accumulator.h"

#include <algorithm>

#include "nnue_features.h"
#include "nnue_network.h"
#include "../bitboard.h"
#include "../position.h"

namespace Stockfish::Eval::NNUE {

bool DirtyFeatures::push(Piece piece, Square square, int delta) noexcept {
    if (count >= MaxChanges || piece == NO_PIECE || !is_ok(square)
        || type_of(piece) < PAWN || type_of(piece) > KING || (delta != -1 && delta != 1))
        return false;

    changes[count++] = FeatureChange{piece, square, std::int8_t(delta)};
    return true;
}

void Accumulator::invalidate() noexcept {
    computed_        = false;
    networkChecksum_ = 0;
}

bool Accumulator::valid_for(const Network& network) const noexcept {
    return computed_ && network.loaded() && networkChecksum_ == network.checksum();
}

void Accumulator::refresh(const Position& pos, const Network& network) {
    invalidate();
    if (!network.loaded())
        return;

    for (auto& lane : accumulation_)
        std::copy(network.feature_biases().begin(), network.feature_biases().end(), lane.begin());
    for (auto& lane : psqtAccumulation_)
        lane.fill(0);

    Bitboard occupied = pos.pieces();
    while (occupied)
    {
        const Square square = pop_lsb(occupied);
        const Piece  piece  = pos.piece_on(square);

        for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
        {
            const FeatureIndex feature =
              Features::feature_index(piece, square, Color(viewpoint));
            if (feature == Features::InvalidFeature)
                return;

            const std::int16_t* weights = network.feature_weights(feature);
            for (std::size_t i = 0; i < AccumulatorDimensions; ++i)
                accumulation_[viewpoint][i] += weights[i];
            const std::int32_t* psqt = network.psqt_weights(feature);
            for (std::size_t i = 0; i < PsqtBucketCount; ++i)
                psqtAccumulation_[viewpoint][i] += psqt[i];
        }
    }

    networkChecksum_ = network.checksum();
    computed_        = true;
}

bool Accumulator::update_from(const Accumulator& previous,
                              const DirtyFeatures& dirty,
                              const Network&       network) {
    invalidate();
    if (!previous.valid_for(network) || dirty.count > DirtyFeatures::MaxChanges)
        return false;

    accumulation_ = previous.accumulation_;
    psqtAccumulation_ = previous.psqtAccumulation_;

    for (std::size_t changeIndex = 0; changeIndex < dirty.count; ++changeIndex)
    {
        const FeatureChange& change = dirty.changes[changeIndex];
        if ((change.delta != -1 && change.delta != 1) || change.piece == NO_PIECE
            || !is_ok(change.square))
            return false;

        for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
        {
            const FeatureIndex feature =
              Features::feature_index(change.piece, change.square, Color(viewpoint));
            if (feature == Features::InvalidFeature)
                return false;

            const std::int16_t* weights = network.feature_weights(feature);
            const std::int32_t* psqt    = network.psqt_weights(feature);

            if (change.delta > 0)
            {
                for (std::size_t i = 0; i < AccumulatorDimensions; ++i)
                    accumulation_[viewpoint][i] += weights[i];
                for (std::size_t i = 0; i < PsqtBucketCount; ++i)
                    psqtAccumulation_[viewpoint][i] += psqt[i];
            }
            else
            {
                for (std::size_t i = 0; i < AccumulatorDimensions; ++i)
                    accumulation_[viewpoint][i] -= weights[i];
                for (std::size_t i = 0; i < PsqtBucketCount; ++i)
                    psqtAccumulation_[viewpoint][i] -= psqt[i];
            }
        }
    }

    networkChecksum_ = network.checksum();
    computed_        = true;
    return true;
}

void AccumulatorStack::reset() noexcept {
    depth_ = 0;
    for (Entry& entry : entries_)
    {
        entry.accumulator.invalidate();
        entry.dirty.clear();
    }
}

void AccumulatorStack::reset(const Position& pos, const Network& network) {
    reset();
    entries_[0].accumulator.refresh(pos, network);
}

bool AccumulatorStack::push(const DirtyFeatures& dirty) noexcept {
    if (depth_ + 1 >= Capacity || dirty.count > DirtyFeatures::MaxChanges)
        return false;

    ++depth_;
    entries_[depth_].accumulator.invalidate();
    entries_[depth_].dirty = dirty;
    return true;
}

bool AccumulatorStack::push(const StateInfo& state) noexcept {
    if (state.dirtyPieceCount < 0
        || state.dirtyPieceCount > int(state.dirtyPieces.size()))
        return false;

    DirtyFeatures dirty;
    for (int i = 0; i < state.dirtyPieceCount; ++i)
    {
        const DirtyPiece& piece = state.dirtyPieces[i];
        if (piece.from != SQ_NONE && !dirty.remove(piece.piece, piece.from))
            return false;
        if (piece.to != SQ_NONE && !dirty.add(piece.piece, piece.to))
            return false;
    }

    return push(dirty);
}

bool AccumulatorStack::pop() noexcept {
    if (depth_ == 0)
        return false;

    entries_[depth_].accumulator.invalidate();
    entries_[depth_].dirty.clear();
    --depth_;
    return true;
}

Value AccumulatorStack::evaluate(const Position& pos, const Network& network) {
    if (!network.loaded())
        return VALUE_NONE;

    if (!entries_[depth_].accumulator.valid_for(network))
    {
        std::size_t ancestor = depth_;
        while (ancestor > 0 && !entries_[ancestor].accumulator.valid_for(network))
            --ancestor;

        bool updated = entries_[ancestor].accumulator.valid_for(network);
        if (updated)
            for (std::size_t i = ancestor + 1; i <= depth_; ++i)
                if (!entries_[i].accumulator.update_from(
                      entries_[i - 1].accumulator, entries_[i].dirty, network))
                {
                    updated = false;
                    break;
                }

        if (!updated)
            entries_[depth_].accumulator.refresh(pos, network);
    }

    return network.evaluate(entries_[depth_].accumulator, pos);
}

}  // namespace Stockfish::Eval::NNUE

/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  NNUE Accumulator Implementation
*/

#include "nnue_accumulator.h"

#include <algorithm>
#include <cassert>

#if defined(__AVX2__)
    #include <immintrin.h>
#endif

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

void Accumulator::update_from(const Accumulator& previous,
                              const DirtyFeatures& dirty,
                              const Network&       network) {
    assert(previous.valid_for(network));
    assert(dirty.count <= DirtyFeatures::MaxChanges);

    // Each viewpoint is loaded once, updated in registers and stored once.
    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
#if defined(__AVX2__)
        constexpr std::size_t NumRegs = AccumulatorDimensions / 16;
        static_assert(AccumulatorDimensions % 16 == 0 && PsqtBucketCount == 8);

        const auto* in   = reinterpret_cast<const __m256i*>(previous.accumulation_[viewpoint].data());
        auto*       out  = reinterpret_cast<__m256i*>(accumulation_[viewpoint].data());
        auto*       psqt = reinterpret_cast<__m256i*>(psqtAccumulation_[viewpoint].data());

        __m256i acc[NumRegs];
        for (std::size_t k = 0; k < NumRegs; ++k)
            acc[k] = _mm256_loadu_si256(in + k);
        __m256i psqtAcc = _mm256_loadu_si256(
          reinterpret_cast<const __m256i*>(previous.psqtAccumulation_[viewpoint].data()));

        for (std::size_t i = 0; i < dirty.count; ++i)
        {
            const FeatureChange& change = dirty.changes[i];
            const FeatureIndex   feature =
              Features::fast_feature_index(change.piece, change.square, Color(viewpoint));
            const auto* weights = reinterpret_cast<const __m256i*>(network.feature_weights(feature));
            const __m256i psqtWeights =
              _mm256_loadu_si256(reinterpret_cast<const __m256i*>(network.psqt_weights(feature)));

            if (change.delta > 0)
            {
                for (std::size_t k = 0; k < NumRegs; ++k)
                    acc[k] = _mm256_add_epi16(acc[k], _mm256_loadu_si256(weights + k));
                psqtAcc = _mm256_add_epi32(psqtAcc, psqtWeights);
            }
            else
            {
                for (std::size_t k = 0; k < NumRegs; ++k)
                    acc[k] = _mm256_sub_epi16(acc[k], _mm256_loadu_si256(weights + k));
                psqtAcc = _mm256_sub_epi32(psqtAcc, psqtWeights);
            }
        }

        for (std::size_t k = 0; k < NumRegs; ++k)
            _mm256_storeu_si256(out + k, acc[k]);
        _mm256_storeu_si256(psqt, psqtAcc);
#else
        Lane     lane     = previous.accumulation_[viewpoint];
        PsqtLane psqtLane = previous.psqtAccumulation_[viewpoint];

        for (std::size_t i = 0; i < dirty.count; ++i)
        {
            const FeatureChange& change = dirty.changes[i];
            const FeatureIndex   feature =
              Features::fast_feature_index(change.piece, change.square, Color(viewpoint));
            const std::int16_t* weights = network.feature_weights(feature);
            const std::int32_t* psqt    = network.psqt_weights(feature);

            if (change.delta > 0)
            {
                for (std::size_t j = 0; j < AccumulatorDimensions; ++j)
                    lane[j] += weights[j];
                for (std::size_t j = 0; j < PsqtBucketCount; ++j)
                    psqtLane[j] += psqt[j];
            }
            else
            {
                for (std::size_t j = 0; j < AccumulatorDimensions; ++j)
                    lane[j] -= weights[j];
                for (std::size_t j = 0; j < PsqtBucketCount; ++j)
                    psqtLane[j] -= psqt[j];
            }
        }

        accumulation_[viewpoint]     = lane;
        psqtAccumulation_[viewpoint] = psqtLane;
#endif
    }

    networkChecksum_ = network.checksum();
    computed_        = true;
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

// Entries above the top are invalidated again when they are pushed.
bool AccumulatorStack::pop() noexcept {
    if (depth_ == 0)
        return false;

    --depth_;
    return true;
}

Value AccumulatorStack::evaluate(const Position& pos, const Network& network) {
    if (!network.loaded())
        return VALUE_NONE;

    if (!entries_[depth_].accumulator.valid_for(network))
    {
        // Every entry above the latest computed ancestor is uncomputed, so
        // that ancestor alone decides between an update and a refresh.
        std::size_t ancestor = depth_;
        while (ancestor > 0 && !entries_[ancestor].accumulator.computed())
            --ancestor;

        if (entries_[ancestor].accumulator.valid_for(network))
            for (std::size_t i = ancestor + 1; i <= depth_; ++i)
                entries_[i].accumulator.update_from(entries_[i - 1].accumulator,
                                                    entries_[i].dirty, network);
        else
            entries_[depth_].accumulator.refresh(pos, network);
    }

    return network.evaluate(entries_[depth_].accumulator, pos);
}

}  // namespace Stockfish::Eval::NNUE

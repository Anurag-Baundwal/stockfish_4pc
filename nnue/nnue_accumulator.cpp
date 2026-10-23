/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  NNUE Accumulator Implementation
*/

#include "nnue_accumulator.h"

#include <algorithm>
#include <cassert>

#include "nnue_features.h"
#include "nnue_network.h"
#include "nnue_simd.h"
#include "../bitboard.h"
#include "../position.h"

namespace Stockfish::Eval::NNUE {

namespace {

#if defined(NNUE_AVX2)

using vec16_t = __m256i;
using vec32_t = __m256i;

constexpr std::size_t Lanes16 = 16;
constexpr std::size_t Lanes32 = 8;

inline vec16_t vec_load_16(const std::int16_t* p) {
    return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
}
inline vec32_t vec_load_32(const std::int32_t* p) {
    return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
}
inline void vec_store_16(std::int16_t* p, vec16_t v) {
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(p), v);
}
inline void vec_store_32(std::int32_t* p, vec32_t v) {
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(p), v);
}
inline vec16_t vec_add_16(vec16_t a, vec16_t b) { return _mm256_add_epi16(a, b); }
inline vec16_t vec_sub_16(vec16_t a, vec16_t b) { return _mm256_sub_epi16(a, b); }
inline vec32_t vec_add_32(vec32_t a, vec32_t b) { return _mm256_add_epi32(a, b); }
inline vec32_t vec_sub_32(vec32_t a, vec32_t b) { return _mm256_sub_epi32(a, b); }

#elif defined(NNUE_NEON)

using vec16_t = int16x8_t;
using vec32_t = int32x4_t;

constexpr std::size_t Lanes16 = 8;
constexpr std::size_t Lanes32 = 4;

inline vec16_t vec_load_16(const std::int16_t* p) { return vld1q_s16(p); }
inline vec32_t vec_load_32(const std::int32_t* p) { return vld1q_s32(p); }
inline void    vec_store_16(std::int16_t* p, vec16_t v) { vst1q_s16(p, v); }
inline void    vec_store_32(std::int32_t* p, vec32_t v) { vst1q_s32(p, v); }
inline vec16_t vec_add_16(vec16_t a, vec16_t b) { return vaddq_s16(a, b); }
inline vec16_t vec_sub_16(vec16_t a, vec16_t b) { return vsubq_s16(a, b); }
inline vec32_t vec_add_32(vec32_t a, vec32_t b) { return vaddq_s32(a, b); }
inline vec32_t vec_sub_32(vec32_t a, vec32_t b) { return vsubq_s32(a, b); }

#endif

}  // namespace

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

    // Each viewpoint is loaded once, updated in registers and stored once. The
    // lanes go through registers in tiles of at most 8, which with 256 lanes
    // was 8% faster than Stockfish's 16 (on AVX2, equal to tiles of 4).
    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
#if defined(NNUE_SIMD)
        constexpr std::size_t NumRegs     = std::min<std::size_t>(AccumulatorDimensions / Lanes16, 8);
        constexpr std::size_t TileLanes   = NumRegs * Lanes16;
        constexpr std::size_t NumPsqtRegs = PsqtBucketCount / Lanes32;
        static_assert(AccumulatorDimensions % TileLanes == 0 && PsqtBucketCount % Lanes32 == 0);

        const std::int16_t* in      = previous.accumulation_[viewpoint].data();
        const std::int32_t* psqtIn  = previous.psqtAccumulation_[viewpoint].data();
        std::int16_t*       out     = accumulation_[viewpoint].data();
        std::int32_t*       psqtOut = psqtAccumulation_[viewpoint].data();

        const std::int16_t* weights[DirtyFeatures::MaxChanges];
        const std::int32_t* psqtWeights[DirtyFeatures::MaxChanges];
        for (std::size_t i = 0; i < dirty.count; ++i)
        {
            const FeatureChange& change = dirty.changes[i];
            const FeatureIndex   feature =
              Features::fast_feature_index(change.piece, change.square, Color(viewpoint));
            weights[i]     = network.feature_weights(feature);
            psqtWeights[i] = network.psqt_weights(feature);
        }

        for (std::size_t tile = 0; tile < AccumulatorDimensions; tile += TileLanes)
        {
            vec16_t acc[NumRegs];
            for (std::size_t k = 0; k < NumRegs; ++k)
                acc[k] = vec_load_16(in + tile + k * Lanes16);

            for (std::size_t i = 0; i < dirty.count; ++i)
            {
                if (dirty.changes[i].delta > 0)
                    for (std::size_t k = 0; k < NumRegs; ++k)
                        acc[k] = vec_add_16(acc[k], vec_load_16(weights[i] + tile + k * Lanes16));
                else
                    for (std::size_t k = 0; k < NumRegs; ++k)
                        acc[k] = vec_sub_16(acc[k], vec_load_16(weights[i] + tile + k * Lanes16));
            }

            for (std::size_t k = 0; k < NumRegs; ++k)
                vec_store_16(out + tile + k * Lanes16, acc[k]);
        }

        vec32_t psqtAcc[NumPsqtRegs];
        for (std::size_t k = 0; k < NumPsqtRegs; ++k)
            psqtAcc[k] = vec_load_32(psqtIn + k * Lanes32);

        for (std::size_t i = 0; i < dirty.count; ++i)
        {
            if (dirty.changes[i].delta > 0)
                for (std::size_t k = 0; k < NumPsqtRegs; ++k)
                    psqtAcc[k] = vec_add_32(psqtAcc[k], vec_load_32(psqtWeights[i] + k * Lanes32));
            else
                for (std::size_t k = 0; k < NumPsqtRegs; ++k)
                    psqtAcc[k] = vec_sub_32(psqtAcc[k], vec_load_32(psqtWeights[i] + k * Lanes32));
        }

        for (std::size_t k = 0; k < NumPsqtRegs; ++k)
            vec_store_32(psqtOut + k * Lanes32, psqtAcc[k]);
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

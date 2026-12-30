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
#include "../misc.h"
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

// Whether the changes move the view's king out of the bucket. A view without
// a king uses bucket 0, as Features::king_bucket() gives for SQ_NONE.
bool changes_king_bucket(const DirtyFeatures& dirty, Color view, int bucket) {
    const Piece king    = make_piece(view, KING);
    int         current = bucket;
    for (std::size_t i = 0; i < dirty.count; ++i)
        if (dirty.changes[i].piece == king)
            current = dirty.changes[i].delta > 0
                      ? Features::king_bucket(view, dirty.changes[i].square)
                      : 0;
    return current != bucket;
}

bool moves_piece(const DirtyFeatures& dirty, Piece piece) {
    for (std::size_t i = 0; i < dirty.count; ++i)
        if (dirty.changes[i].piece == piece)
            return true;
    return false;
}

bool moves_king(const DirtyFeatures& dirty) {
    for (std::size_t i = 0; i < dirty.count; ++i)
        if (type_of(dirty.changes[i].piece) == KING)
            return true;
    return false;
}

}  // namespace

bool DirtyFeatures::push(Piece piece, Square square, int delta) noexcept {
    if (count >= MaxChanges || piece == NO_PIECE || !is_ok(square)
        || type_of(piece) < PAWN || type_of(piece) > KING || (delta != -1 && delta != 1))
        return false;

    changes[count++] = FeatureChange{piece, square, std::int8_t(delta)};
    return true;
}

void Accumulator::invalidate() noexcept {
    computed_        = 0;
    networkChecksum_ = 0;
}

bool Accumulator::valid_for(const Network& network) const noexcept {
    return computed_ == (1 << COLOR_NB) - 1 && network.loaded()
        && networkChecksum_ == network.checksum();
}

bool Accumulator::valid_for(const Network& network, Color view) const noexcept {
    return computed(view) && network.loaded() && networkChecksum_ == network.checksum();
}

void Accumulator::track(const Network& network) noexcept {
    if (networkChecksum_ != network.checksum())
    {
        computed_        = 0;
        networkChecksum_ = network.checksum();
    }
}

void Accumulator::refresh(const Position& pos, const Network& network) {
    invalidate();
    if (!network.loaded())
        return;

    for (auto& lane : accumulation_)
        std::copy(network.feature_biases().begin(), network.feature_biases().end(), lane.begin());
    for (auto& lane : psqtAccumulation_)
        lane.fill(0);

    std::array<FeatureIndex, COLOR_NB> offsets;
    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
        const Color  view = Color(viewpoint);
        const Square king = pos.count<KING>(view) ? pos.square<KING>(view) : SQ_NONE;
        kingBuckets_[view] = std::uint8_t(Features::king_bucket(view, king));
        offsets[view]      = Features::bucket_offset(kingBuckets_[view]);
    }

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

            const std::int16_t* weights = network.feature_weights(offsets[viewpoint] + feature);
            for (std::size_t i = 0; i < AccumulatorDimensions; ++i)
                accumulation_[viewpoint][i] += weights[i];
            const std::int32_t* psqt = network.psqt_weights(offsets[viewpoint] + feature);
            for (std::size_t i = 0; i < PsqtBucketCount; ++i)
                psqtAccumulation_[viewpoint][i] += psqt[i];
        }
    }

    networkChecksum_ = network.checksum();
    computed_        = (1 << COLOR_NB) - 1;
}

void Accumulator::refresh(const Position& pos,
                          const Network&  network,
                          Color           view,
                          RefreshCache&   cache) {
    computed_ &= ~(1 << view);
    if (!network.loaded())
        return;
    track(network);
    if (cache.networkChecksum_ != network.checksum())
        cache.clear(network);

    const Square king   = pos.count<KING>(view) ? pos.square<KING>(view) : SQ_NONE;
    const int    bucket = Features::king_bucket(view, king);
    const FeatureIndex offset = Features::bucket_offset(bucket);

    RefreshCache::Entry& entry = cache.entries_[view][bucket];
    for (int color = RED; color < COLOR_NB; ++color)
        for (PieceType pt = PAWN; pt <= KING; ++pt)
        {
            const Piece    piece = make_piece(Color(color), pt);
            const Bitboard now   = pos.pieces(Color(color), pt);
            if (now == entry.pieces[piece])
                continue;

            Bitboard removed = entry.pieces[piece] & ~now;
            Bitboard added   = now & ~entry.pieces[piece];
            entry.pieces[piece] = now;

            while (removed)
            {
                const FeatureIndex feature =
                  offset + Features::fast_feature_index(piece, pop_lsb(removed), view);
                const std::int16_t* weights = network.feature_weights(feature);
                const std::int32_t* psqt    = network.psqt_weights(feature);
                for (std::size_t i = 0; i < AccumulatorDimensions; ++i)
                    entry.accumulation[i] -= weights[i];
                for (std::size_t i = 0; i < PsqtBucketCount; ++i)
                    entry.psqtAccumulation[i] -= psqt[i];
            }
            while (added)
            {
                const FeatureIndex feature =
                  offset + Features::fast_feature_index(piece, pop_lsb(added), view);
                const std::int16_t* weights = network.feature_weights(feature);
                const std::int32_t* psqt    = network.psqt_weights(feature);
                for (std::size_t i = 0; i < AccumulatorDimensions; ++i)
                    entry.accumulation[i] += weights[i];
                for (std::size_t i = 0; i < PsqtBucketCount; ++i)
                    entry.psqtAccumulation[i] += psqt[i];
            }
        }

    accumulation_[view]     = entry.accumulation;
    psqtAccumulation_[view] = entry.psqtAccumulation;
    kingBuckets_[view]      = std::uint8_t(bucket);
    computed_ |= 1 << view;
}

void Accumulator::update_from(const Accumulator& previous,
                              const DirtyFeatures& dirty,
                              const Network&       network,
                              std::uint8_t         views,
                              bool                 backward) {
    assert(dirty.count <= DirtyFeatures::MaxChanges);

    // Each viewpoint is loaded once, updated in registers and stored once. The
    // lanes go through registers in tiles of at most 8, which with 256 lanes
    // was 8% faster than Stockfish's 16 (on AVX2, equal to tiles of 4).
    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
        if (!(views & (1 << viewpoint)))
            continue;
        assert(previous.valid_for(network, Color(viewpoint)));

        const FeatureIndex offset = Features::bucket_offset(previous.kingBuckets_[viewpoint]);
        kingBuckets_[viewpoint]   = previous.kingBuckets_[viewpoint];

#if defined(NNUE_SIMD)
        constexpr std::size_t NumRegs     = std::min<std::size_t>(AccumulatorDimensions / Lanes16, 8);
        constexpr std::size_t TileLanes   = NumRegs * Lanes16;
        constexpr std::size_t NumPsqtRegs = PsqtBucketCount / Lanes32;
        static_assert(AccumulatorDimensions % TileLanes == 0 && PsqtBucketCount % Lanes32 == 0);

        const std::int16_t* in      = previous.accumulation_[viewpoint].data();
        const std::int32_t* psqtIn  = previous.psqtAccumulation_[viewpoint].data();
        std::int16_t*       out     = accumulation_[viewpoint].data();
        std::int32_t*       psqtOut = psqtAccumulation_[viewpoint].data();

        // Put removed rows before added rows, so that each tile can apply
        // them without checking the sign of every feature again.
        struct Row {
            const std::int16_t* weights;
            const std::int32_t* psqt;
        };
        Row rows[2 * DirtyFeatures::MaxChanges];
        Row* const middle = rows + DirtyFeatures::MaxChanges;
        Row* removed = middle;
        Row* added   = middle;
        for (std::size_t i = 0; i < dirty.count; ++i)
        {
            const FeatureChange& change = dirty.changes[i];
            const FeatureIndex   feature =
              offset + Features::fast_feature_index(change.piece, change.square, Color(viewpoint));
            Row* row = (change.delta > 0) != backward ? added++ : --removed;
            *row = {network.feature_weights(feature), network.psqt_weights(feature)};

            // Each 4PC row occupies four cache lines. Bring them in while
            // collecting the remaining rows for this view.
            for (std::size_t j = 0; j < AccumulatorDimensions; j += CacheLineSize / sizeof(std::int16_t))
                prefetch(row->weights + j);
        }

        for (std::size_t tile = 0; tile < AccumulatorDimensions; tile += TileLanes)
        {
            vec16_t acc[NumRegs];
            for (std::size_t k = 0; k < NumRegs; ++k)
                acc[k] = vec_load_16(in + tile + k * Lanes16);

            for (const Row* row = removed; row < middle; ++row)
                for (std::size_t k = 0; k < NumRegs; ++k)
                    acc[k] = vec_sub_16(acc[k], vec_load_16(row->weights + tile + k * Lanes16));
            for (const Row* row = middle; row < added; ++row)
                for (std::size_t k = 0; k < NumRegs; ++k)
                    acc[k] = vec_add_16(acc[k], vec_load_16(row->weights + tile + k * Lanes16));

            for (std::size_t k = 0; k < NumRegs; ++k)
                vec_store_16(out + tile + k * Lanes16, acc[k]);
        }

        vec32_t psqtAcc[NumPsqtRegs];
        for (std::size_t k = 0; k < NumPsqtRegs; ++k)
            psqtAcc[k] = vec_load_32(psqtIn + k * Lanes32);

        for (const Row* row = removed; row < middle; ++row)
            for (std::size_t k = 0; k < NumPsqtRegs; ++k)
                psqtAcc[k] = vec_sub_32(psqtAcc[k], vec_load_32(row->psqt + k * Lanes32));
        for (const Row* row = middle; row < added; ++row)
            for (std::size_t k = 0; k < NumPsqtRegs; ++k)
                psqtAcc[k] = vec_add_32(psqtAcc[k], vec_load_32(row->psqt + k * Lanes32));

        for (std::size_t k = 0; k < NumPsqtRegs; ++k)
            vec_store_32(psqtOut + k * Lanes32, psqtAcc[k]);
#else
        Lane     lane     = previous.accumulation_[viewpoint];
        PsqtLane psqtLane = previous.psqtAccumulation_[viewpoint];

        for (std::size_t i = 0; i < dirty.count; ++i)
        {
            const FeatureChange& change = dirty.changes[i];
            const FeatureIndex   feature =
              offset + Features::fast_feature_index(change.piece, change.square, Color(viewpoint));
            const std::int16_t* weights = network.feature_weights(feature);
            const std::int32_t* psqt    = network.psqt_weights(feature);

            if ((change.delta > 0) != backward)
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

    // Updating every view needs no check of the other views' network
    if (views == (1 << COLOR_NB) - 1)
    {
        networkChecksum_ = network.checksum();
        computed_        = views;
    }
    else
    {
        track(network);
        computed_ |= views;
    }
}

void RefreshCache::clear(const Network& network) {
    for (auto& view : entries_)
        for (Entry& entry : view)
        {
            std::copy(network.feature_biases().begin(), network.feature_biases().end(),
                      entry.accumulation.begin());
            entry.psqtAccumulation.fill(0);
            entry.pieces.fill(Bitboard{});
        }
    networkChecksum_ = network.checksum();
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
    entries_[depth_].hasKey = false;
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

    if (depth_ + 1 >= Capacity)
        return false;

    // When a move is searched again with more depth or an open window,
    // it is often still the last one that was tried at this ply.
    Entry& entry = entries_[++depth_];
    if (!entry.hasKey || entry.key != state.key)
        entry.accumulator.invalidate();
    entry.key    = state.key;
    entry.hasKey = true;
    entry.dirty  = dirty;
    return true;
}

// Entries above the top can be reused only for the same position.
bool AccumulatorStack::pop() noexcept {
    if (depth_ == 0)
        return false;

    --depth_;
    return true;
}

Value AccumulatorStack::evaluate(const Position& pos, const Network& network) {
    if (!network.loaded())
        return VALUE_NONE;

    Accumulator& current = entries_[depth_].accumulator;
    if (current.valid_for(network))
        return network.evaluate(current, pos);

    // Usually the position before is computed and no king changes bucket
    if (depth_ > 0 && entries_[depth_ - 1].accumulator.valid_for(network)
        && !moves_king(entries_[depth_].dirty))
    {
        current.update_from(entries_[depth_ - 1].accumulator, entries_[depth_].dirty, network,
                            (1 << COLOR_NB) - 1);
        return network.evaluate(current, pos);
    }

    // For each view, every entry above the latest one computed for it is
    // uncomputed, so that entry decides between an update and a refresh,
    // unless the view's king changes bucket on the way. Then, as in
    // Stockfish, the current position is refreshed, through the cache.
    std::array<std::size_t, COLOR_NB> ancestors, lows;
    std::size_t                       first     = depth_;
    std::uint8_t                      refreshes = 0;
    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
        const Color view     = Color(viewpoint);
        std::size_t ancestor = depth_;
        while (ancestor > 0 && !entries_[ancestor].accumulator.computed(view))
            --ancestor;

        bool update = entries_[ancestor].accumulator.valid_for(network, view);
        for (std::size_t i = ancestor + 1; update && i <= depth_; ++i)
            update = !changes_king_bucket(entries_[i].dirty, view,
                                          entries_[ancestor].accumulator.king_bucket(view));

        lows[view] = ancestor;
        if (!update)
        {
            refreshes |= 1 << view;
            ancestor = depth_;
        }
        ancestors[view] = ancestor;
        first           = std::min(first, ancestor);
    }

    // The views that update go forward together
    for (std::size_t i = first + 1; i <= depth_; ++i)
    {
        std::uint8_t views = 0;
        for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
            if (ancestors[viewpoint] < i)
                views |= 1 << viewpoint;
        entries_[i].accumulator.update_from(entries_[i - 1].accumulator, entries_[i].dirty,
                                            network, views);
    }

    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
        if (!(refreshes & (1 << viewpoint)))
            continue;

        const Color view = Color(viewpoint);
        entries_[depth_].accumulator.refresh(pos, network, view, cache_);

        // As in Stockfish, the entries back to the king's last move are
        // computed backwards from here, so that the positions after that
        // move update from them instead of refreshing again.
        const Piece king = make_piece(view, KING);
        std::size_t last = depth_;
        while (last > lows[view] + 1 && !moves_piece(entries_[last].dirty, king))
            --last;
        if (moves_piece(entries_[last].dirty, king))
            for (std::size_t i = depth_; i > last; --i)
                entries_[i - 1].accumulator.update_from(entries_[i].accumulator, entries_[i].dirty,
                                                        network, 1 << view, true);
    }

    return network.evaluate(entries_[depth_].accumulator, pos);
}

}  // namespace Stockfish::Eval::NNUE

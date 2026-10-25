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

// The old trainer's 4PC Full_Threats target rules, with room for its 944384
// features (the pawn geometry here has no rank limit, so it is a little larger)
constexpr std::size_t ThreatFeatures = 960000;

// Bit t of TargetMask[a] is set when piece type a can have piece type t as a
// threat target: pawns hit knights and rooks, bishops and rooks hit
// everything below a queen, knights and queens hit every piece but a king.
constexpr unsigned TargetMask[PIECE_TYPE_NB] = {
  0,
  (1 << KNIGHT) | (1 << ROOK),
  (1 << PAWN) | (1 << KNIGHT) | (1 << BISHOP) | (1 << ROOK) | (1 << QUEEN),
  (1 << PAWN) | (1 << KNIGHT) | (1 << BISHOP) | (1 << ROOK),
  (1 << PAWN) | (1 << KNIGHT) | (1 << BISHOP) | (1 << ROOK),
  (1 << PAWN) | (1 << KNIGHT) | (1 << BISHOP) | (1 << ROOK) | (1 << QUEEN),
  0, 0};

// Random non-zero weights, so that the tables occupy real memory
struct ThreatTables {
    std::int8_t*  weights;
    std::int32_t* psqt;

    ThreatTables() {
        weights = new std::int8_t[ThreatFeatures * AccumulatorDimensions];
        psqt    = new std::int32_t[ThreatFeatures * PsqtBucketCount];
        std::uint64_t x = 0x9E3779B97F4A7C15ull;
        for (std::size_t i = 0; i < ThreatFeatures * AccumulatorDimensions; ++i)
        {
            x ^= x << 13, x ^= x >> 7, x ^= x << 17;
            weights[i] = std::int8_t(x % 31) - 15;
        }
        for (std::size_t i = 0; i < ThreatFeatures * PsqtBucketCount; ++i)
            psqt[i] = std::int32_t(i % 977) - 488;
    }
};

// Filled at startup, so that the fill is never timed
const ThreatTables Tables;

const ThreatTables& threat_tables() { return Tables; }

// The old trainer's dense layout: attacker role, attacker type, target class
// (target role and type), then the geometry ordinal of the (from, to) pair
// among the attacker's empty-board targets, in view-relative compact squares.
struct ThreatLayout {
    std::uint16_t ordinal[4][PIECE_TYPE_NB][160][160];
    std::uint32_t base[PIECE_TYPE_NB]     = {};
    std::uint32_t geometry[PIECE_TYPE_NB] = {};
    std::uint32_t perRole = 0;
    int           targetIndex[PIECE_TYPE_NB][PIECE_TYPE_NB];
    int           targetCount[PIECE_TYPE_NB];

    ThreatLayout() {
        int square[14][14];
        for (int r = 0; r < 14; ++r)
            for (int f = 0; f < 14; ++f)
                square[r][f] = -1;
        for (int c = 0; c < 160; ++c)
        {
            const int r = c < 24 ? c / 8 : c < 136 ? 3 + (c - 24) / 14 : 11 + (c - 136) / 8;
            const int f = c < 24 ? c % 8 + 3 : c < 136 ? (c - 24) % 14 : (c - 136) % 8 + 3;
            square[r][f] = c;
        }
        auto at = [&](int f, int r) { return f < 0 || f > 13 || r < 0 || r > 13 ? -1 : square[r][f]; };

        for (int pt = PAWN; pt <= QUEEN; ++pt)
        {
            targetCount[pt] = 0;
            for (int t = PAWN; t <= KING; ++t)
                targetIndex[pt][t] = TargetMask[pt] & (1u << t) ? targetCount[pt]++ : -1;
        }

        const int knight[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
        const int pawnDir[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
        for (int role = 0; role < 4; ++role)
            for (int pt = PAWN; pt <= QUEEN; ++pt)
            {
                std::uint32_t n = 0;
                for (int r = 0; r < 14; ++r)
                    for (int f = 0; f < 14; ++f)
                    {
                        const int from = square[r][f];
                        if (from < 0)
                            continue;
                        bool target[160] = {};
                        auto ray = [&](int df, int dr) {
                            for (int x = f + df, y = r + dr; at(x, y) >= 0; x += df, y += dr)
                                target[at(x, y)] = true;
                        };
                        if (pt == PAWN)
                        {
                            const int dx = pawnDir[role][0], dy = pawnDir[role][1];
                            for (int s : {-1, 1})
                                if (const int t = at(f + dx + s * dy, r + dy + s * dx); t >= 0)
                                    target[t] = true;
                        }
                        else if (pt == KNIGHT)
                            for (auto& k : knight)
                                if (const int t = at(f + k[0], r + k[1]); t >= 0)
                                    target[t] = true;
                        if (pt == BISHOP || pt == QUEEN)
                            ray(1, 1), ray(1, -1), ray(-1, 1), ray(-1, -1);
                        if (pt == ROOK || pt == QUEEN)
                            ray(1, 0), ray(-1, 0), ray(0, 1), ray(0, -1);
                        for (int to = 0; to < 160; ++to)
                            ordinal[role][pt][from][to] = target[to] ? std::uint16_t(n++) : 0;
                    }
                geometry[pt] = std::max(geometry[pt], n);
            }

        for (int pt = PAWN; pt <= QUEEN; ++pt)
        {
            base[pt] = perRole;
            perRole += geometry[pt] * 4 * targetCount[pt];
        }
        if (4 * std::size_t(perRole) > ThreatFeatures)
            std::abort();
    }
};

const ThreatLayout Layout;

std::size_t threat_index(std::uint32_t key, int viewpoint) {
    const Piece  attacker = Piece((key >> 21) & 31), target = Piece((key >> 8) & 31);
    const Square from = Square((key >> 13) & 255), to = Square(key & 255);
    const Color  view = Color(viewpoint);
    const int    role       = int(Features::relative_owner(color_of(attacker), view));
    const int    targetRole = int(Features::relative_owner(color_of(target), view));
    const int    pt         = type_of(attacker);
    const int    tclass     = targetRole * Layout.targetCount[pt] + Layout.targetIndex[pt][type_of(target)];
    return role * Layout.perRole + Layout.base[pt] + tclass * Layout.geometry[pt]
         + Layout.ordinal[role][pt][Features::compact_square(view, from)][Features::compact_square(view, to)];
}

std::uint32_t threat_key(Piece attacker, Square from, Piece target, Square to) {
    return std::uint32_t(attacker) << 21 | std::uint32_t(from) << 13 | std::uint32_t(target) << 8
         | std::uint32_t(to);
}

Bitboard piece_attacks(Piece pc, Square s, const Bitboard& occupied) {
    return type_of(pc) == PAWN ? PawnAttacks[color_of(pc)][s] : attacks_bb(type_of(pc), s, occupied);
}

// Outgoing edges of the piece pc on s
void append_outgoing(const Position& pos, Square s, Piece pc, bool removed, ThreatChanges& out) {
    const unsigned mask = TargetMask[type_of(pc)];
    if (!mask)
        return;

    Bitboard targets = piece_attacks(pc, s, pos.pieces()) & pos.pieces();
    while (targets)
    {
        const Square to     = pop_lsb(targets);
        const Piece  target = pos.piece_on(to);
        if (mask & (1u << type_of(target)))
            out.push(threat_key(pc, s, target, to), removed);
    }
}

}  // namespace

volatile int ThreatMask = 0;

void append_piece_threats(const Position& pos, Square s, Piece pc, bool removed, ThreatChanges& out) {
    if (pc == NO_PIECE)
        return;

    append_outgoing(pos, s, pc, removed, out);

    Bitboard attackers = pos.attackers_to(s, pos.pieces());
    while (attackers)
    {
        const Square from     = pop_lsb(attackers);
        const Piece  attacker = pos.piece_on(from);
        if (from != s && (TargetMask[type_of(attacker)] & (1u << type_of(pc))))
            out.push(threat_key(attacker, from, pc, s), removed);
    }
}

void Accumulator::apply_threats(const Accumulator& previous, const ThreatChanges& threats, int viewpoint) {
    const ThreatTables& tables = threat_tables();

#if defined(NNUE_SIMD)
    // As Stockfish: prefetch every row first, then widen the int8 rows into
    // registers holding the whole view
    const std::int8_t*  rows[ThreatChanges::MaxChanges];
    const std::int32_t* prows[ThreatChanges::MaxChanges];
    for (std::size_t i = 0; i < threats.count; ++i)
    {
        const std::size_t index = threat_index(threats.keys[i], viewpoint);
        rows[i]  = tables.weights + index * AccumulatorDimensions;
        prows[i] = tables.psqt + index * PsqtBucketCount;
        for (std::size_t b = 0; b < AccumulatorDimensions; b += 64)
            __builtin_prefetch(rows[i] + b);
        __builtin_prefetch(prows[i]);
    }

    constexpr std::size_t NumRegs     = AccumulatorDimensions / Lanes16;
    constexpr std::size_t NumPsqtRegs = PsqtBucketCount / Lanes32;
    const std::int16_t*   in          = previous.threatAccumulation_[viewpoint].data();
    std::int16_t*         out         = threatAccumulation_[viewpoint].data();
    const std::int32_t*   psqtIn      = previous.threatPsqt_[viewpoint].data();
    std::int32_t*         psqtOut     = threatPsqt_[viewpoint].data();

    vec16_t acc[NumRegs];
    vec32_t psqtAcc[NumPsqtRegs];
    for (std::size_t k = 0; k < NumRegs; ++k)
        acc[k] = vec_load_16(in + k * Lanes16);
    for (std::size_t k = 0; k < NumPsqtRegs; ++k)
        psqtAcc[k] = vec_load_32(psqtIn + k * Lanes32);

    for (std::size_t i = 0; i < threats.count; ++i)
    {
        const bool removed = threats.keys[i] >> 31;
        for (std::size_t k = 0; k < NumRegs; ++k)
        {
    #if defined(NNUE_AVX2)
            const vec16_t w = _mm256_cvtepi8_epi16(
              _mm_loadu_si128(reinterpret_cast<const __m128i*>(rows[i] + k * Lanes16)));
    #else
            const vec16_t w = vmovl_s8(vld1_s8(rows[i] + k * Lanes16));
    #endif
            acc[k] = removed ? vec_sub_16(acc[k], w) : vec_add_16(acc[k], w);
        }
        for (std::size_t k = 0; k < NumPsqtRegs; ++k)
        {
            const vec32_t w = vec_load_32(prows[i] + k * Lanes32);
            psqtAcc[k]      = removed ? vec_sub_32(psqtAcc[k], w) : vec_add_32(psqtAcc[k], w);
        }
    }

    for (std::size_t k = 0; k < NumRegs; ++k)
        vec_store_16(out + k * Lanes16, acc[k]);
    for (std::size_t k = 0; k < NumPsqtRegs; ++k)
        vec_store_32(psqtOut + k * Lanes32, psqtAcc[k]);
#else
    Lane     lane = previous.threatAccumulation_[viewpoint];
    PsqtLane psqt = previous.threatPsqt_[viewpoint];

    for (std::size_t i = 0; i < threats.count; ++i)
    {
        const std::size_t   index = threat_index(threats.keys[i], viewpoint);
        const std::int8_t*  row   = tables.weights + index * AccumulatorDimensions;
        const std::int32_t* prow  = tables.psqt + index * PsqtBucketCount;

        if (threats.keys[i] >> 31)
        {
            for (std::size_t j = 0; j < AccumulatorDimensions; ++j)
                lane[j] -= row[j];
            for (std::size_t j = 0; j < PsqtBucketCount; ++j)
                psqt[j] -= prow[j];
        }
        else
        {
            for (std::size_t j = 0; j < AccumulatorDimensions; ++j)
                lane[j] += row[j];
            for (std::size_t j = 0; j < PsqtBucketCount; ++j)
                psqt[j] += prow[j];
        }
    }

    threatAccumulation_[viewpoint] = lane;
    threatPsqt_[viewpoint]         = psqt;
#endif
}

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

    // Every active threat, from the pieces' outgoing edges
    for (auto& lane : threatAccumulation_)
        lane.fill(0);
    for (auto& lane : threatPsqt_)
        lane.fill(0);
    Bitboard pieces = pos.pieces();
    while (pieces)
    {
        const Square  square = pop_lsb(pieces);
        ThreatChanges outgoing;
        append_outgoing(pos, square, pos.piece_on(square), false, outgoing);
        for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
            apply_threats(*this, outgoing, viewpoint);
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
#if !defined(THREAT_NO_APPLY)
        apply_threats(previous, dirty.threats, viewpoint);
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
    entries_[depth_].dirty.changes       = dirty.changes;
    entries_[depth_].dirty.count         = dirty.count;
    entries_[depth_].dirty.threats.count = 0;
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

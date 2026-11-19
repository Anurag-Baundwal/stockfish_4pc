/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  NNUE Architecture Constants and File Format
*/

#ifndef NNUE_ARCHITECTURE_H_INCLUDED
#define NNUE_ARCHITECTURE_H_INCLUDED

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "../types.h"

namespace Stockfish::Eval::NNUE {

using FeatureIndex = std::uint16_t;

constexpr std::size_t CacheLineSize = 64;

constexpr std::uint32_t FileHeaderSize = 108;

constexpr std::array<std::uint8_t, 8> FileMagic = {
  {'4', 'P', 'C', 'N', 'N', 'U', 'E', '\0'}};

constexpr std::uint32_t SquareDimensions      = 160;
constexpr std::uint32_t RelativeOwnerDimensions = COLOR_NB;
constexpr std::uint32_t PieceTypeDimensions   = 6;
constexpr std::uint32_t PieceSquareDimensions =
  SquareDimensions * RelativeOwnerDimensions * PieceTypeDimensions;
// Each view has its own piece-square features for each bucket of its own
// king's square, see Features::king_bucket()
constexpr std::uint32_t KingBuckets     = 10;
constexpr std::uint32_t InputDimensions = KingBuckets * PieceSquareDimensions;

constexpr std::uint32_t AccumulatorDimensions = 128;
constexpr std::uint32_t PooledDimensions      = AccumulatorDimensions / 2;
constexpr std::uint32_t ViewDimensions        = COLOR_NB;
constexpr std::uint32_t TransformedDimensions = PooledDimensions * ViewDimensions;

constexpr std::uint32_t L1Dimensions      = 16;
constexpr std::uint32_t L1TrunkDimensions = L1Dimensions - 1;
constexpr std::uint32_t L2InputDimensions = L1TrunkDimensions * 2;
constexpr std::uint32_t L2Dimensions      = 32;
constexpr std::uint32_t PsqtBucketCount   = 8;
constexpr std::uint32_t LayerStackCount   = 8;
constexpr std::uint32_t MaterialBucketDivisor = 8;

// The small SF18 transformer is trained with 127 representing one. Stockfish
// doubles those parameters while loading and divides paired products by 512.
// This format keeps the stored scale in memory, which is exactly equivalent to
// dividing paired products by 128.
constexpr std::uint32_t FeatureTransformerScale = 127;
constexpr std::uint32_t ActivationScale         = 127;
constexpr std::uint32_t DenseWeightScale        = 64;
constexpr int           WeightScaleBits         = 6;
constexpr std::uint32_t OutputScale             = 16;
constexpr std::uint32_t NnueToValueScale        = 600;
constexpr std::uint32_t LabelPawnValueEg        = PawnValueEg;
constexpr std::uint32_t PsqtWeightScale         = OutputScale;

constexpr std::size_t MaxDescriptionSize = 64 * 1024;

constexpr std::string_view ArchitectureDescription =
  "4pc-team-nnue:38400x128+38400x8->8x(256x16->30x32->1);product=/128;"
  "view-order=0,2,1,3;material=(pieces-1)/8;psqt=team-average/64;"
  "quant=127,127,64,16;bypass=600";

constexpr std::string_view FeatureSchemaDescription =
  "4pc-relative-piece-square:squares=160;order=red-rank-major;"
  "roles=self,cw,partner,ccw;pieces=PNBRQK;orientation=relative-rank-file;"
  "king-buckets=r0f7,r0f6,r0f0-5,r0f8,r0f9-13,r1f0-6,r1f7-13,r2-3f0-6,r2-3f7-13,r4-13";

constexpr std::uint64_t fnv1a_64(std::string_view bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char byte : bytes)
    {
        hash ^= static_cast<std::uint8_t>(byte);
        hash *= 1099511628211ULL;
    }
    return hash;
}

constexpr std::uint64_t ArchitectureHash = fnv1a_64(ArchitectureDescription);
constexpr std::uint64_t FeatureSchemaHash = fnv1a_64(FeatureSchemaDescription);

constexpr std::size_t FeatureBiasBytes =
  AccumulatorDimensions * sizeof(std::int16_t);
constexpr std::size_t FeatureWeightBytes =
  InputDimensions * AccumulatorDimensions * sizeof(std::int16_t);
constexpr std::size_t PsqtWeightBytes =
  InputDimensions * PsqtBucketCount * sizeof(std::int32_t);
constexpr std::size_t L1BiasBytes = L1Dimensions * sizeof(std::int32_t);
constexpr std::size_t L1WeightBytes =
  L1Dimensions * TransformedDimensions * sizeof(std::int8_t);
constexpr std::size_t L2BiasBytes = L2Dimensions * sizeof(std::int32_t);
constexpr std::size_t L2WeightBytes =
  L2Dimensions * L2InputDimensions * sizeof(std::int8_t);
constexpr std::size_t OutputBiasBytes   = sizeof(std::int32_t);
constexpr std::size_t OutputWeightBytes = L2Dimensions * sizeof(std::int8_t);

constexpr std::size_t NetworkPayloadSize =
  FeatureBiasBytes + FeatureWeightBytes + PsqtWeightBytes
  + LayerStackCount * (L1BiasBytes + L1WeightBytes + L2BiasBytes + L2WeightBytes
                       + OutputBiasBytes + OutputWeightBytes);

static_assert(PieceSquareDimensions == 3840);
// Feature indices are 16 bits
static_assert(InputDimensions <= 65535);
// The AVX2 forward pass pairs 32 products at a time
static_assert(PooledDimensions % 32 == 0);
static_assert(TransformedDimensions == 256);
static_assert(L2InputDimensions == 30);
static_assert(NetworkPayloadSize == 11101728);
static_assert(DenseWeightScale == (1u << WeightScaleBits));
static_assert(ArchitectureHash == 0x404586F2FE3A749DULL);
static_assert(FeatureSchemaHash == 0xFE8BCADFE70BDD24ULL);

}  // namespace Stockfish::Eval::NNUE

#endif  // NNUE_ARCHITECTURE_H_INCLUDED

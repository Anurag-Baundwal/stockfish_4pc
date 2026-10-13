/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Quantized NNUE Network
*/

#ifndef NNUE_NETWORK_H_INCLUDED
#define NNUE_NETWORK_H_INCLUDED

#include <array>
#include <cstddef>
#include <cstdint>
#include <new>
#include <string>
#include <vector>

#include "nnue_architecture.h"

namespace Stockfish {

class Position;

namespace Eval::NNUE {

class Accumulator;

// The second layer's 2 x 15 inputs are padded to 32 bytes, one AVX2 register.
// The padding bytes have zero weights.
constexpr std::uint32_t L2PaddedInputDimensions = 32;

template<typename T>
struct CacheAlignedAllocator {
    using value_type = T;

    CacheAlignedAllocator() = default;
    template<typename U>
    CacheAlignedAllocator(const CacheAlignedAllocator<U>&) noexcept {}

    T* allocate(std::size_t n) {
        return static_cast<T*>(::operator new(n * sizeof(T), std::align_val_t(CacheLineSize)));
    }
    void deallocate(T* p, std::size_t) noexcept {
        ::operator delete(p, std::align_val_t(CacheLineSize));
    }

    template<typename U>
    bool operator==(const CacheAlignedAllocator<U>&) const noexcept { return true; }
    template<typename U>
    bool operator!=(const CacheAlignedAllocator<U>&) const noexcept { return false; }
};

template<typename T>
using CacheAlignedVector = std::vector<T, CacheAlignedAllocator<T>>;

struct NetworkMetadata {
    std::string   sourceFile;
    std::string   description;
    std::uint64_t payloadChecksum = 0;
};

class Network {
   public:
    Network() = default;

    // Loading is transactional: a failure reports an error and leaves the
    // previously loaded network untouched.
    bool load(const std::string& fileName, std::string& error);
    bool load_internal(std::string& error);
    void clear() noexcept;

    bool loaded() const noexcept { return loaded_; }
    const NetworkMetadata& metadata() const noexcept { return metadata_; }
    std::uint64_t checksum() const noexcept { return metadata_.payloadChecksum; }

    Value evaluate_full(const Position& pos) const;
    Value evaluate(const Accumulator& accumulator, const Position& pos) const;

    const std::array<std::int16_t, AccumulatorDimensions>& feature_biases() const noexcept {
        return featureBiases_;
    }

    const std::int16_t* feature_weights(FeatureIndex feature) const noexcept {
        return featureWeights_.data() + std::size_t(feature) * AccumulatorDimensions;
    }
    const std::int32_t* psqt_weights(FeatureIndex feature) const noexcept {
        return psqtWeights_.data() + std::size_t(feature) * PsqtBucketCount;
    }

   private:
    bool load_bytes(const std::uint8_t* bytes,
                    std::size_t         size,
                    const std::string&  source,
                    std::string&        error);

    // The dense weights are stored in the order the forward pass reads them,
    // which differs between the SIMD and scalar builds (see nnue_network.cpp).
    struct LayerStack {
        alignas(CacheLineSize) std::array<std::int32_t, L1Dimensions> l1Biases{};
        alignas(CacheLineSize)
          std::array<std::int8_t, L1Dimensions * TransformedDimensions> l1Weights{};
        alignas(CacheLineSize) std::array<std::int32_t, L2Dimensions> l2Biases{};
        alignas(CacheLineSize)
          std::array<std::int8_t, L2Dimensions * L2PaddedInputDimensions> l2Weights{};
        alignas(CacheLineSize) std::array<std::int8_t, L2Dimensions> outputWeights{};
        std::int32_t outputBias = 0;
    };

    std::array<std::int16_t, AccumulatorDimensions> featureBiases_{};
    CacheAlignedVector<std::int16_t>                featureWeights_;
    CacheAlignedVector<std::int32_t>                psqtWeights_;
    std::array<LayerStack, LayerStackCount>         layerStacks_{};

    NetworkMetadata metadata_{};
    bool            loaded_ = false;
};

}  // namespace Eval::NNUE
}  // namespace Stockfish

#endif  // NNUE_NETWORK_H_INCLUDED

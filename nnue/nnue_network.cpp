/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Quantized NNUE Network Implementation
*/

#include "nnue_network.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <utility>

#define INCBIN_SILENCE_BITCODE_WARNING
#include "../incbin/incbin.h"
#include "../evaluate.h"
#include "nnue_accumulator.h"
#include "nnue_features.h"
#include "nnue_simd.h"
#include "../position.h"

// Embed the default efficiently updatable neural network in the engine binary.
INCBIN(EmbeddedNNUE, "nnue/" EvalFileDefaultName);

namespace Stockfish::Eval::NNUE {
namespace {

class ByteReader {
   public:
    ByteReader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}

    std::size_t position() const noexcept { return position_; }
    std::size_t remaining() const noexcept { return size_ - position_; }

    bool read_u8(std::uint8_t& value) noexcept {
        if (remaining() < 1)
            return false;
        value = data_[position_++];
        return true;
    }

    bool read_u16(std::uint16_t& value) noexcept {
        if (remaining() < 2)
            return false;
        value = std::uint16_t(data_[position_]) | (std::uint16_t(data_[position_ + 1]) << 8);
        position_ += 2;
        return true;
    }

    bool read_u32(std::uint32_t& value) noexcept {
        if (remaining() < 4)
            return false;
        value = std::uint32_t(data_[position_]) | (std::uint32_t(data_[position_ + 1]) << 8)
              | (std::uint32_t(data_[position_ + 2]) << 16)
              | (std::uint32_t(data_[position_ + 3]) << 24);
        position_ += 4;
        return true;
    }

    bool read_u64(std::uint64_t& value) noexcept {
        if (remaining() < 8)
            return false;
        value = 0;
        for (unsigned i = 0; i < 8; ++i)
            value |= std::uint64_t(data_[position_ + i]) << (8 * i);
        position_ += 8;
        return true;
    }

    bool read_i8(std::int8_t& value) noexcept {
        std::uint8_t raw;
        if (!read_u8(raw))
            return false;
        std::memcpy(&value, &raw, sizeof(value));
        return true;
    }

    bool read_i16(std::int16_t& value) noexcept {
        std::uint16_t raw;
        if (!read_u16(raw))
            return false;
        std::memcpy(&value, &raw, sizeof(value));
        return true;
    }

    bool read_i32(std::int32_t& value) noexcept {
        std::uint32_t raw;
        if (!read_u32(raw))
            return false;
        std::memcpy(&value, &raw, sizeof(value));
        return true;
    }

    bool read_bytes(std::uint8_t* output, std::size_t count) noexcept {
        if (remaining() < count)
            return false;
        std::memcpy(output, data_ + position_, count);
        position_ += count;
        return true;
    }

    bool skip(std::size_t count) noexcept {
        if (remaining() < count)
            return false;
        position_ += count;
        return true;
    }

    const std::uint8_t* current_data() const noexcept { return data_ + position_; }

   private:
    const std::uint8_t* data_     = nullptr;
    std::size_t         size_     = 0;
    std::size_t         position_ = 0;
};

std::uint64_t payload_hash(const std::uint8_t* data, std::size_t size) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (std::size_t i = 0; i < size; ++i)
    {
        hash ^= data[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

bool valid_utf8(const std::uint8_t* data, std::size_t size) noexcept {
    std::size_t i = 0;
    while (i < size)
    {
        const std::uint8_t lead = data[i++];
        if (lead == 0)
            return false;
        if (lead < 0x80)
            continue;

        unsigned      continuationCount = 0;
        std::uint32_t codePoint         = 0;
        std::uint32_t minimum           = 0;

        if ((lead & 0xE0) == 0xC0)
        {
            continuationCount = 1;
            codePoint         = lead & 0x1F;
            minimum           = 0x80;
        }
        else if ((lead & 0xF0) == 0xE0)
        {
            continuationCount = 2;
            codePoint         = lead & 0x0F;
            minimum           = 0x800;
        }
        else if ((lead & 0xF8) == 0xF0)
        {
            continuationCount = 3;
            codePoint         = lead & 0x07;
            minimum           = 0x10000;
        }
        else
            return false;

        if (size - i < continuationCount)
            return false;

        for (unsigned j = 0; j < continuationCount; ++j)
        {
            const std::uint8_t continuation = data[i++];
            if ((continuation & 0xC0) != 0x80)
                return false;
            codePoint = (codePoint << 6) | (continuation & 0x3F);
        }

        if (codePoint < minimum || codePoint > 0x10FFFF
            || (codePoint >= 0xD800 && codePoint <= 0xDFFF))
            return false;
    }

    return true;
}

[[maybe_unused]] std::uint8_t clipped_activation(std::int32_t value) noexcept {
    return std::uint8_t(std::clamp(value >> WeightScaleBits, 0, 127));
}

// Dense weight layouts. The scalar build keeps the file's row-major order,
// with the second layer padded to 32 inputs. The AVX2 and NEON builds
// broadcast four input bytes at a time against all outputs, as Stockfish
// does, so they store each layer as [input / 4][output][input % 4]. The AVX2
// build also stores its inputs in the byte order its pack instructions leave
// them in, which avoids shuffles at run time; NEON keeps them in order.

// Byte position of transformed feature `input` in the forward pass.
constexpr std::size_t transformed_position(std::size_t input) {
#if defined(NNUE_AVX2)
    // _mm256_packus_epi16 swaps the middle two 8-byte blocks of each 32 bytes.
    constexpr std::size_t BlockOrder[4] = {0, 2, 1, 3};
    const std::size_t     view          = input / PooledDimensions;
    const std::size_t     i             = input % PooledDimensions;
    return view * PooledDimensions + i / 32 * 32 + BlockOrder[i % 32 / 8] * 8 + i % 8;
#else
    return input;
#endif
}

// Byte position of the squared or clipped activation of first-layer output
// `neuron` among the second layer's inputs.
constexpr std::size_t l2_input_position(bool clipped, std::size_t neuron) {
#if defined(NNUE_AVX2)
    // _mm256_packs_epi32 and _mm256_packs_epi16 interleave the 128-bit lanes.
    const std::size_t lane = (neuron / 4) % 2;
    const std::size_t slot = neuron % 4 + (neuron >= 8 ? 4 : 0);
    return lane * 16 + (clipped ? 8 : 0) + slot;
#else
    return (clipped ? 16 : 0) + neuron;
#endif
}

// Byte position of the clipped activation of second-layer output `neuron`.
constexpr std::size_t l2_output_position(std::size_t neuron) {
#if defined(NNUE_AVX2)
    const std::size_t group = neuron / 4;
    return ((group % 2) * 4 + group / 2) * 4 + neuron % 4;
#else
    return neuron;
#endif
}

// Index of the weight from input byte position `input` to `output`.
template<std::size_t Inputs, std::size_t Outputs>
constexpr std::size_t weight_index(std::size_t output, std::size_t input) {
#if defined(NNUE_SIMD)
    return (input / 4) * Outputs * 4 + output * 4 + input % 4;
#else
    return output * Inputs + input;
#endif
}

constexpr bool layouts_are_valid() {
    bool seen[TransformedDimensions] = {};
    for (std::size_t i = 0; i < TransformedDimensions; ++i)
    {
        const std::size_t p = transformed_position(i);
        if (p >= TransformedDimensions || seen[p])
            return false;
        seen[p] = true;
    }

    bool seenL2[L2PaddedInputDimensions] = {};
    for (bool clipped : {false, true})
        for (std::size_t i = 0; i < L1Dimensions; ++i)
        {
            const std::size_t p = l2_input_position(clipped, i);
            if (p >= L2PaddedInputDimensions || seenL2[p])
                return false;
            seenL2[p] = true;
        }

    bool seenOut[L2Dimensions] = {};
    for (std::size_t i = 0; i < L2Dimensions; ++i)
    {
        const std::size_t p = l2_output_position(i);
        if (p >= L2Dimensions || seenOut[p])
            return false;
        seenOut[p] = true;
    }

    return true;
}

static_assert(layouts_are_valid());
static_assert(L1TrunkDimensions == 15 && L1Dimensions == 16 && L2Dimensions == 32);
static_assert(2 * L1Dimensions == L2PaddedInputDimensions);

#if defined(NNUE_AVX2)

void m256_add_dpbusd_epi32(__m256i& acc, __m256i a, __m256i b) {
    #if defined(__AVXVNNI__)
    acc = _mm256_dpbusd_avx_epi32(acc, a, b);
    #elif defined(__AVX512VNNI__) && defined(__AVX512VL__)
    acc = _mm256_dpbusd_epi32(acc, a, b);
    #else
    // Exact: activations are at most 127, so the pair sums cannot saturate.
    const __m256i product = _mm256_maddubs_epi16(a, b);
    acc = _mm256_add_epi32(acc, _mm256_madd_epi16(product, _mm256_set1_epi16(1)));
    #endif
}

int m256_hadd(__m256i sum) {
    __m128i sum128 = _mm_add_epi32(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
    sum128         = _mm_add_epi32(sum128, _mm_shuffle_epi32(sum128, _MM_SHUFFLE(1, 0, 3, 2)));
    sum128         = _mm_add_epi32(sum128, _mm_shuffle_epi32(sum128, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm_cvtsi128_si32(sum128);
}

// output = biases + weights * input, with the weights stored by weight_index().
// Splits independent partial sums shorten the dpbusd dependency chains.
template<std::size_t Inputs, std::size_t Outputs, std::size_t Splits>
void affine_transform(const std::uint8_t* input,
                      const std::int8_t*  weights,
                      const std::int32_t* biases,
                      __m256i*            output) {
    constexpr std::size_t NumRegs   = Outputs / 8;
    constexpr std::size_t NumChunks = Inputs / 4;
    static_assert(Outputs % 8 == 0 && Inputs % 4 == 0 && NumChunks % Splits == 0);

    __m256i acc[Splits][NumRegs];
    for (std::size_t k = 0; k < NumRegs; ++k)
    {
        acc[0][k] = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(biases) + k);
        for (std::size_t s = 1; s < Splits; ++s)
            acc[s][k] = _mm256_setzero_si256();
    }

    for (std::size_t chunk = 0; chunk < NumChunks; chunk += Splits)
        for (std::size_t s = 0; s < Splits; ++s)
        {
            std::int32_t fourInputs;
            std::memcpy(&fourInputs, input + (chunk + s) * 4, sizeof(fourInputs));
            const __m256i in     = _mm256_set1_epi32(fourInputs);
            const auto*   column = reinterpret_cast<const __m256i*>(weights + (chunk + s) * Outputs * 4);
            for (std::size_t k = 0; k < NumRegs; ++k)
                m256_add_dpbusd_epi32(acc[s][k], in, _mm256_loadu_si256(column + k));
        }

    for (std::size_t k = 0; k < NumRegs; ++k)
    {
        for (std::size_t s = 1; s < Splits; ++s)
            acc[0][k] = _mm256_add_epi32(acc[0][k], acc[s][k]);
        output[k] = acc[0][k];
    }
}

#elif defined(NNUE_NEON)

// acc += the dot product of each 4-byte group of a with the same group of b.
// Activations are at most 127, so they can be read as signed bytes.
int32x4_t neon_dot(int32x4_t acc, int8x16_t a, int8x16_t b) {
    #if defined(__ARM_FEATURE_DOTPROD)
    return vdotq_s32(acc, a, b);
    #else
    // Exact: a pair of products is at most 2 * 127 * 128 in magnitude.
    const int16x8_t product0 = vmull_s8(vget_low_s8(a), vget_low_s8(b));
    const int16x8_t product1 = vmull_high_s8(a, b);
    return vpadalq_s16(acc, vpaddq_s16(product0, product1));
    #endif
}

// As neon_dot(), with every group of b replaced by its group number Lane.
template<int Lane>
int32x4_t neon_dot_lane(int32x4_t acc, int8x16_t a, int8x16_t b) {
    #if defined(__ARM_FEATURE_DOTPROD)
    return vdotq_laneq_s32(acc, a, b, Lane);
    #else
    return neon_dot(acc, a, vreinterpretq_s8_s32(vdupq_laneq_s32(vreinterpretq_s32_s8(b), Lane)));
    #endif
}

// output = biases + weights * input, with the weights stored by weight_index().
// Each 16-byte load of the input serves four steps, one per 4-byte lane.
template<std::size_t Inputs, std::size_t Outputs, std::size_t Splits>
void affine_transform(const std::uint8_t* input,
                      const std::int8_t*  weights,
                      const std::int32_t* biases,
                      int32x4_t*          output) {
    constexpr std::size_t NumRegs   = Outputs / 4;
    constexpr std::size_t NumGroups = Inputs / 16;
    constexpr std::size_t Column    = Outputs * 4;  // weight bytes per four inputs
    static_assert(Outputs % 4 == 0 && Inputs % 16 == 0 && NumGroups % Splits == 0);

    int32x4_t acc[Splits][NumRegs];
    for (std::size_t k = 0; k < NumRegs; ++k)
    {
        acc[0][k] = vld1q_s32(biases + 4 * k);
        for (std::size_t s = 1; s < Splits; ++s)
            acc[s][k] = vdupq_n_s32(0);
    }

    for (std::size_t group = 0; group < NumGroups; group += Splits)
        for (std::size_t s = 0; s < Splits; ++s)
        {
            const int8x16_t    in = vreinterpretq_s8_u8(vld1q_u8(input + (group + s) * 16));
            const std::int8_t* w  = weights + (group + s) * 4 * Column;
            for (std::size_t k = 0; k < NumRegs; ++k)
                acc[s][k] = neon_dot_lane<0>(acc[s][k], vld1q_s8(w + 0 * Column + 16 * k), in);
            for (std::size_t k = 0; k < NumRegs; ++k)
                acc[s][k] = neon_dot_lane<1>(acc[s][k], vld1q_s8(w + 1 * Column + 16 * k), in);
            for (std::size_t k = 0; k < NumRegs; ++k)
                acc[s][k] = neon_dot_lane<2>(acc[s][k], vld1q_s8(w + 2 * Column + 16 * k), in);
            for (std::size_t k = 0; k < NumRegs; ++k)
                acc[s][k] = neon_dot_lane<3>(acc[s][k], vld1q_s8(w + 3 * Column + 16 * k), in);
        }

    for (std::size_t k = 0; k < NumRegs; ++k)
    {
        for (std::size_t s = 1; s < Splits; ++s)
            acc[0][k] = vaddq_s32(acc[0][k], acc[s][k]);
        output[k] = acc[0][k];
    }
}

#endif

}  // namespace

bool Network::load(const std::string& fileName, std::string& error) {
    error.clear();
    if (fileName.empty())
    {
        error = "NNUE network filename is empty";
        return false;
    }

    std::ifstream stream(fileName, std::ios::binary | std::ios::ate);
    if (!stream)
    {
        error = "unable to open NNUE network '" + fileName + "'";
        return false;
    }

    const std::streampos end = stream.tellg();
    if (end < 0)
    {
        error = "unable to determine NNUE network size";
        return false;
    }

    const auto fileSize = static_cast<std::uint64_t>(end);
    const auto maximumSize =
      std::uint64_t(FileHeaderSize) + MaxDescriptionSize + NetworkPayloadSize;
    if (fileSize < FileHeaderSize || fileSize > maximumSize)
    {
        error = "NNUE network has an invalid file size";
        return false;
    }

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(fileSize), std::uint8_t{});
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
    if (!stream || std::size_t(stream.gcount()) != bytes.size())
    {
        error = "failed while reading NNUE network";
        return false;
    }

    Network candidate;
    if (!candidate.load_bytes(bytes.data(), bytes.size(), fileName, error))
        return false;

    *this = std::move(candidate);
    return true;
}

bool Network::load_internal(std::string& error) {
    Network candidate;
    if (!candidate.load_bytes(gEmbeddedNNUEData, gEmbeddedNNUESize, EvalFileDefaultName, error))
        return false;

    *this = std::move(candidate);
    return true;
}

void Network::clear() noexcept {
    featureBiases_.fill(0);
    featureWeights_.clear();
    psqtWeights_.clear();
    layerStacks_ = {};
    metadata_ = {};
    loaded_   = false;
}

bool Network::load_bytes(const std::uint8_t* bytes,
                         std::size_t         size,
                         const std::string&  source,
                         std::string&        error) {
    auto reject = [&](const std::string& reason) {
        error = "invalid NNUE network: " + reason;
        return false;
    };

    ByteReader header(bytes, size);
    std::array<std::uint8_t, FileMagic.size()> magic{};
    if (!header.read_bytes(magic.data(), magic.size()) || magic != FileMagic)
        return reject("bad magic");

    std::uint32_t headerSize;
    std::uint64_t architectureHash, featureHash;
    std::uint32_t inputDimensions, accumulatorDimensions, transformedDimensions;
    std::uint32_t l1Dimensions, l2InputDimensions, l2Dimensions;
    std::uint32_t featureScale, activationScale, denseScale, outputScale, pawnValueEg;
    std::uint32_t psqtBucketCount, layerStackCount, materialBucketDivisor, psqtWeightScale;
    std::uint32_t descriptionSize;
    std::uint64_t payloadSize, expectedChecksum;

    if (!header.read_u32(headerSize)
        || !header.read_u64(architectureHash) || !header.read_u64(featureHash)
        || !header.read_u32(inputDimensions) || !header.read_u32(accumulatorDimensions)
        || !header.read_u32(transformedDimensions) || !header.read_u32(l1Dimensions)
        || !header.read_u32(l2InputDimensions) || !header.read_u32(l2Dimensions)
        || !header.read_u32(featureScale) || !header.read_u32(activationScale)
        || !header.read_u32(denseScale) || !header.read_u32(outputScale)
        || !header.read_u32(pawnValueEg) || !header.read_u32(psqtBucketCount)
        || !header.read_u32(layerStackCount) || !header.read_u32(materialBucketDivisor)
        || !header.read_u32(psqtWeightScale) || !header.read_u32(descriptionSize)
        || !header.read_u64(payloadSize) || !header.read_u64(expectedChecksum))
        return reject("truncated header");

    if (header.position() != FileHeaderSize || headerSize != FileHeaderSize)
        return reject("unsupported header size");
    if (architectureHash != ArchitectureHash)
        return reject("architecture hash mismatch");
    if (featureHash != FeatureSchemaHash)
        return reject("feature schema hash mismatch");
    if (inputDimensions != InputDimensions || accumulatorDimensions != AccumulatorDimensions
        || transformedDimensions != TransformedDimensions || l1Dimensions != L1Dimensions
        || l2InputDimensions != L2InputDimensions || l2Dimensions != L2Dimensions)
        return reject("tensor dimensions mismatch");
    if (featureScale != FeatureTransformerScale || activationScale != ActivationScale
        || denseScale != DenseWeightScale || outputScale != OutputScale
        || pawnValueEg != LabelPawnValueEg)
        return reject("quantization constants mismatch");
    if (psqtBucketCount != PsqtBucketCount || layerStackCount != LayerStackCount
        || materialBucketDivisor != MaterialBucketDivisor || psqtWeightScale != PsqtWeightScale)
        return reject("PSQT constants mismatch");
    if (descriptionSize > MaxDescriptionSize)
        return reject("description is too large");
    if (payloadSize != NetworkPayloadSize)
        return reject("payload size mismatch");

    const std::uint64_t expectedFileSize =
      std::uint64_t(FileHeaderSize) + descriptionSize + payloadSize;
    if (size != expectedFileSize)
        return reject(size < expectedFileSize ? "truncated file" : "trailing bytes");

    const std::uint8_t* descriptionData = bytes + FileHeaderSize;
    if (!valid_utf8(descriptionData, descriptionSize))
        return reject("description is not valid UTF-8");

    const std::uint8_t* payload = descriptionData + descriptionSize;
    if (payload_hash(payload, NetworkPayloadSize) != expectedChecksum)
        return reject("payload checksum mismatch");

    ByteReader tensors(payload, NetworkPayloadSize);
    for (std::int16_t& value : featureBiases_)
        if (!tensors.read_i16(value))
            return reject("truncated feature biases");

    featureWeights_.resize(std::size_t(InputDimensions) * AccumulatorDimensions);
    for (std::int16_t& value : featureWeights_)
        if (!tensors.read_i16(value))
            return reject("truncated feature weights");

    psqtWeights_.resize(std::size_t(InputDimensions) * PsqtBucketCount);
    for (std::int32_t& value : psqtWeights_)
        if (!tensors.read_i32(value))
            return reject("truncated PSQT weights");

    for (LayerStack& stack : layerStacks_)
    {
        for (std::int32_t& value : stack.l1Biases)
            if (!tensors.read_i32(value)) return reject("truncated first-layer biases");
        for (std::size_t output = 0; output < L1Dimensions; ++output)
            for (std::size_t input = 0; input < TransformedDimensions; ++input)
                if (!tensors.read_i8(stack.l1Weights[weight_index<TransformedDimensions, L1Dimensions>(
                      output, transformed_position(input))]))
                    return reject("truncated first-layer weights");
        for (std::int32_t& value : stack.l2Biases)
            if (!tensors.read_i32(value)) return reject("truncated second-layer biases");
        stack.l2Weights.fill(0);
        for (std::size_t output = 0; output < L2Dimensions; ++output)
            for (std::size_t input = 0; input < L2InputDimensions; ++input)
            {
                const bool        clipped = input >= L1TrunkDimensions;
                const std::size_t neuron  = clipped ? input - L1TrunkDimensions : input;
                if (!tensors.read_i8(stack.l2Weights[weight_index<L2PaddedInputDimensions, L2Dimensions>(
                      output, l2_input_position(clipped, neuron))]))
                    return reject("truncated second-layer weights");
            }
        if (!tensors.read_i32(stack.outputBias)) return reject("truncated output bias");
        for (std::size_t input = 0; input < L2Dimensions; ++input)
            if (!tensors.read_i8(stack.outputWeights[l2_output_position(input)]))
                return reject("truncated output weights");
    }

    if (tensors.remaining() != 0)
        return reject("unconsumed payload bytes");

    metadata_.sourceFile      = source;
    metadata_.description     =
      std::string(reinterpret_cast<const char*>(descriptionData), descriptionSize);
    metadata_.payloadChecksum = expectedChecksum;
    loaded_                   = true;
    error.clear();
    return true;
}

Value Network::evaluate_full(const Position& pos) const {
    if (!loaded_)
        return VALUE_NONE;

    Accumulator accumulator;
    accumulator.refresh(pos, *this);
    return evaluate(accumulator, pos);
}

Value Network::evaluate(const Accumulator& accumulator, const Position& pos) const {
    const Color sideToMove = pos.side_to_move();
    if (!loaded_ || !accumulator.valid_for(*this) || sideToMove < RED || sideToMove >= COLOR_NB)
        return VALUE_NONE;

    const auto        order  = Features::view_order(sideToMove);
    const std::size_t bucket = std::min<std::size_t>(
      (std::max(pos.count<ALL_PIECES>(), 1) - 1) / MaterialBucketDivisor,
      PsqtBucketCount - 1);
    const LayerStack& stack = layerStacks_[bucket];

    alignas(CacheLineSize) std::array<std::uint8_t, TransformedDimensions> transformed;
    alignas(CacheLineSize) std::array<std::uint8_t, L2PaddedInputDimensions> l2Input;
    std::int32_t trunkBypass;
    std::int32_t output;

#if defined(NNUE_AVX2)
    const __m256i zero = _mm256_setzero_si256();
    const __m256i one  = _mm256_set1_epi16(FeatureTransformerScale);

    // Registers of 16 lanes in each half of a view's accumulator
    constexpr std::size_t HalfRegs = PooledDimensions / 16;

    const __m256i threatMask = _mm256_set1_epi16(std::int16_t(ThreatMask));
    for (std::size_t view = 0; view < ViewDimensions; ++view)
    {
        const auto* lane =
          reinterpret_cast<const __m256i*>(accumulator.accumulation_[order[view]].data());
        const auto* threat =
          reinterpret_cast<const __m256i*>(accumulator.threatAccumulation_[order[view]].data());
        auto load = [&](std::size_t r) {
            return _mm256_add_epi16(_mm256_loadu_si256(lane + r),
                                    _mm256_and_si256(_mm256_loadu_si256(threat + r), threatMask));
        };

        for (std::size_t j = 0; j < HalfRegs; j += 2)
        {
            __m256i products[2];
            for (std::size_t k = 0; k < 2; ++k)
            {
                const __m256i first =
                  _mm256_min_epi16(_mm256_max_epi16(load(j + k), zero), one);
                const __m256i second =
                  _mm256_min_epi16(_mm256_max_epi16(load(HalfRegs + j + k), zero), one);
                products[k] = _mm256_srli_epi16(_mm256_mullo_epi16(first, second), 7);  // / 128
            }
            _mm256_storeu_si256(
              reinterpret_cast<__m256i*>(transformed.data() + view * PooledDimensions + j * 16),
              _mm256_packus_epi16(products[0], products[1]));
        }
    }

    __m256i l1[L1Dimensions / 8];
    affine_transform<TransformedDimensions, L1Dimensions, 4>(
      transformed.data(), stack.l1Weights.data(), stack.l1Biases.data(), l1);
    trunkBypass = _mm256_extract_epi32(l1[1], 7);

    // Saturating to 16 bits keeps both activations exact, because each one
    // reaches its cap of 127 well inside the 16-bit range. _mm256_mulhi_epi16
    // supplies 16 bits of the square's shift.
    const __m256i words   = _mm256_packs_epi32(l1[0], l1[1]);
    const __m256i squared = _mm256_srli_epi16(_mm256_mulhi_epi16(words, words),
                                              2 * WeightScaleBits + 7 - 16);
    const __m256i clipped = _mm256_srai_epi16(words, WeightScaleBits);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(l2Input.data()),
                        _mm256_max_epi8(_mm256_packs_epi16(squared, clipped), zero));

    __m256i l2[L2Dimensions / 8];
    affine_transform<L2PaddedInputDimensions, L2Dimensions, 2>(
      l2Input.data(), stack.l2Weights.data(), stack.l2Biases.data(), l2);

    const __m256i l2Low  = _mm256_srai_epi16(_mm256_packs_epi32(l2[0], l2[1]), WeightScaleBits);
    const __m256i l2High = _mm256_srai_epi16(_mm256_packs_epi32(l2[2], l2[3]), WeightScaleBits);
    const __m256i l2Activation = _mm256_max_epi8(_mm256_packs_epi16(l2Low, l2High), zero);

    __m256i outputSum = zero;
    m256_add_dpbusd_epi32(outputSum, l2Activation,
                          _mm256_loadu_si256(reinterpret_cast<const __m256i*>(stack.outputWeights.data())));
    output = stack.outputBias + m256_hadd(outputSum);
#elif defined(NNUE_NEON)
    const int16x8_t zero = vdupq_n_s16(0);
    const int16x8_t one  = vdupq_n_s16(FeatureTransformerScale);

    const int16x8_t threatMask = vdupq_n_s16(std::int16_t(ThreatMask));
    for (std::size_t view = 0; view < ViewDimensions; ++view)
    {
        const std::int16_t* lane   = accumulator.accumulation_[order[view]].data();
        const std::int16_t* threat = accumulator.threatAccumulation_[order[view]].data();
        auto load = [&](std::size_t r) {
            return vaddq_s16(vld1q_s16(lane + r), vandq_s16(vld1q_s16(threat + r), threatMask));
        };

        for (std::size_t i = 0; i < PooledDimensions; i += 16)
        {
            uint16x8_t products[2];
            for (std::size_t k = 0; k < 2; ++k)
            {
                const int16x8_t first  = vminq_s16(vmaxq_s16(load(i + 8 * k), zero), one);
                const int16x8_t second = vminq_s16(
                  vmaxq_s16(load(PooledDimensions + i + 8 * k), zero), one);
                products[k] = vshrq_n_u16(vreinterpretq_u16_s16(vmulq_s16(first, second)), 7);  // / 128
            }
            vst1q_u8(transformed.data() + view * PooledDimensions + i,
                     vcombine_u8(vmovn_u16(products[0]), vmovn_u16(products[1])));
        }
    }

    int32x4_t l1[L1Dimensions / 4];
    affine_transform<TransformedDimensions, L1Dimensions, 2>(
      transformed.data(), stack.l1Weights.data(), stack.l1Biases.data(), l1);
    trunkBypass = vgetq_lane_s32(l1[3], 3);

    // As in the AVX2 code, saturating to 16 bits keeps both activations
    // exact. vqdmulhq_s16 doubles the product, so it supplies 15 bits of the
    // square's shift.
    for (std::size_t k = 0; k < 2; ++k)
    {
        const int16x8_t words   = vcombine_s16(vqmovn_s32(l1[2 * k]), vqmovn_s32(l1[2 * k + 1]));
        const int16x8_t squared = vshrq_n_s16(vqdmulhq_s16(words, words), 2 * WeightScaleBits + 7 - 15);
        const int16x8_t clipped = vshrq_n_s16(words, WeightScaleBits);
        vst1_s8(reinterpret_cast<std::int8_t*>(l2Input.data()) + 8 * k, vqmovn_s16(squared));
        vst1_s8(reinterpret_cast<std::int8_t*>(l2Input.data()) + 16 + 8 * k,
                vmax_s8(vqmovn_s16(clipped), vdup_n_s8(0)));
    }

    int32x4_t l2[L2Dimensions / 4];
    affine_transform<L2PaddedInputDimensions, L2Dimensions, 1>(
      l2Input.data(), stack.l2Weights.data(), stack.l2Biases.data(), l2);

    int32x4_t outputSum = vdupq_n_s32(0);
    for (std::size_t k = 0; k < 2; ++k)
    {
        const int16x8_t low  = vshrq_n_s16(vcombine_s16(vqmovn_s32(l2[4 * k]), vqmovn_s32(l2[4 * k + 1])),
                                           WeightScaleBits);
        const int16x8_t high = vshrq_n_s16(vcombine_s16(vqmovn_s32(l2[4 * k + 2]), vqmovn_s32(l2[4 * k + 3])),
                                           WeightScaleBits);
        const int8x16_t l2Activation =
          vmaxq_s8(vcombine_s8(vqmovn_s16(low), vqmovn_s16(high)), vdupq_n_s8(0));
        outputSum = neon_dot(outputSum, l2Activation, vld1q_s8(stack.outputWeights.data() + 16 * k));
    }
    output = stack.outputBias + vaddvq_s32(outputSum);
#else
    for (std::size_t view = 0; view < ViewDimensions; ++view)
    {
        const Accumulator::Lane& lane = accumulator.accumulation_[order[view]];
        const std::size_t outputOffset = view * PooledDimensions;

        for (std::size_t i = 0; i < PooledDimensions; ++i)
        {
            const std::int32_t first =
              std::clamp<std::int32_t>(lane[i], 0, FeatureTransformerScale);
            const std::int32_t second = std::clamp<std::int32_t>(
              lane[i + PooledDimensions], 0, FeatureTransformerScale);
            transformed[transformed_position(outputOffset + i)] =
              std::uint8_t((first * second) / 128);
        }
    }

    std::array<std::int32_t, L1Dimensions> l1{};
    for (std::size_t out = 0; out < L1Dimensions; ++out)
    {
        std::int32_t sum = stack.l1Biases[out];
        for (std::size_t input = 0; input < TransformedDimensions; ++input)
            sum += std::int32_t(stack.l1Weights[weight_index<TransformedDimensions, L1Dimensions>(out, input)])
                 * transformed[input];
        l1[out] = sum;
    }
    trunkBypass = l1[L1TrunkDimensions];

    l2Input.fill(0);
    for (std::size_t i = 0; i < L1TrunkDimensions; ++i)
    {
        const std::int64_t square = std::int64_t(l1[i]) * l1[i];
        l2Input[l2_input_position(false, i)] =
          // Really should be /127 but we need to make it fast so we right-shift
          // by an extra 7 bits instead. Needs to be accounted for in the trainer.
          std::uint8_t(std::min<std::int64_t>(127, square >> (2 * WeightScaleBits + 7)));
        l2Input[l2_input_position(true, i)] = clipped_activation(l1[i]);
    }

    std::array<std::uint8_t, L2Dimensions> l2Activation{};
    for (std::size_t out = 0; out < L2Dimensions; ++out)
    {
        std::int32_t sum = stack.l2Biases[out];
        for (std::size_t input = 0; input < L2PaddedInputDimensions; ++input)
            sum += std::int32_t(stack.l2Weights[weight_index<L2PaddedInputDimensions, L2Dimensions>(out, input)])
                 * l2Input[input];
        l2Activation[l2_output_position(out)] = clipped_activation(sum);
    }

    output = stack.outputBias;
    for (std::size_t input = 0; input < L2Dimensions; ++input)
        output += std::int32_t(stack.outputWeights[input]) * l2Activation[input];
#endif

    const std::int64_t bypass =
      std::int64_t(trunkBypass) * (NnueToValueScale * OutputScale)
      / (ActivationScale * DenseWeightScale);
    const auto& psqt = accumulator.psqtAccumulation_;
    const auto&        threatPsqt = accumulator.threatPsqt_;
    const std::int64_t psqtRaw = psqt[order[0]][bucket] + psqt[order[1]][bucket]
                               - psqt[order[2]][bucket] - psqt[order[3]][bucket]
                               + ((threatPsqt[order[0]][bucket] + threatPsqt[order[1]][bucket]
                                   - threatPsqt[order[2]][bucket] - threatPsqt[order[3]][bucket])
                                  & ThreatMask);
    const std::int64_t psqtValue = psqtRaw / (4 * PsqtWeightScale);
    const Value value = Value((output + bypass) / OutputScale + psqtValue);

    return std::clamp(value, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);
}

}  // namespace Stockfish::Eval::NNUE

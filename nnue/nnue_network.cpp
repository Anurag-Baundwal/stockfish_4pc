/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Quantized NNUE Network Implementation
*/

#include "nnue_network.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <utility>

#include "nnue_accumulator.h"
#include "nnue_features.h"
#include "../position.h"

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

std::int64_t arithmetic_shift_right(std::int64_t value, unsigned bits) noexcept {
    const std::int64_t divisor = std::int64_t(1) << bits;
    return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
}

std::uint8_t clipped_activation(std::int64_t value) noexcept {
    return std::uint8_t(std::clamp<std::int64_t>(arithmetic_shift_right(value, 6), 0, 127));
}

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
    if (!candidate.load_bytes(bytes, fileName, error))
        return false;

    *this = std::move(candidate);
    return true;
}

void Network::clear() noexcept {
    featureBiases_.fill(0);
    featureWeights_.clear();
    l1Biases_.fill(0);
    l1Weights_.fill(0);
    l2Biases_.fill(0);
    l2Weights_.fill(0);
    outputBias_ = 0;
    outputWeights_.fill(0);
    metadata_ = {};
    loaded_   = false;
}

bool Network::load_bytes(const std::vector<std::uint8_t>& bytes,
                         const std::string&               source,
                         std::string&                     error) {
    auto reject = [&](const std::string& reason) {
        error = "invalid NNUE network: " + reason;
        return false;
    };

    ByteReader header(bytes.data(), bytes.size());
    std::array<std::uint8_t, FileMagic.size()> magic{};
    if (!header.read_bytes(magic.data(), magic.size()) || magic != FileMagic)
        return reject("bad magic");

    std::uint32_t version, headerSize;
    std::uint64_t architectureHash, featureHash;
    std::uint32_t inputDimensions, accumulatorDimensions, transformedDimensions;
    std::uint32_t l1Dimensions, l2InputDimensions, l2Dimensions;
    std::uint32_t featureScale, activationScale, denseScale, outputScale, pawnValueEg;
    std::uint32_t descriptionSize;
    std::uint64_t payloadSize, expectedChecksum;

    if (!header.read_u32(version) || !header.read_u32(headerSize)
        || !header.read_u64(architectureHash) || !header.read_u64(featureHash)
        || !header.read_u32(inputDimensions) || !header.read_u32(accumulatorDimensions)
        || !header.read_u32(transformedDimensions) || !header.read_u32(l1Dimensions)
        || !header.read_u32(l2InputDimensions) || !header.read_u32(l2Dimensions)
        || !header.read_u32(featureScale) || !header.read_u32(activationScale)
        || !header.read_u32(denseScale) || !header.read_u32(outputScale)
        || !header.read_u32(pawnValueEg) || !header.read_u32(descriptionSize)
        || !header.read_u64(payloadSize) || !header.read_u64(expectedChecksum))
        return reject("truncated header");

    if (header.position() != FileHeaderSize || headerSize != FileHeaderSize)
        return reject("unsupported header size");
    if (version != FileVersion)
        return reject("unsupported version");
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
    if (descriptionSize > MaxDescriptionSize)
        return reject("description is too large");
    if (payloadSize != NetworkPayloadSize)
        return reject("payload size mismatch");

    const std::uint64_t expectedFileSize =
      std::uint64_t(FileHeaderSize) + descriptionSize + payloadSize;
    if (bytes.size() != expectedFileSize)
        return reject(bytes.size() < expectedFileSize ? "truncated file" : "trailing bytes");

    const std::uint8_t* descriptionData = bytes.data() + FileHeaderSize;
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

    for (std::int32_t& value : l1Biases_)
        if (!tensors.read_i32(value))
            return reject("truncated first-layer biases");
    for (std::int8_t& value : l1Weights_)
        if (!tensors.read_i8(value))
            return reject("truncated first-layer weights");

    for (std::int32_t& value : l2Biases_)
        if (!tensors.read_i32(value))
            return reject("truncated second-layer biases");
    for (std::int8_t& value : l2Weights_)
        if (!tensors.read_i8(value))
            return reject("truncated second-layer weights");

    if (!tensors.read_i32(outputBias_))
        return reject("truncated output bias");
    for (std::int8_t& value : outputWeights_)
        if (!tensors.read_i8(value))
            return reject("truncated output weights");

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
    return evaluate(accumulator, pos.side_to_move());
}

Value Network::evaluate(const Accumulator& accumulator, Color sideToMove) const {
    if (!loaded_ || !accumulator.valid_for(*this) || sideToMove < RED || sideToMove >= COLOR_NB)
        return VALUE_NONE;

    std::array<std::uint8_t, TransformedDimensions> transformed{};
    const auto                                     order = Features::view_order(sideToMove);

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
            transformed[outputOffset + i] =
              std::uint8_t((first * second) / 128);
        }
    }

    std::array<std::int64_t, L1Dimensions> l1{};
    for (std::size_t output = 0; output < L1Dimensions; ++output)
    {
        std::int64_t sum = l1Biases_[output];
        const std::size_t weightOffset = output * TransformedDimensions;
        for (std::size_t input = 0; input < TransformedDimensions; ++input)
            sum += std::int32_t(l1Weights_[weightOffset + input]) * transformed[input];
        l1[output] = sum;
    }

    std::array<std::uint8_t, L2InputDimensions> l2Input{};
    for (std::size_t i = 0; i < L1TrunkDimensions; ++i)
    {
        const std::int64_t square = l1[i] * l1[i];
        l2Input[i] = std::uint8_t(std::min<std::int64_t>(127, square >> 19));
        l2Input[L1TrunkDimensions + i] = clipped_activation(l1[i]);
    }

    std::array<std::uint8_t, L2Dimensions> l2Activation{};
    for (std::size_t output = 0; output < L2Dimensions; ++output)
    {
        std::int64_t sum = l2Biases_[output];
        const std::size_t weightOffset = output * L2InputDimensions;
        for (std::size_t input = 0; input < L2InputDimensions; ++input)
            sum += std::int32_t(l2Weights_[weightOffset + input]) * l2Input[input];
        l2Activation[output] = clipped_activation(sum);
    }

    std::int64_t output = outputBias_;
    for (std::size_t input = 0; input < L2Dimensions; ++input)
        output += std::int32_t(outputWeights_[input]) * l2Activation[input];

    const std::int64_t bypass =
      l1[L1TrunkDimensions] * (NnueToValueScale * OutputScale)
      / (ActivationScale * DenseWeightScale);
    const Value value = Value((output + bypass) / OutputScale);

    return std::clamp(value, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);
}

}  // namespace Stockfish::Eval::NNUE

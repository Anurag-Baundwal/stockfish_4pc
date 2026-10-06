/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  I/O Stream Handlers for Training Data (.bin and .plain)
*/

#ifndef TOOLS_SFEN_STREAM_H_INCLUDED
#define TOOLS_SFEN_STREAM_H_INCLUDED

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include "packed_sfen.h"

namespace Stockfish::Tools {

enum class SfenOutputType {
    Bin,
    Plain
};

inline bool ends_with(const std::string& lhs, const std::string& end) {
    return lhs.size() >= end.size() &&
           std::equal(end.rbegin(), end.rend(), lhs.rbegin());
}

inline std::string filename_with_extension(const std::string& filename, const std::string& ext) {
    return ends_with(filename, "." + ext) ? filename : filename + "." + ext;
}

// 64-bit FNV-1a checksum calculation
class Fnv1a64 {
   public:
    constexpr Fnv1a64() : hash(14695981039346656037ULL) {}

    void update(const void* data, size_t bytes) {
        const auto* ptr = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < bytes; ++i)
        {
            hash ^= ptr[i];
            hash *= 1099511628211ULL;
        }
    }

    uint64_t value() const { return hash; }

   private:
    uint64_t hash;
};

// ----------------------------------------------------------------------------
// Output Streams
// ----------------------------------------------------------------------------

struct BasicSfenOutputStream {
    virtual void write(const PSVector& sfens) = 0;
    virtual ~BasicSfenOutputStream() = default;
};

// Outputs NNUEDAT2 .bin files with header and checksum
class BinSfenOutputStream : public BasicSfenOutputStream {
   public:
    static inline const std::string extension = "bin";

    explicit BinSfenOutputStream(const std::string& filename) :
        path(filename_with_extension(filename, extension)),
        recordsWritten(0) {
        stream.open(path, std::ios::binary | std::ios::in | std::ios::out);
        if (!stream.is_open())
        {
            stream.clear();
            stream.open(path, std::ios::binary | std::ios::out | std::ios::trunc);
            write_placeholder_header();
        }
        else
        {
            // Read existing header to append cleanly
            BinHeader existing{};
            if (stream.read(reinterpret_cast<char*>(&existing), sizeof(BinHeader)) &&
                std::memcmp(existing.magic, "NNUEDAT2", 8) == 0 &&
                existing.schema == NNUEDAT2_SCHEMA)
            {
                recordsWritten = existing.count;
                // Recompute checksum over existing payload
                std::vector<uint8_t> buffer(188 * 1024);
                while (stream.read(reinterpret_cast<char*>(buffer.data()), buffer.size()))
                    checksum.update(buffer.data(), stream.gcount());
                if (stream.gcount() > 0)
                    checksum.update(buffer.data(), stream.gcount());
                stream.clear();
                stream.seekp(0, std::ios::end);
            }
            else
            {
                stream.close();
                stream.open(path, std::ios::binary | std::ios::out | std::ios::trunc);
                write_placeholder_header();
            }
        }
    }

    ~BinSfenOutputStream() override {
        finalize_header();
    }

    void write(const PSVector& sfens) override {
        if (sfens.empty() || !stream.is_open())
            return;

        const size_t byteSize = sfens.size() * sizeof(PackedSfenValue);
        stream.write(reinterpret_cast<const char*>(sfens.data()), byteSize);
        checksum.update(sfens.data(), byteSize);
        recordsWritten += sfens.size();
    }

   private:
    void write_placeholder_header() {
        BinHeader header{};
        std::memcpy(header.magic, "NNUEDAT2", 8);
        header.count    = 0;
        header.schema   = NNUEDAT2_SCHEMA;
        header.checksum = 0;
        stream.write(reinterpret_cast<const char*>(&header), sizeof(BinHeader));
    }

    void finalize_header() {
        if (!stream.is_open())
            return;

        stream.seekp(0, std::ios::beg);
        BinHeader header{};
        std::memcpy(header.magic, "NNUEDAT2", 8);
        header.count    = recordsWritten;
        header.schema   = NNUEDAT2_SCHEMA;
        header.checksum = checksum.value();

        stream.write(reinterpret_cast<const char*>(&header), sizeof(BinHeader));
        stream.flush();
        stream.close();
    }

    std::string   path;
    std::fstream  stream;
    uint64_t      recordsWritten;
    Fnv1a64       checksum;
};

// Outputs plain text (.plain) for debugging and verification
class PlainSfenOutputStream : public BasicSfenOutputStream {
   public:
    static inline const std::string extension = "plain";

    explicit PlainSfenOutputStream(const std::string& filename) :
        stream(filename_with_extension(filename, extension), std::ios::out | std::ios::app) {}

    void write(const PSVector& sfens) override {
        for (const auto& p : sfens)
        {
            stream << "fen_dense ";
            for (size_t i = 0; i < DENSE_SQUARE_NB; ++i)
                stream << int(p.board[i]) << ",";
            stream << "\nside " << int(p.side)
                   << "\nscore " << p.score
                   << "\nply " << p.gamePly
                   << "\nresult " << int(p.game_result)
                   << "\nfrom " << p.move_from
                   << "\nto " << p.move_to
                   << "\npromo " << p.move_promo
                   << "\ne\n";
        }
        stream.flush();
    }

   private:
    std::ofstream stream;
};

inline std::unique_ptr<BasicSfenOutputStream> create_new_sfen_output(const std::string& filename,
                                                                      SfenOutputType     type) {
    if (type == SfenOutputType::Bin)
        return std::make_unique<BinSfenOutputStream>(filename);
    return std::make_unique<PlainSfenOutputStream>(filename);
}

// ----------------------------------------------------------------------------
// Input Streams
// ----------------------------------------------------------------------------

struct BasicSfenInputStream {
    virtual std::optional<PackedSfenValue> next() = 0;
    virtual bool eof() const = 0;
    virtual ~BasicSfenInputStream() = default;
};

class BinSfenInputStream : public BasicSfenInputStream {
   public:
    explicit BinSfenInputStream(const std::string& filename) :
        stream(filename, std::ios::in | std::ios::binary),
        isEof(false),
        recordsRemaining(0) {
        if (!stream.is_open())
        {
            isEof = true;
            return;
        }

        BinHeader header{};
        if (stream.read(reinterpret_cast<char*>(&header), sizeof(BinHeader)))
        {
            if (std::memcmp(header.magic, "NNUEDAT2", 8) != 0 || header.schema != NNUEDAT2_SCHEMA)
            {
                std::cerr << "ERROR: Invalid NNUEDAT2 header in " << filename << std::endl;
                isEof = true;
                return;
            }
            recordsRemaining = header.count;
        }
        else
        {
            isEof = true;
        }
    }

    std::optional<PackedSfenValue> next() override {
        if (isEof || recordsRemaining == 0)
        {
            isEof = true;
            return std::nullopt;
        }

        PackedSfenValue psv{};
        if (stream.read(reinterpret_cast<char*>(&psv), sizeof(PackedSfenValue)))
        {
            --recordsRemaining;
            return psv;
        }

        isEof = true;
        return std::nullopt;
    }

    bool eof() const override { return isEof; }

   private:
    std::ifstream stream;
    bool          isEof;
    uint64_t      recordsRemaining;
};

inline std::unique_ptr<BasicSfenInputStream> open_sfen_input_file(const std::string& filename) {
    if (ends_with(filename, ".bin"))
        return std::make_unique<BinSfenInputStream>(filename);
    return nullptr;
}

} // namespace Stockfish::Tools

#endif // TOOLS_SFEN_STREAM_H_INCLUDED

#ifndef _SFEN_STREAM_H_
#define _SFEN_STREAM_H_

#include "packed_sfen.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <optional>
#include <fstream>
#include <string>
#include <memory>

namespace Stockfish::Tools {

    enum struct SfenOutputType
    {
        Bin
    };

    static bool ends_with(const std::string& lhs, const std::string& end)
    {
        if (end.size() > lhs.size()) return false;

        return std::equal(end.rbegin(), end.rend(), lhs.rbegin());
    }

    static bool has_extension(const std::string& filename, const std::string& extension)
    {
        return ends_with(filename, "." + extension);
    }

    static std::string filename_with_extension(const std::string& filename, const std::string& ext)
    {
        if (ends_with(filename, ext))
        {
            return filename;
        }
        else
        {
            return filename + "." + ext;
        }
    }

    // The bin format is the NNUEDAT3 format of nnue-pytorch-4pc.
    // The entries are preceded by a header holding their number and a checksum of them.
    struct BinHeader
    {
        char magic[8];
        std::uint64_t count;
        std::uint64_t schema;
        std::uint64_t checksum;
    };

    static_assert(sizeof(BinHeader) == 32);

    // NNUEDAT2 entries were 188 bytes, without PackedState.
    constexpr char BinMagic[8] = { 'N', 'N', 'U', 'E', 'D', 'A', 'T', '3' };

    // The feature schema of the trainer. Data with another schema is rejected by it.
    constexpr std::uint64_t BinSchema = 0x4650434654303031ULL;

    // 64 bit FNV-1a hash of the entries, the hash h is continued.
    inline std::uint64_t bin_checksum(const void* data, std::size_t size, std::uint64_t h = 14695981039346656037ULL)
    {
        const auto* p = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; i < size; ++i)
        {
            h ^= p[i];
            h *= 1099511628211ULL;
        }
        return h;
    }

    struct BasicSfenInputStream
    {
        virtual std::optional<PackedSfenValue> next() = 0;
        virtual bool eof() const = 0;
        virtual ~BasicSfenInputStream() {}
    };

    struct BinSfenInputStream : BasicSfenInputStream
    {
        static constexpr auto openmode = std::ios::in | std::ios::binary;
        static inline const std::string extension = "bin";

        BinSfenInputStream(std::string filename) :
            m_stream(filename, openmode),
            m_eof(!m_stream)
        {
            // Read the number of entries from the header.
            BinHeader header;
            if (m_stream.read(reinterpret_cast<char*>(&header), sizeof(BinHeader))
                && !std::memcmp(header.magic, BinMagic, sizeof(BinMagic)))
                m_count = header.count;
            else
                m_eof = true;
        }

        std::optional<PackedSfenValue> next() override
        {
            PackedSfenValue e;
            if(m_count > 0 && m_stream.read(reinterpret_cast<char*>(&e), sizeof(PackedSfenValue)))
            {
                --m_count;
                return e;
            }
            else
            {
                m_eof = true;
                return std::nullopt;
            }
        }

        bool eof() const override
        {
            return m_eof;
        }

        ~BinSfenInputStream() override {}

    private:
        std::fstream m_stream;
        bool m_eof;
        std::uint64_t m_count = 0;
    };

    struct BasicSfenOutputStream
    {
        virtual void write(const PSVector& sfens) = 0;
        virtual ~BasicSfenOutputStream() {}
    };

    struct BinSfenOutputStream : BasicSfenOutputStream
    {
        static constexpr auto openmode = std::ios::in | std::ios::out | std::ios::binary;
        static inline const std::string extension = "bin";

        BinSfenOutputStream(std::string filename) :
            m_filename(filename_with_extension(filename, extension))
        {
            std::error_code ec;
            const auto size = std::filesystem::file_size(m_filename, ec);

            if (!ec && size > 0)
            {
                // The entries are appended to an existing file. Entries that are not
                // counted in its header were not completely written, they are dropped.
                std::ifstream in(m_filename, std::ios::binary);
                if (   !in.read(reinterpret_cast<char*>(&m_header), sizeof(BinHeader))
                    || std::memcmp(m_header.magic, BinMagic, sizeof(BinMagic))
                    || m_header.schema != BinSchema
                    || m_header.count > (size - sizeof(BinHeader)) / sizeof(PackedSfenValue))
                    fail("is not a valid ." + extension + " file");

                in.close();
                std::filesystem::resize_file(m_filename, sizeof(BinHeader) + m_header.count * sizeof(PackedSfenValue));
                m_stream.open(m_filename, openmode | std::ios::ate);
            }
            else
            {
                std::memcpy(m_header.magic, BinMagic, sizeof(BinMagic));
                m_header.count = 0;
                m_header.schema = BinSchema;
                m_header.checksum = bin_checksum(nullptr, 0);
                m_stream.open(m_filename, std::ios::out | std::ios::binary | std::ios::trunc);
                write_header();
            }

            if (!m_stream)
                fail("could not be opened");
        }

        void write(const PSVector& sfens) override
        {
            m_stream.write(reinterpret_cast<const char*>(sfens.data()), sizeof(PackedSfenValue) * sfens.size());

            m_header.count += sfens.size();
            m_header.checksum = bin_checksum(sfens.data(), sizeof(PackedSfenValue) * sfens.size(), m_header.checksum);

            // The header is kept up to date, so that the file can be used
            // even if the generation is interrupted.
            write_header();
        }

        ~BinSfenOutputStream() override {}

    private:
        void write_header()
        {
            m_stream.seekp(0);
            m_stream.write(reinterpret_cast<const char*>(&m_header), sizeof(BinHeader));
            m_stream.seekp(0, std::ios::end);
            m_stream.flush();
        }

        void fail(const std::string& reason)
        {
            std::cout << "ERROR: " << m_filename << " " << reason << ". Exiting...\n";
            std::exit(EXIT_FAILURE);
        }

        std::string m_filename;
        std::fstream m_stream;
        BinHeader m_header;
    };

    inline std::unique_ptr<BasicSfenInputStream> open_sfen_input_file(const std::string& filename)
    {
        if (has_extension(filename, BinSfenInputStream::extension))
            return std::make_unique<BinSfenInputStream>(filename);

        return nullptr;
    }

    inline std::unique_ptr<BasicSfenOutputStream> create_new_sfen_output(const std::string& filename, SfenOutputType sfen_output_type)
    {
        switch(sfen_output_type)
        {
            case SfenOutputType::Bin:
                return std::make_unique<BinSfenOutputStream>(filename);
        }

        assert(false);
        return nullptr;
    }

    inline std::unique_ptr<BasicSfenOutputStream> create_new_sfen_output(const std::string& filename)
    {
        if (has_extension(filename, BinSfenOutputStream::extension))
            return std::make_unique<BinSfenOutputStream>(filename);

        return nullptr;
    }
}

#endif

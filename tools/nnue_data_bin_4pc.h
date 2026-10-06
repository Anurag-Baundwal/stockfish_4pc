/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Binary Shard Writer for NNUE 4PC Training (NNUEDAT2 Format)
*/

#ifndef NNUE_DATA_BIN_4PC_H_INCLUDED
#define NNUE_DATA_BIN_4PC_H_INCLUDED

#include <cstdint>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "../position.h"
#include "../types.h"

namespace Stockfish::Tools {

constexpr size_t DENSE_SQUARE_NB = 160;
constexpr uint64_t NNUEDAT2_SCHEMA = 0x4650434654303031ULL; // ASCII: "FPCFT001"

#pragma pack(push, 1)

// 32-byte header for NNUEDAT2 shard files
struct BinHeader {
    char     magic[8];   // "NNUEDAT2"
    uint64_t count;      // Number of BinRecord entries in the payload
    uint64_t schema;     // 0x4650434654303031ULL
    uint64_t checksum;   // 64-bit FNV-1a hash over all record bytes
};

// 188-byte record per training position
struct BinRecord {
    uint8_t  board[DENSE_SQUARE_NB]; // 0 = empty, 1..6 Red, 7..12 Blue, 13..18 Yellow, 19..24 Green
    uint8_t  side;                   // 0 = RED, 1 = BLUE, 2 = YELLOW, 3 = GREEN
    int8_t   result;                 // +1 (team win), -1 (team loss), 0 (draw)
    uint16_t flags;                  // bit 0: isCapture, bit 1: inCheck
    int32_t  score;                  // Search evaluation score (centipawns)
    uint32_t ply;                    // Game ply
    uint64_t game;                   // Unique game ID
    uint16_t from;                   // Dense square 0..159 (0xFFFF if none)
    uint16_t to;                     // Dense square 0..159 (0xFFFF if none)
    uint32_t promo;                  // Promotion piece type (0 if none)
};

#pragma pack(pop)

static_assert(sizeof(BinHeader) == 32, "BinHeader must be exactly 32 bytes");
static_assert(sizeof(BinRecord) == 188, "BinRecord must be exactly 188 bytes");

// Dense square coordinate conversion tables
void init_dense_square_tables();
uint16_t square_to_dense(Square s);
Square   dense_to_square(uint16_t dense);
uint8_t  piece_to_dense(Piece pc);

// Incremental 64-bit FNV-1a checksum calculation
class Fnv1a64 {
   public:
    constexpr Fnv1a64() : hash(0xcbf29ce484222325ULL) {}

    void update(const void* data, size_t bytes) {
        const auto* ptr = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < bytes; ++i)
        {
            hash ^= ptr[i];
            hash *= 0x100000001b3ULL;
        }
    }

    uint64_t value() const { return hash; }

   private:
    uint64_t hash;
};

// Thread-safe binary shard writer
class BinWriter4PC {
   public:
    explicit BinWriter4PC(const std::string& filename);
    ~BinWriter4PC();

    BinWriter4PC(const BinWriter4PC&) = delete;
    BinWriter4PC& operator=(const BinWriter4PC&) = delete;

    // Writes a batch of records from a worker thread
    void write_records(const std::vector<BinRecord>& records);

    // Finalizes the header with the total count and checksum, then flushes to disk
    void close();

    uint64_t total_written() const { return recordCount; }

   private:
    std::string   filepath;
    std::ofstream fileStream;
    std::mutex    writerMutex;
    uint64_t      recordCount;
    Fnv1a64       checksum;
    bool          isOpen;
};

// Fills a BinRecord from the given position, best move, and search metadata.
// The 'result' field is left uninitialized or 0 and must be backpropagated
// once the full self-play game finishes.
void pack_position_record(const Position& pos,
                          Move            bestMove,
                          int32_t         score,
                          uint64_t        gameId,
                          BinRecord&      record);

} // namespace Stockfish::Tools

#endif // NNUE_DATA_BIN_4PC_H_INCLUDED

/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Binary Shard Writer for NNUE 4PC Training (NNUEDAT2 Format)
*/

#include "nnue_data_bin_4pc.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <iostream>

namespace Stockfish::Tools {

namespace {

uint16_t SqToDenseTable[SQUARE_NB];
Square   DenseToSqTable[DENSE_SQUARE_NB];
bool     TablesInitialized = false;

} // namespace

void init_dense_square_tables() {
    if (TablesInitialized)
        return;

    std::fill(std::begin(SqToDenseTable), std::end(SqToDenseTable), static_cast<uint16_t>(0xFFFF));

    uint16_t denseIdx = 0;

    // Iterate through the 16x16 grid rank by rank (1..14) and file by file (A..N)
    for (int r = RANK_1; r <= RANK_14; ++r)
    {
        for (int f = FILE_A; f <= FILE_N; ++f)
        {
            Square s = make_square(File(f), Rank(r));
            if (is_ok(s))
            {
                assert(denseIdx < DENSE_SQUARE_NB);
                SqToDenseTable[s] = denseIdx;
                DenseToSqTable[denseIdx] = s;
                denseIdx++;
            }
        }
    }

    assert(denseIdx == DENSE_SQUARE_NB);
    TablesInitialized = true;
}

uint16_t square_to_dense(Square s) {
    assert(TablesInitialized);
    if (s == SQ_NONE || !is_ok(s))
        return static_cast<uint16_t>(0xFFFF);
    return SqToDenseTable[s];
}

Square dense_to_square(uint16_t dense) {
    assert(TablesInitialized);
    assert(dense < DENSE_SQUARE_NB);
    return DenseToSqTable[dense];
}

uint8_t piece_to_dense(Piece pc) {
    if (pc == NO_PIECE)
        return 0;

    Color     c  = color_of(pc);
    PieceType pt = type_of(pc);

    assert(pt >= PAWN && pt <= KING);
    assert(c >= RED && c <= GREEN);

    return static_cast<uint8_t>(c * 6 + pt);
}

void pack_position_record(const Position& pos,
                          Move            bestMove,
                          int32_t         score,
                          uint64_t        gameId,
                          BinRecord&      record) {
    if (!TablesInitialized)
        init_dense_square_tables();

    // 1. Pack board occupancy (160 dense squares)
    for (size_t i = 0; i < DENSE_SQUARE_NB; ++i)
    {
        Square s = DenseToSqTable[i];
        record.board[i] = piece_to_dense(pos.piece_on(s));
    }

    // 2. Metadata
    record.side   = static_cast<uint8_t>(pos.side_to_move());
    record.result = 0; // Assigned later upon game completion
    record.score  = score;
    record.ply    = static_cast<uint32_t>(pos.game_ply());
    record.game   = gameId;

    // 3. Flags: bit 0: isCapture, bit 1: inCheck
    uint16_t flags = 0;
    if (bestMove.is_ok() && pos.capture(bestMove))
        flags |= 1;
    if (pos.checkers())
        flags |= 2;
    record.flags = flags;

    // 4. Move coordinates
    if (bestMove.is_ok())
    {
        record.from  = square_to_dense(bestMove.from_sq());
        record.to    = square_to_dense(bestMove.to_sq());
        record.promo = bestMove.is_promotion() ? static_cast<uint32_t>(bestMove.promotion_type()) : 0;
    }
    else
    {
        record.from  = 0xFFFF;
        record.to    = 0xFFFF;
        record.promo = 0;
    }
}

BinWriter4PC::BinWriter4PC(const std::string& filename) :
    filepath(filename),
    recordCount(0),
    isOpen(false) {
    init_dense_square_tables();

    fileStream.open(filepath, std::ios::binary | std::ios::trunc);
    if (!fileStream.is_open())
    {
        std::cerr << "ERROR: Failed to open training data file for writing: " << filepath << std::endl;
        return;
    }

    // Write placeholder 32-byte header
    BinHeader header{};
    std::memcpy(header.magic, "NNUEDAT2", 8);
    header.count    = 0;
    header.schema   = NNUEDAT2_SCHEMA;
    header.checksum = 0;

    fileStream.write(reinterpret_cast<const char*>(&header), sizeof(BinHeader));
    isOpen = true;
}

BinWriter4PC::~BinWriter4PC() {
    close();
}

void BinWriter4PC::write_records(const std::vector<BinRecord>& records) {
    if (!isOpen || records.empty())
        return;

    std::lock_guard<std::mutex> lock(writerMutex);

    const size_t byteSize = records.size() * sizeof(BinRecord);
    fileStream.write(reinterpret_cast<const char*>(records.data()), byteSize);

    checksum.update(records.data(), byteSize);
    recordCount += records.size();
}

void BinWriter4PC::close() {
    std::lock_guard<std::mutex> lock(writerMutex);

    if (!isOpen)
        return;

    // Finalize header at byte offset 0
    fileStream.seekp(0, std::ios::beg);

    BinHeader header{};
    std::memcpy(header.magic, "NNUEDAT2", 8);
    header.count    = recordCount;
    header.schema   = NNUEDAT2_SCHEMA;
    header.checksum = checksum.value();

    fileStream.write(reinterpret_cast<const char*>(&header), sizeof(BinHeader));
    fileStream.flush();
    fileStream.close();

    isOpen = false;
}

} // namespace Stockfish::Tools

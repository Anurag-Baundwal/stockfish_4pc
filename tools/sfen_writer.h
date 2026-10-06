/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Asynchronous Thread-Safe Data Writer with Chunking
*/

#ifndef TOOLS_SFEN_WRITER_H_INCLUDED
#define TOOLS_SFEN_WRITER_H_INCLUDED

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "packed_sfen.h"
#include "sfen_stream.h"
#include "../misc.h"

namespace Stockfish::Tools {

class SfenWriter {
   public:
    static constexpr size_t SFEN_WRITE_SIZE = 5000;

    SfenWriter(const std::string& filename_,
               size_t             thread_num,
               uint64_t           save_count,
               SfenOutputType     format) :
        baseFilename(filename_),
        saveEvery(save_count),
        sfenFormat(format),
        sfenWriteCount(0),
        sfenWriteCurrentFile(0),
        finished(false) {
        sfenBuffers.resize(thread_num);
        outputStream = create_new_sfen_output(baseFilename, sfenFormat);
        fileWorkerThread = std::thread([this]() { this->file_write_worker(); });
    }

    ~SfenWriter() {
        flush();
        finished = true;
        if (fileWorkerThread.joinable())
            fileWorkerThread.join();
        outputStream.reset();
    }

    // Worker threads call write() with zero lock contention
    void write(size_t thread_id, const PackedSfenValue& psv) {
        assert(thread_id < sfenBuffers.size());
        auto& buf = sfenBuffers[thread_id];

        if (!buf)
        {
            buf = std::make_unique<PSVector>();
            buf->reserve(SFEN_WRITE_SIZE);
        }

        buf->push_back(psv);

        if (buf->size() >= SFEN_WRITE_SIZE)
        {
            std::lock_guard<std::mutex> lock(poolMutex);
            sfenBuffersPool.emplace_back(std::move(buf));
        }
    }

    void flush() {
        std::lock_guard<std::mutex> lock(poolMutex);
        for (auto& buf : sfenBuffers)
        {
            if (buf && !buf->empty())
                sfenBuffersPool.emplace_back(std::move(buf));
        }
    }

    uint64_t total_written() const { return sfenWriteCount.load(std::memory_order_relaxed); }

   private:
    void file_write_worker() {
        while (!finished || !sfenBuffersPool.empty())
        {
            std::vector<std::unique_ptr<PSVector>> buffersToWrite;
            {
                std::lock_guard<std::mutex> lock(poolMutex);
                if (!sfenBuffersPool.empty())
                {
                    buffersToWrite = std::move(sfenBuffersPool);
                    sfenBuffersPool.clear();
                }
            }

            if (buffersToWrite.empty())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }

            for (auto& buf : buffersToWrite)
            {
                outputStream->write(*buf);
                sfenWriteCount += buf->size();
                sfenWriteCurrentFile += buf->size();

                // Handle file rotation if save_every limit is reached
                if (sfenWriteCurrentFile >= saveEvery)
                {
                    sfenWriteCurrentFile = 0;
                    uint64_t partIndex = sfenWriteCount / saveEvery;
                    std::string nextFile = baseFilename + "_" + std::to_string(partIndex);
                    outputStream = create_new_sfen_output(nextFile, sfenFormat);
                    sync_cout << "\nINFO (sfen_writer): Rotated output to " << nextFile << sync_endl;
                }
            }
        }
    }

    std::string                            baseFilename;
    uint64_t                               saveEvery;
    SfenOutputType                         sfenFormat;
    std::unique_ptr<BasicSfenOutputStream> outputStream;

    std::vector<std::unique_ptr<PSVector>> sfenBuffers;
    std::vector<std::unique_ptr<PSVector>> sfenBuffersPool;
    std::mutex                             poolMutex;

    std::atomic<uint64_t> sfenWriteCount;
    uint64_t              sfenWriteCurrentFile;
    std::atomic<bool>     finished;
    std::thread           fileWorkerThread;
};

} // namespace Stockfish::Tools

#endif // TOOLS_SFEN_WRITER_H_INCLUDED

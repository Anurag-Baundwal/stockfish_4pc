#ifndef MISC_H_INCLUDED
#define MISC_H_INCLUDED

#include <chrono>
#include <iostream>
#include <string>
#include <vector>
#include <cstdint>
#include <cassert>

namespace Stockfish {

// Time points
using TimePoint = std::chrono::milliseconds::rep;
inline TimePoint now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Prefetching (important for optimization)
void prefetch(const void* addr);

// Synchronization for cout (thread safety)
enum SyncCout { IO_LOCK, IO_UNLOCK };
std::ostream& operator<<(std::ostream&, SyncCout);
#define sync_cout std::cout << IO_LOCK
#define sync_endl std::endl << IO_UNLOCK

// PRNG (Xorshift64) - Suitable for simple needs, 
// though we might need something beefier for 256-bit Zobrist keys later.
class PRNG {
    uint64_t s;
    uint64_t rand64() {
        s ^= s >> 12, s ^= s << 25, s ^= s >> 27;
        return s * 2685821657736338717LL;
    }
   public:
    PRNG(uint64_t seed) : s(seed) { assert(seed); }
    template<typename T> T rand() { return T(rand64()); }
};

} // namespace Stockfish

#endif
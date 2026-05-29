/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Misc Implementation
*/

#include "misc.h"
#include <mutex>

#if defined(_MSC_VER)
    #include <xmmintrin.h>
#endif

namespace Stockfish {

std::ostream& operator<<(std::ostream& os, SyncCout sc) {
    static std::mutex m;
    if (sc == IO_LOCK) m.lock();
    if (sc == IO_UNLOCK) m.unlock();
    return os;
}

void prefetch(const void* addr) {
#if defined(_MSC_VER)
    _mm_prefetch((char const*)addr, _MM_HINT_T0);
#elif defined(__GNUC__) || defined(__clang__)
    __builtin_prefetch(addr);
#endif
}

} // namespace Stockfish
/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Memory Allocation Header
*/

#ifndef MEMORY_H_INCLUDED
#define MEMORY_H_INCLUDED

#include <cstddef>
#include <memory>
#include <new>
#include <utility>

namespace Stockfish {

// Memory aligned to at least 4096 bytes, on large pages where the system
// allows it. The search's big tables are read at random, so with small
// pages most of their reads miss the TLB.
void* aligned_large_pages_alloc(std::size_t size);
void  aligned_large_pages_free(void* mem);

template<typename T>
struct LargePageDeleter {
    void operator()(T* ptr) const {
        if (!ptr)
            return;
        ptr->~T();
        aligned_large_pages_free(ptr);
    }
};

template<typename T>
using LargePagePtr = std::unique_ptr<T, LargePageDeleter<T>>;

template<typename T, typename... Args>
LargePagePtr<T> make_unique_large_page(Args&&... args) {
    static_assert(alignof(T) <= 4096);
    void* mem = aligned_large_pages_alloc(sizeof(T));
    if (!mem)
        throw std::bad_alloc();
    return LargePagePtr<T>(new (mem) T(std::forward<Args>(args)...));
}

}  // namespace Stockfish

#endif  // #ifndef MEMORY_H_INCLUDED

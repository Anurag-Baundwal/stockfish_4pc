/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Memory Allocation, after Stockfish's memory.cpp
*/

#include "memory.h"

#include <cstdint>
#include <cstdlib>

#if defined(_WIN32)
    #if !defined(NOMINMAX)
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <sys/mman.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
    #include <map>
    #include <mutex>
    #include <unistd.h>
#endif

namespace Stockfish {

#if defined(_WIN32)

namespace {

// Large pages need SeLockMemoryPrivilege, which the process has to enable
// first. Returns nullptr if anything fails.
void* windows_large_pages_alloc(std::size_t size) {
    #if !defined(_WIN64)
    (void) size;
    return nullptr;
    #else
    using OpenProcessToken_t      = BOOL(WINAPI*)(HANDLE, DWORD, PHANDLE);
    using LookupPrivilegeValueA_t = BOOL(WINAPI*)(LPCSTR, LPCSTR, PLUID);
    using AdjustTokenPrivileges_t =
      BOOL(WINAPI*)(HANDLE, BOOL, PTOKEN_PRIVILEGES, DWORD, PTOKEN_PRIVILEGES, PDWORD);

    const std::size_t largePageSize = GetLargePageMinimum();
    if (!largePageSize)
        return nullptr;

    // Linked at run time, as Stockfish does, so old systems still load the exe
    HMODULE advapi32 = GetModuleHandleA("advapi32.dll");
    if (!advapi32)
        advapi32 = LoadLibraryA("advapi32.dll");
    if (!advapi32)
        return nullptr;

    auto openProcessToken =
      OpenProcessToken_t((void (*)()) GetProcAddress(advapi32, "OpenProcessToken"));
    auto lookupPrivilegeValue =
      LookupPrivilegeValueA_t((void (*)()) GetProcAddress(advapi32, "LookupPrivilegeValueA"));
    auto adjustTokenPrivileges =
      AdjustTokenPrivileges_t((void (*)()) GetProcAddress(advapi32, "AdjustTokenPrivileges"));
    if (!openProcessToken || !lookupPrivilegeValue || !adjustTokenPrivileges)
        return nullptr;

    HANDLE token;
    if (!openProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return nullptr;

    void* mem = nullptr;
    LUID  luid;
    if (lookupPrivilegeValue(nullptr, "SeLockMemoryPrivilege", &luid))
    {
        TOKEN_PRIVILEGES tp{}, prevTp{};
        DWORD            prevTpLen = 0;
        tp.PrivilegeCount           = 1;
        tp.Privileges[0].Luid       = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

        // AdjustTokenPrivileges() can succeed without granting the privilege,
        // which only GetLastError() tells.
        if (adjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), &prevTp, &prevTpLen)
            && GetLastError() == ERROR_SUCCESS)
        {
            size = (size + largePageSize - 1) & ~(largePageSize - 1);
            mem  = VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT | MEM_LARGE_PAGES,
                                PAGE_READWRITE);
            adjustTokenPrivileges(token, FALSE, &prevTp, 0, nullptr, nullptr);
        }
    }
    CloseHandle(token);
    return mem;
    #endif
}

}  // namespace

void* aligned_large_pages_alloc(std::size_t size) {
    void* mem = windows_large_pages_alloc(size);
    if (!mem)
        mem = VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    return mem;
}

void aligned_large_pages_free(void* mem) {
    if (mem)
        VirtualFree(mem, 0, MEM_RELEASE);
}

#elif defined(__linux__) && !defined(__ANDROID__)

namespace {

std::map<void*, std::size_t> mappedSizes;
std::mutex                   mappedSizesMutex;

}  // namespace

// Transparent huge pages need 2 MiB aligned memory and, in the usual
// "madvise" mode, a request.
void* aligned_large_pages_alloc(std::size_t size) {
    constexpr std::size_t Alignment = 2 * 1024 * 1024;
    size = (size + Alignment - 1) / Alignment * Alignment;

    // Reserve one extra page of alignment, then trim the ends
    char* reservation = static_cast<char*>(
      mmap(nullptr, size + Alignment, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (reservation == MAP_FAILED)
        return nullptr;

    const std::size_t prefix =
      (Alignment - reinterpret_cast<std::uintptr_t>(reservation) % Alignment) % Alignment;
    if (prefix)
        munmap(reservation, prefix);
    if (Alignment - prefix)
        munmap(reservation + prefix + size, Alignment - prefix);

    void* mem = reservation + prefix;
    #if defined(MADV_HUGEPAGE)
    madvise(mem, size, MADV_HUGEPAGE);
    #endif

    std::lock_guard lock(mappedSizesMutex);
    mappedSizes[mem] = size;
    return mem;
}

void aligned_large_pages_free(void* mem) {
    if (!mem)
        return;
    std::size_t size;
    {
        std::lock_guard lock(mappedSizesMutex);
        auto            it = mappedSizes.find(mem);
        size               = it->second;
        mappedSizes.erase(it);
    }
    munmap(mem, size);
}

#else

void* aligned_large_pages_alloc(std::size_t size) {
    constexpr std::size_t Alignment = 4096;
    size      = (size + Alignment - 1) / Alignment * Alignment;
    void* mem = nullptr;
    if (posix_memalign(&mem, Alignment, size))
        return nullptr;
    #if defined(MADV_HUGEPAGE)
    madvise(mem, size, MADV_HUGEPAGE);
    #endif
    return mem;
}

void aligned_large_pages_free(void* mem) { free(mem); }

#endif

}  // namespace Stockfish

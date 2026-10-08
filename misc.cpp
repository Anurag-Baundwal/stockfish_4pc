/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Misc Implementation
*/

#include "misc.h"
#include <atomic>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <limits>
#include <mutex>
#include <sstream>
#include <thread>

#if defined(_MSC_VER)
    #include <xmmintrin.h>
#endif

namespace Stockfish {

SynchronizedRegionLogger sync_region_cout(std::cout);

#define STRINGIFY2(x) #x
#define STRINGIFY(x) STRINGIFY2(x)

std::string engine_version_info() {
    std::stringstream ss;
    ss << "Stockfish 4PC dev-" << std::setfill('0');
#ifdef GIT_DATE
    ss << STRINGIFY(GIT_DATE);
#else
    constexpr std::string_view months("Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec");
    std::string month, day, year;
    std::stringstream date(__DATE__);
    date >> month >> day >> year;
    ss << year << std::setw(2) << (1 + months.find(month) / 4) << std::setw(2) << day;
#endif
#ifdef GIT_DIFFINDEX
    ss << "-m";
#endif
    ss << "-";
#ifdef GIT_SHA
    ss << STRINGIFY(GIT_SHA);
#else
    ss << "nogit";
#endif
    return ss.str();
}

std::string engine_info(bool to_uci) {
    return engine_version_info() + (to_uci ? "\nid author " : " by ")
         + "the Stockfish 4PC developers (see AUTHORS file)";
}

std::string compiler_info() {
    std::stringstream ss;

    ss << "\nCompiled by                : ";
#ifdef __clang__
    ss << "clang++ ";
#elif defined(__GNUC__)
    ss << "g++ (GNUC) ";
#elif defined(_MSC_VER)
    ss << "MSVC ";
#else
    ss << "Unknown compiler ";
#endif

#ifdef __VERSION__
    ss << __VERSION__;
#endif

#if defined(__APPLE__)
    ss << " on Apple";
#elif defined(__CYGWIN__)
    ss << " on Cygwin";
#elif defined(__MINGW64__)
    ss << " on MinGW64";
#elif defined(__MINGW32__)
    ss << " on MinGW32";
#elif defined(__ANDROID__)
    ss << " on Android";
#elif defined(__linux__)
    ss << " on Linux";
#elif defined(_WIN64)
    ss << " on Windows 64-bit";
#elif defined(_WIN32)
    ss << " on Windows 32-bit";
#else
    ss << " on unknown system";
#endif

    ss << "\nCompilation architecture   : ";
#if defined(ARCH)
    ss << STRINGIFY(ARCH);
#elif defined(__x86_64__) || defined(_M_X64)
    ss << "x86-64";
#elif defined(__i386__) || defined(_M_IX86)
    ss << "x86-32";
#elif defined(__aarch64__) || defined(_M_ARM64)
    ss << "arm64";
#else
    ss << "unknown";
#endif

#if defined(__BMI2__)
    ss << "-bmi2";
#elif defined(__AVX2__)
    ss << "-avx2";
#elif defined(__POPCNT__)
    ss << "-popcnt";
#endif

    ss << "\nCompilation settings       : ";
    ss << (sizeof(void*) == 8 ? "64bit" : "32bit");
#if defined(__BMI2__)
    ss << " BMI2";
#endif
#if defined(__AVX512F__)
    ss << " AVX512F";
#endif
#if defined(__AVX2__)
    ss << " AVX2";
#endif
#if defined(__SSE4_1__) || defined(__SSE4_2__)
    ss << " SSE41";
#endif
#if defined(__SSSE3__)
    ss << " SSSE3";
#endif
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP == 2)
    ss << " SSE2";
#endif
#if defined(__POPCNT__)
    ss << " POPCNT";
#endif
#if defined(USE_PEXT) && defined(__BMI2__) && (defined(__i386__) || defined(__x86_64__))
    ss << " PEXT";
#endif

    ss << "\nCompiler __VERSION__ macro : ";
#ifdef __VERSION__
    ss << __VERSION__;
#else
    ss << "none";
#endif

    ss << "\n";

    return ss.str();
}

#undef STRINGIFY2
#undef STRINGIFY

// Debug functions used mainly to collect run-time statistics
constexpr int MaxDebugSlots = 32;

namespace {

template<size_t N>
struct DebugInfo {
    std::array<std::atomic<int64_t>, N> data = {0};

    [[nodiscard]] constexpr std::atomic<int64_t>& operator[](size_t index) {
        assert(index < N);
        return data[index];
    }

    constexpr DebugInfo& operator=(const DebugInfo& other) {
        for (size_t i = 0; i < N; i++)
            data[i].store(other.data[i].load());
        return *this;
    }
};

struct DebugExtremes: public DebugInfo<3> {
    DebugExtremes() {
        data[1] = std::numeric_limits<int64_t>::min();
        data[2] = std::numeric_limits<int64_t>::max();
    }
};

std::array<DebugInfo<2>, MaxDebugSlots>  hit;
std::array<DebugInfo<2>, MaxDebugSlots>  mean;
std::array<DebugInfo<3>, MaxDebugSlots>  stdev;
std::array<DebugInfo<6>, MaxDebugSlots>  correl;
std::array<DebugExtremes, MaxDebugSlots> extremes;

}  // namespace

void dbg_hit_on(bool cond, int slot) {

    ++hit.at(slot)[0];
    if (cond)
        ++hit.at(slot)[1];
}

void dbg_mean_of(int64_t value, int slot) {

    ++mean.at(slot)[0];
    mean.at(slot)[1] += value;
}

void dbg_stdev_of(int64_t value, int slot) {

    ++stdev.at(slot)[0];
    stdev.at(slot)[1] += value;
    stdev.at(slot)[2] += value * value;
}

void dbg_extremes_of(int64_t value, int slot) {
    ++extremes.at(slot)[0];

    int64_t current_max = extremes.at(slot)[1].load();
    while (current_max < value && !extremes.at(slot)[1].compare_exchange_weak(current_max, value))
    {}

    int64_t current_min = extremes.at(slot)[2].load();
    while (current_min > value && !extremes.at(slot)[2].compare_exchange_weak(current_min, value))
    {}
}

void dbg_correl_of(int64_t value1, int64_t value2, int slot) {

    ++correl.at(slot)[0];
    correl.at(slot)[1] += value1;
    correl.at(slot)[2] += value1 * value1;
    correl.at(slot)[3] += value2;
    correl.at(slot)[4] += value2 * value2;
    correl.at(slot)[5] += value1 * value2;
}

void dbg_print() {

    int64_t n;
    auto    E   = [&n](int64_t x) { return double(x) / n; };
    auto    sqr = [](double x) { return x * x; };

    for (int i = 0; i < MaxDebugSlots; ++i)
        if ((n = hit[i][0]))
            std::cerr << "Hit #" << i << ": Total " << n << " Hits " << hit[i][1]
                      << " Hit Rate (%) " << 100.0 * E(hit[i][1]) << std::endl;

    for (int i = 0; i < MaxDebugSlots; ++i)
        if ((n = mean[i][0]))
        {
            std::cerr << "Mean #" << i << ": Total " << n << " Mean " << E(mean[i][1]) << std::endl;
        }

    for (int i = 0; i < MaxDebugSlots; ++i)
        if ((n = stdev[i][0]))
        {
            double r = sqrt(E(stdev[i][2]) - sqr(E(stdev[i][1])));
            std::cerr << "Stdev #" << i << ": Total " << n << " Stdev " << r << std::endl;
        }

    for (int i = 0; i < MaxDebugSlots; ++i)
        if ((n = extremes[i][0]))
        {
            std::cerr << "Extremity #" << i << ": Total " << n << " Min " << extremes[i][2]
                      << " Max " << extremes[i][1] << std::endl;
        }

    for (int i = 0; i < MaxDebugSlots; ++i)
        if ((n = correl[i][0]))
        {
            double r = (E(correl[i][5]) - E(correl[i][1]) * E(correl[i][3]))
                     / (sqrt(E(correl[i][2]) - sqr(E(correl[i][1])))
                        * sqrt(E(correl[i][4]) - sqr(E(correl[i][3]))));
            std::cerr << "Correl. #" << i << ": Total " << n << " Coefficient " << r << std::endl;
        }
}

void dbg_clear() {
    hit.fill({});
    mean.fill({});
    stdev.fill({});
    correl.fill({});
    extremes.fill({});
}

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

// Returns a string that represents the current time. (Used when learning evaluation functions)
std::string now_string() {
    // Using std::ctime(), localtime() gives a warning that MSVC is not secure.
    // This shouldn't happen in the C++ standard, but...

#if defined(_MSC_VER)
    // C4996 : 'ctime' : This function or variable may be unsafe.Consider using ctime_s instead.
    #pragma warning(disable : 4996)
#endif

    auto now    = std::chrono::system_clock::now();
    auto tp     = std::chrono::system_clock::to_time_t(now);
    auto result = std::string(std::ctime(&tp));

    // remove line endings if they are included at the end
    while (*result.rbegin() == '\n' || (*result.rbegin() == '\r'))
        result.pop_back();
    return result;
}

void sleep(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

} // namespace Stockfish

/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Misc Header
*/

#ifndef MISC_H_INCLUDED
#define MISC_H_INCLUDED

#include <algorithm>
#include <chrono>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>
#include <cstdint>
#include <cassert>
#include <array>
#include <type_traits>
#include <cctype>
#include <sstream>
#include <deque>

namespace Stockfish {

std::string engine_version_info();
std::string engine_info(bool to_uci = false);
std::string compiler_info();

void dbg_hit_on(bool cond, int slot = 0);
void dbg_mean_of(int64_t value, int slot = 0);
void dbg_stdev_of(int64_t value, int slot = 0);
void dbg_extremes_of(int64_t value, int slot = 0);
void dbg_correl_of(int64_t value1, int64_t value2, int slot = 0);
void dbg_print();
void dbg_clear();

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
#define sync_cout_start() std::cout << IO_LOCK
#define sync_cout_end()   std::cout << IO_UNLOCK

static uint64_t string_hash(const std::string& str) {
    uint64_t h = 525201411107845655ull;

    for (auto c : str)
    {
        h ^= static_cast<uint64_t>(c);
        h *= 0x5bd1e9955bd1e995ull;
        h ^= h >> 47;
    }

    return h;
}

// PRNG (Xorshift64)
class PRNG {
    uint64_t s;
    uint64_t rand64() {
        s ^= s >> 12, s ^= s << 25, s ^= s >> 27;
        return s * 2685821657736338717LL;
    }
   public:
    PRNG() { set_seed_from_time(); }
    PRNG(uint64_t seed) : s(seed) { assert(seed); }
    PRNG(const std::string& seed) { set_seed(seed); }

    template<typename T> T rand() { return T(rand64()); }

    // Returns a random number from 0 to n-1. (Not uniform distribution, but this is enough in reality)
    uint64_t rand(uint64_t n) { return rand<uint64_t>() % n; }

    // Return the random seed used internally.
    uint64_t get_seed() const { return s; }

    void set_seed(uint64_t seed) { s = seed; }

    uint64_t next_random_seed() {
        uint64_t seed = 0;
        for (int i = 0; i < 64; ++i)
        {
            const auto off = rand64() % 64;
            seed |= (rand64() & (uint64_t(1) << off)) >> off;
            seed <<= 1;
        }
        return seed;
    }

    void set_seed_from_time() {
        set_seed(std::chrono::system_clock::now().time_since_epoch().count());
    }

    void set_seed(const std::string& str) {
        if (str.empty())
        {
            set_seed_from_time();
        }
        else if (std::all_of(str.begin(), str.end(), [](char c) { return std::isdigit(c); }))
        {
            set_seed(std::stoull(str));
        }
        else
        {
            set_seed(string_hash(str));
        }
    }
};

// Display a random seed. (For debugging)
inline std::ostream& operator<<(std::ostream& os, PRNG& prng) {
    os << "PRNG::seed = " << std::hex << prng.get_seed() << std::dec;
    return os;
}

template<typename T, std::size_t MaxSize>
class ValueList {
   public:
    std::size_t size() const { return size_; }
    int         ssize() const { return int(size_); }
    void        push_back(const T& value) {
        assert(size_ < MaxSize);
        values_[size_++] = value;
    }
    // pushes back value if value < max
    void push_back_if_lt(const T& value, const T& max) {
        assert(size_ < MaxSize);
        values_[size_] = value;
        size_ += (value < max);
    }
    const T* begin() const { return values_; }
    const T* end() const { return values_ + size_; }
    const T& operator[](int index) const { return values_[index]; }

    T* make_space(size_t count) {
        T* result = &values_[size_];
        size_ += count;
        assert(size_ <= MaxSize);
        return result;
    }

   private:
    T           values_[MaxSize];
    std::size_t size_ = 0;
};

// This logger allows printing many parts in a region atomically
// but doesn't block the threads trying to append to other regions.
// Instead if some region tries to pring while other region holds
// the lock the messages are queued to be printed as soon as the
// current region releases the lock.
struct SynchronizedRegionLogger {
    using RegionId = std::uint64_t;

    struct Region {
        friend struct SynchronizedRegionLogger;

        Region() :
            logger(nullptr),
            region_id(0),
            is_held(false) {}

        Region(const Region&)            = delete;
        Region& operator=(const Region&) = delete;

        Region(Region&& other) :
            logger(other.logger),
            region_id(other.region_id),
            is_held(other.is_held) {
            other.logger  = nullptr;
            other.is_held = false;
        }

        Region& operator=(Region&& other) {
            if (is_held && logger != nullptr)
            {
                logger->release_region(region_id);
            }

            logger    = other.logger;
            region_id = other.region_id;
            is_held   = other.is_held;

            other.is_held = false;

            return *this;
        }

        ~Region() { unlock(); }

        void unlock() {
            if (is_held)
            {
                is_held = false;

                if (logger != nullptr)
                    logger->release_region(region_id);
            }
        }

        Region& operator<<(std::ostream& (*pManip)(std::ostream&)) {
            if (logger != nullptr)
                logger->write(region_id, pManip);

            return *this;
        }

        template<typename T>
        Region& operator<<(const T& value) {
            if (logger != nullptr)
                logger->write(region_id, value);

            return *this;
        }

       private:
        SynchronizedRegionLogger* logger;
        RegionId                  region_id;
        bool                      is_held;

        Region(SynchronizedRegionLogger& log, RegionId id) :
            logger(&log),
            region_id(id),
            is_held(true) {}
    };

   private:
    struct RegionBookkeeping {
        RegionBookkeeping(RegionId rid) :
            id(rid),
            is_held(true) {}

        std::vector<std::string> pending_parts;
        RegionId                 id;
        bool                     is_held;
    };

    RegionId init_next_region() {
        static RegionId next_id = 0;

        std::lock_guard lock(mutex);

        const auto id = next_id++;
        regions.emplace_back(id);

        return id;
    }

    void write(RegionId id, std::ostream& (*pManip)(std::ostream&)) {
        std::lock_guard lock(mutex);

        if (regions.empty())
            return;

        if (id == regions.front().id)
        {
            // We can just directly print to the output because
            // we are at the front of the region queue.
            out << *pManip;
        }
        else
        {
            // We have to schedule the print until previous regions are
            // processed
            auto* region = find_region_nolock(id);
            if (region == nullptr)
                return;

            std::stringstream ss;
            ss << *pManip;
            region->pending_parts.emplace_back(std::move(ss).str());
        }
    }

    template<typename T>
    void write(RegionId id, const T& value) {
        std::lock_guard lock(mutex);

        if (regions.empty())
            return;

        if (id == regions.front().id)
        {
            // We can just directly print to the output because
            // we are at the front of the region queue.
            out << value;
        }
        else
        {
            // We have to schedule the print until previous regions are
            // processed
            auto* region = find_region_nolock(id);
            if (region == nullptr)
                return;

            std::stringstream ss;
            ss << value;
            region->pending_parts.emplace_back(std::move(ss).str());
        }
    }

    std::ostream& out;

    std::deque<RegionBookkeeping> regions;

    std::mutex mutex;

    RegionBookkeeping* find_region_nolock(RegionId id) {
        // Linear search because the amount of concurrent regions should be small.
        auto it = std::find_if(regions.begin(), regions.end(),
                               [id](const RegionBookkeeping& r) { return r.id == id; });

        if (it == regions.end())
            return nullptr;
        else
            return &*it;
    }

    void release_region(RegionId id) {
        std::lock_guard lock(mutex);

        auto* region = find_region_nolock(id);
        if (region == nullptr)
            return;

        region->is_held = false;

        process_backlog_nolock();
    }

    void process_backlog_nolock() {
        while (!regions.empty())
        {
            auto& region = regions.front();

            for (auto& part : region.pending_parts)
            {
                out << part;
            }

            // The parts are printed now, they must not be printed again
            // when the region is released.
            region.pending_parts.clear();

            // If the region is still held then we don't
            // want to start printing stuff from the next region.
            if (region.is_held)
                break;

            regions.pop_front();
        }
    }

   public:
    SynchronizedRegionLogger(std::ostream& s) :
        out(s) {}

    [[nodiscard]] Region new_region() {
        const auto id = init_next_region();
        return Region(*this, id);
    }
};

extern SynchronizedRegionLogger sync_region_cout;

template<typename T, std::size_t Size, std::size_t... Sizes>
class MultiArray;

namespace Detail {

template<typename T, std::size_t Size, std::size_t... Sizes>
struct MultiArrayHelper {
    using ChildType = MultiArray<T, Sizes...>;
};

template<typename T, std::size_t Size>
struct MultiArrayHelper<T, Size> {
    using ChildType = T;
};

template<typename To, typename From>
constexpr bool is_strictly_assignable_v =
  std::is_assignable_v<To&, From> && (std::is_same_v<To, From> || !std::is_convertible_v<From, To>);

} // namespace Detail

// MultiArray is a generic N-dimensional array.
template<typename T, std::size_t Size, std::size_t... Sizes>
class MultiArray {
    using ChildType = typename Detail::MultiArrayHelper<T, Size, Sizes...>::ChildType;
    using ArrayType = std::array<ChildType, Size>;
    ArrayType data_;

   public:
    using value_type             = typename ArrayType::value_type;
    using size_type              = typename ArrayType::size_type;
    using difference_type        = typename ArrayType::difference_type;
    using reference              = typename ArrayType::reference;
    using const_reference        = typename ArrayType::const_reference;
    using pointer                = typename ArrayType::pointer;
    using const_pointer          = typename ArrayType::const_pointer;
    using iterator               = typename ArrayType::iterator;
    using const_iterator         = typename ArrayType::const_iterator;
    using reverse_iterator       = typename ArrayType::reverse_iterator;
    using const_reverse_iterator = typename ArrayType::const_reverse_iterator;

    constexpr auto&       at(size_type index) noexcept { return data_.at(index); }
    constexpr const auto& at(size_type index) const noexcept { return data_.at(index); }

    constexpr auto&       operator[](size_type index) noexcept { return data_[index]; }
    constexpr const auto& operator[](size_type index) const noexcept { return data_[index]; }

    constexpr auto&       front() noexcept { return data_.front(); }
    constexpr const auto& front() const noexcept { return data_.front(); }
    constexpr auto&       back() noexcept { return data_.back(); }
    constexpr const auto& back() const noexcept { return data_.back(); }

    auto*       data() { return data_.data(); }
    const auto* data() const { return data_.data(); }

    constexpr auto begin() noexcept { return data_.begin(); }
    constexpr auto end() noexcept { return data_.end(); }
    constexpr auto begin() const noexcept { return data_.begin(); }
    constexpr auto end() const noexcept { return data_.end(); }
    constexpr auto cbegin() const noexcept { return data_.cbegin(); }
    constexpr auto cend() const noexcept { return data_.cend(); }

    constexpr auto rbegin() noexcept { return data_.rbegin(); }
    constexpr auto rend() noexcept { return data_.rend(); }
    constexpr auto rbegin() const noexcept { return data_.rbegin(); }
    constexpr auto rend() const noexcept { return data_.rend(); }
    constexpr auto crbegin() const noexcept { return data_.crbegin(); }
    constexpr auto crend() const noexcept { return data_.crend(); }

    constexpr bool      empty() const noexcept { return data_.empty(); }
    constexpr size_type size() const noexcept { return data_.size(); }
    constexpr size_type max_size() const noexcept { return data_.max_size(); }

    template<typename U>
    void fill(const U& v) {
        static_assert(Detail::is_strictly_assignable_v<T, U>,
                      "Cannot assign fill value to entry type");
        for (auto& ele : data_)
        {
            if constexpr (sizeof...(Sizes) == 0)
                ele = v;
            else
                ele.fill(v);
        }
    }

    constexpr void swap(MultiArray<T, Size, Sizes...>& other) noexcept { data_.swap(other.data_); }
};

// Returns a string that represents the current time. (Used for log output when learning evaluation function)
std::string now_string();
void        sleep(int ms);

namespace Algo {
// Fisher-Yates
template<typename Rng, typename T>
void shuffle(std::vector<T>& buf, Rng&& prng) {
    const auto size = buf.size();
    for (uint64_t i = 0; i < size; ++i)
        std::swap(buf[i], buf[prng.rand(size - i) + i]);
}
}

} // namespace Stockfish

#endif
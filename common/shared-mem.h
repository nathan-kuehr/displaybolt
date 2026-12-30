#ifndef __SHARED_MEM_H__
#define __SHARED_MEM_H__

#include "magic.h"
#include "protocol.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <swift/bridging>


inline constexpr size_t ShmCacheLine = 128;
inline constexpr size_t ShmNameMax   = 31;


static constexpr bool isPowerOfTwo(size_t n) {
    return n && ((n & (n - 1)) == 0);
}

/// @brief Memory layout shared by both processes
template<class T, size_t N> struct SharedRingRaw {
    alignas(ShmCacheLine) std::atomic<uint32_t> magic{0};
    /// @brief Write head of audio plugin
    alignas(ShmCacheLine) std::atomic<uint64_t> write_pos{0};
    /// @brief Read pos of sender
    alignas(ShmCacheLine) std::atomic<uint64_t> read_pos{0};

    /// @brief Data
    alignas(ShmCacheLine) T data[N];

    static constexpr uint32_t Magic = MAGIC_4CC("DPBM");

    static_assert(isPowerOfTwo(N), "N must be a power of two");
    static_assert(std::is_trivially_copyable_v<T>, "T is copied with memcpy");
    static_assert(std::atomic<uint32_t>::is_always_lock_free,
                  "Need lock-free atomics for IPC");
    static_assert(std::atomic<uint64_t>::is_always_lock_free,
                  "Need lock-free atomics for IPC");
};


template<class T, size_t N> class SharedRingBuffer {
public:
    using Raw        = SharedRingRaw<T, N>;
    using SampleType = T;

    enum class Role { Create, Open };

    /// @brief Constructor
    SharedRingBuffer(std::string_view name, Role role);
    // No copy-constructor allowed
    SharedRingBuffer(const SharedRingBuffer &) = delete;

    SharedRingBuffer(SharedRingBuffer &&);
    SharedRingBuffer &operator=(const SharedRingBuffer &) = delete;
    SharedRingBuffer &operator=(SharedRingBuffer &&)      = delete;

    ~SharedRingBuffer();

    /// @brief False if mapping failed
    inline bool valid() const noexcept { return shared_ != nullptr; }


    size_t write(const T *src, size_t n) const noexcept;
    size_t read(T *dest, size_t n) const noexcept;

    size_t skipToLatest() const noexcept;


private:
    const std::string name_;
    Role              role_;
    Raw              *shared_;

    static Raw *create(const std::string &name) noexcept;
    static Raw *open(const std::string &name) noexcept;
};

#include "shared-mem.tpp"


/// @brief
class SWIFT_UNSAFE_REFERENCE SharedAudioRingBuffer
: public SharedRingBuffer<AudioSample, 1 << 16> {
public:
    using SharedRingBuffer = SharedRingBuffer<AudioSample, 1 << 16>;

    static constexpr std::string_view AudioName = "/displaybolt.audio";

    /// @brief
    explicit SharedAudioRingBuffer(Role role)
    : SharedRingBuffer(AudioName, role) {}
};


#endif // __SHARED_MEM_H__

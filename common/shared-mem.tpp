#include <utility>

template<class T, size_t N>
inline SharedRingBuffer<T, N>::SharedRingBuffer(std::string_view name, Role role) : name_(name), role_(role), shared_(role == Role::Create ? create(name_) : open(name_)) {}

template<class T, size_t N>
inline SharedRingBuffer<T, N>::SharedRingBuffer(SharedRingBuffer &&rhs): name_(rhs.name_), role_(rhs.role_), shared_(std::exchange(rhs.shared_, nullptr)) {}

template<class T, size_t N>
inline SharedRingBuffer<T, N>::~SharedRingBuffer() {
    if (shared_) {
        munmap(shared_, sizeof(Raw));

        if (role_ == Role::Create) {
            shm_unlink(name_.c_str());
        }
    }
}

template<class T, size_t N>
inline size_t SharedRingBuffer<T, N>::write(const T*src, size_t n) const noexcept {
    if (!valid() || !src) return 0;

    const uint64_t w = shared_->write_pos.load(std::memory_order_relaxed);
    const uint64_t r = shared_->read_pos.load(std::memory_order_acquire);

    n = std::min<uint64_t>(n, N - std::min<uint64_t>(w - r, N));
    if (!n) return 0;

    uint64_t i = w % N, end = (w + n) % N;
    if (i < end) {
        std::memcpy(&shared_->data[i], src, n * sizeof(T));
    } else {
        std::memcpy(&shared_->data[i], src, (N - i) * sizeof(T));
        std::memcpy(shared_->data, src + (N - i), end * sizeof(T));
    }

    // Publish updated data with release
    shared_->write_pos.store(w + n, std::memory_order_release);
    return n;
}

template<class T, size_t N>
inline size_t SharedRingBuffer<T, N>::read(T*dest, size_t n) const noexcept {
    if (!valid() || !dest) return 0;

    const uint64_t w = shared_->write_pos.load(std::memory_order_acquire);
    const uint64_t r = shared_->read_pos.load(std::memory_order_relaxed);

    n = std::min<uint64_t>(n, std::min<uint64_t>(w - r, N));
    if (!n) return 0;

    uint64_t i = r % N, end = (r + n) % N;

    if (i < end) {
        std::memcpy(dest, &shared_->data[i], n * sizeof(T));
    } else {
        std::memcpy(dest, &shared_->data[i], (N - i) * sizeof(T));
        std::memcpy(dest + (N - i), shared_->data, end * sizeof(T));
    }

    // Free the slots only after copying out
    shared_->read_pos.store(r + n, std::memory_order_release);
    return n;
}

template<class T, size_t N>
inline size_t SharedRingBuffer<T, N>::skipToLatest() const noexcept {
    if (!valid()) return 0;

    const uint64_t w = shared_->write_pos.load(std::memory_order_acquire);
    const uint64_t r = shared_->read_pos.load(std::memory_order_relaxed);

    // Nothing copied out -> just free all slots
    shared_->read_pos.store(w, std::memory_order_release);
    return w - r;
}


template<class T, size_t N>
inline typename SharedRingBuffer<T, N>::Raw *SharedRingBuffer<T, N>::create(const std::string &name) noexcept {
    if (name.size() > ShmNameMax) {
        std::cerr << "shared-mem: name too long (max " << ShmNameMax << "): " << name << std::endl;
        return nullptr;
    }

    // Delete any previously created shared memory with this name
    shm_unlink(name.c_str());

    // Create shared mem object & set size
    int fd = shm_open(name.c_str(), O_CREAT | O_EXCL | O_RDWR, 0666);
    if (fd == -1) {
        std::cerr << "shared-mem: shm_open(" << name << "): " << std::strerror(errno) << std::endl;
        return nullptr;
    }
    if (ftruncate(fd, sizeof(Raw)) == -1) {
        std::cerr << "shared-mem: ftruncate(" << name << "): " << std::strerror(errno) << std::endl;
        close(fd);
        shm_unlink(name.c_str());
        return nullptr;
    }

    // Map to address space
    void *p = mmap(nullptr, sizeof(Raw), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        std::cerr << "shared-mem: mmap(" << name << "): " << std::strerror(errno) << std::endl;
        close(fd);
        shm_unlink(name.c_str());
        return nullptr;
    }
    close(fd);

    Raw *raw = new (p) Raw();
    raw->magic.store(Raw::Magic, std::memory_order_release); // Release -> data ready now
    return raw;
}

template<class T, size_t N>
inline typename SharedRingBuffer<T, N>::Raw *SharedRingBuffer<T, N>::open(const std::string &name) noexcept {
    // Open shared memory device
    int fd = shm_open(name.c_str(), O_RDWR, 0);
    if (fd < 0) {
        std::cerr << "shared-mem: shm_open(" << name << "): " << std::strerror(errno) << std::endl;
        return nullptr;
    }

    // Check if size matches
    struct stat st;
    if (fstat(fd, &st) < 0) {
        std::cerr << "shared-mem: fstat(" << name << "): " << std::strerror(errno) << std::endl;
        close(fd);
        return nullptr;
    }
    if (st.st_size < static_cast<off_t>(sizeof(Raw))) {
        std::cerr << "shared-mem: " << name << " has " << st.st_size << " bytes, expected " << sizeof(Raw) << std::endl;
        close(fd);
        return nullptr;
    }

    void *p = mmap(nullptr, sizeof(Raw), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        std::cerr << "shared-mem: mmap(" << name << "): " << std::strerror(errno) << std::endl;
        close(fd);
        return nullptr;
    }
    close(fd);

    // Creator maybe not done yet
    Raw *raw = static_cast<Raw *>(p);
    if (raw->magic.load(std::memory_order_acquire) != Raw::Magic) { // acquire -> "wait" for init
        std::cerr << "shared-mem: " << name << " not ready (magic missing)" << std::endl;
        munmap(p, sizeof(Raw));
        return nullptr;
    }
    return raw;
}

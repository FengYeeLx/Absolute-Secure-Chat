#include "core/memory.hpp"
#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#include <mutex>
#else
#include <sys/mman.h>
#endif

namespace asc {
#ifdef _WIN32
namespace {
bool lock_pages(void* p, size_t n) {
    if (VirtualLock(p, n)) {
        return true;
    }
    if (GetLastError() != ERROR_WORKING_SET_QUOTA) {
        return false;
    }
    // Some Windows processes start with a working-set minimum below a single
    // camera frame. Raise only this process's lock quota, on demand.
    static std::mutex quota;
    std::lock_guard guard(quota);
    SIZE_T low = 0, high = 0;
    HANDLE self = GetCurrentProcess();
    if (!GetProcessWorkingSetSize(self, &low, &high)) {
        return false;
    }
    low += n + 65536;
    if (low > 16 * 1024 * 1024) {
        return false;
    }
    return SetProcessWorkingSetSize(self, low, high > low ? high : low + 65536) && VirtualLock(p, n);
}
} // namespace
#endif
void wipe(Mutable bytes) noexcept {
    if (!bytes.empty()) {
        OPENSSL_cleanse(bytes.data(), bytes.size());
    }
}

void randomize(Mutable out) {
    require(RAND_priv_bytes_ex(nullptr, out.data(), out.size(), 256) == 1, "Random source failed");
}

unsigned uniform(unsigned bound) {
    require(bound != 0);
    unsigned x;
    do {
        randomize({reinterpret_cast<Byte*>(&x), sizeof x});
    } while (x < (0u - bound) % bound);
    return x % bound;
}

Secret::Secret(size_t n) : size_(n) {
    require(n > 0);
#ifdef _WIN32
    ptr_ = static_cast<Byte*>(VirtualAlloc(nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!ptr_ || !lock_pages(ptr_, n)) {
        if (ptr_) {
            VirtualFree(ptr_, 0, MEM_RELEASE);
        }
        throw std::runtime_error("Cannot lock sensitive memory");
    }
#else
    auto p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED || mlock(p, n) != 0) {
        if (p != MAP_FAILED) {
            munmap(p, n);
        }
        throw std::runtime_error("Cannot lock sensitive memory");
    }
#ifdef MADV_DONTDUMP
    madvise(p, n, MADV_DONTDUMP);
#endif
    ptr_ = static_cast<Byte*>(p);
#endif
}

void Secret::reset() noexcept {
    if (!ptr_) {
        return;
    }
    wipe(edit());
#ifdef _WIN32
    VirtualUnlock(ptr_, size_);
    VirtualFree(ptr_, 0, MEM_RELEASE);
#else
    munlock(ptr_, size_);
    munmap(ptr_, size_);
#endif
    ptr_ = nullptr;
    size_ = 0;
}

Secret::Secret(Secret&& o) noexcept {
    *this = std::move(o);
}

Secret& Secret::operator=(Secret&& o) noexcept {
    if (this != &o) {
        reset();
        ptr_ = std::exchange(o.ptr_, nullptr);
        size_ = std::exchange(o.size_, 0);
    }
    return *this;
}
} // namespace asc

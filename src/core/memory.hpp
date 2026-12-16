#pragma once
#include <cstdint>
#include <cstddef>
#include <span>
#include <vector>
#include <stdexcept>

namespace asc {
using Byte = std::uint8_t;
using Bytes = std::vector<Byte>;
using View = std::span<const Byte>;
using Mutable = std::span<Byte>;

inline void require(bool ok, const char* description = "Invalid or unauthenticated data") {
    if (!ok) {
        throw std::runtime_error(description);
    }
}

void randomize(Mutable out);
unsigned uniform(unsigned bound);
void wipe(Mutable data) noexcept;

// Each allocation has private pages. No copies, resizing or silent fallback to pageable storage.
class Secret {
    Byte* ptr_ = nullptr;
    size_t size_ = 0;

  public:
    Secret() = default;
    explicit Secret(size_t n);
    Secret(const Secret&) = delete;
    Secret& operator=(const Secret&) = delete;
    Secret(Secret&& other) noexcept;
    Secret& operator=(Secret&& other) noexcept;

    ~Secret() { reset(); }

    void reset() noexcept;

    size_t size() const { return size_; }

    Byte* data() { return ptr_; }

    const Byte* data() const { return ptr_; }

    View view() const { return {ptr_, size_}; }

    Mutable edit() { return {ptr_, size_}; }
};
} // namespace asc

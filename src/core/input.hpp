#pragma once
#include "core/crypto.hpp"
#include <string_view>

namespace asc {
struct Mapping {
    Byte (*encode)(Byte, Byte);
    Byte (*decode)(Byte, Byte);
};

std::span<const Mapping> default_mappings();

// Only a transient redraw or confirmation materializes the complete draft.
class Keyboard {
    Secret noise_{text_limit + 24}, coded_{text_limit + 24};
    std::span<const Mapping> policies_;
    Mapping current_{};
    size_t count_ = 0, used_ = 0;
    bool shifted_ = false;
    std::array<Byte, 48> layout_{};
    void shuffle();
    void pack(View text);

  public:
    explicit Keyboard(std::span<const Mapping> policies = default_mappings());

    View layout() const { return layout_; }

    size_t size() const { return count_; }

    size_t encoded_size() const { return used_; }

    bool shifted() const { return shifted_; }

    void shift();
    void select(size_t key);
    void erase();
    Secret preview() const;
    Secret take();
    void cancel() noexcept;
};

std::string placeholders(size_t length);

// The caller supplies monotonic milliseconds. Expiry also applies before each paint.
class Exposure {
    Message active_{Kind::text, {}};
    uint64_t until_ = 0;

  public:
    void reveal(Message message, uint64_t now);
    void hide() noexcept;
    bool visible(uint64_t now);

    Kind kind() const { return active_.kind; }

    View contents(uint64_t now);
};
} // namespace asc

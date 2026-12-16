#pragma once
#include "core/memory.hpp"
#include <array>
#include <memory>
#include <string>

namespace asc {
constexpr size_t text_limit = 144;
constexpr unsigned photo_width = 640, photo_height = 480;
constexpr size_t photo_size = photo_width * photo_height * 3;
constexpr size_t max_frame = photo_size + 128;
constexpr size_t text_record = 256;
constexpr size_t inner_tag = 32;
constexpr size_t image_record = photo_size + 4 + inner_tag;
constexpr size_t sealed_text_size = text_record + 16;
constexpr size_t photo_pad_size = 2 * image_record;
constexpr size_t offer_size = 12 + 1568 + 32 + 2592 + 4627;
constexpr size_t answer_size = offer_size;

enum class Kind : Byte { ready = 1, text = 2, photo = 3 };

struct Message {
    Kind kind;
    Secret payload;
};

// A non-default suite must have its own ID and use the same sizes: 32-byte key,
// 12-byte nonce, 16-byte tag. Both peers explicitly bind the ID to the handshake.
struct Suite {
    uint32_t id;
    void (*encrypt)(View key, View nonce, View aad, View plain, Mutable cipher, Mutable tag);
    bool (*decrypt)(View key, View nonce, View aad, View cipher, View tag, Mutable plain);
};

extern const Suite standard;

class Channel {
    struct Direction {
        Secret chain, pad;
        size_t offset = 0;
        uint64_t counter = 0;
        Secret key() const;
        void advance(size_t bytes);
    };

    Direction tx_, rx_;
    std::array<Byte, 32> binding_{};
    Suite suite_;
    bool confirmed_ = false;
    bool failed_ = false;
    bool pad_ = false;
    friend class Handshake;
    Channel(View combined, View transcript, bool host, Suite suite, Secret pad);

  public:
    Channel(Channel&&) = default;
    Channel& operator=(Channel&&) = default;
    std::string fingerprint() const;

    // Call only after comparing the entire fingerprint over an independent channel.
    void confirm() { confirmed_ = true; }

    bool padded() const { return pad_; }

    Bytes seal(Kind kind, View data);
    Message open(View frame);
    void forget_unopened_text();
};

struct Reply {
    Bytes wire;
    Channel channel;
};

// Host creates a single-use offer. No long-term keys, contact store or resume tokens.
class Handshake {
    struct Keys;
    std::unique_ptr<Keys> keys_;
    Bytes wire_;
    Suite suite_;
    Secret pad_;

  public:
    explicit Handshake(Secret pad = {}, Suite suite = standard);
    ~Handshake();

    View offer() const { return wire_; }

    Channel finish(View reply);
    static Reply answer(View offer, Secret pad = {}, Suite suite = standard);
};

void init_crypto();
} // namespace asc

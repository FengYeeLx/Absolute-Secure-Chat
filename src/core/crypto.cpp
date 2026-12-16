#include "core/crypto.hpp"
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/crypto.h>
#include <openssl/params.h>
#include <algorithm>
#include <cstring>
#include <limits>

namespace asc {
namespace {
template <auto Free, class T> auto own(T* p) {
    require(p != nullptr, "Crypto provider unavailable");
    return std::unique_ptr<T, decltype(Free)>(p, Free);
}

using PKey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
constexpr auto kem = "ML-KEM-1024";
constexpr auto dsa = "ML-DSA-87";
constexpr auto dh = "X25519";
constexpr size_t pk_offset = 12 + 1568 + 32;
constexpr size_t body_size = pk_offset + 2592;
constexpr size_t tag_size = 16;

void put32(Mutable b, uint32_t n) {
    for (int i = 3; i >= 0; --i, n >>= 8) {
        b[i] = Byte(n);
    }
}

std::array<Byte, 12> prefix(bool reply, uint32_t id, bool pad) {
    std::array<Byte, 12> h{'A', 'S', 'C', 1, Byte(reply), Byte(pad), 0, 0};
    put32(Mutable(h).subspan(8), id);
    return h;
}

auto context(EVP_PKEY* key) {
    return own<EVP_PKEY_CTX_free>(EVP_PKEY_CTX_new_from_pkey(nullptr, key, nullptr));
}

auto context(const char* algorithm) {
    return own<EVP_PKEY_CTX_free>(EVP_PKEY_CTX_new_from_name(nullptr, algorithm, nullptr));
}

PKey generate(const char* name) {
    auto c = context(name);
    require(EVP_PKEY_keygen_init(c.get()) == 1);
    EVP_PKEY* p = nullptr;
    require(EVP_PKEY_generate(c.get(), &p) == 1);
    return own<EVP_PKEY_free>(p);
}

void publish(const PKey& key, Mutable target) {
    size_t n = 0;
    require(EVP_PKEY_get_octet_string_param(key.get(), OSSL_PKEY_PARAM_PUB_KEY, target.data(),
                                            target.size(), &n) == 1 &&
            n == target.size());
}

PKey import(const char* name, View pub) {
    auto c = context(name);
    OSSL_PARAM param[] = {OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY,
                                                            const_cast<Byte*>(pub.data()), pub.size()),
                          OSSL_PARAM_construct_end()};
    require(EVP_PKEY_fromdata_init(c.get()) == 1);
    EVP_PKEY* key = nullptr;
    require(EVP_PKEY_fromdata(c.get(), &key, EVP_PKEY_PUBLIC_KEY, param) == 1);
    return own<EVP_PKEY_free>(key);
}

Bytes join(View a, View b) {
    Bytes data(a.size() + b.size());
    std::copy(a.begin(), a.end(), data.begin());
    std::copy(b.begin(), b.end(), data.begin() + a.size());
    return data;
}

void sign(Mutable wire, View offer) {
    auto sk = generate(dsa);
    publish(sk, wire.subspan(pk_offset, 2592));
    auto data = join(offer, wire.first(body_size));
    auto c = own<EVP_MD_CTX_free>(EVP_MD_CTX_new());
    size_t n = wire.size() - body_size;
    require(EVP_DigestSignInit(c.get(), nullptr, nullptr, nullptr, sk.get()) == 1 &&
            EVP_DigestSign(c.get(), wire.data() + body_size, &n, data.data(), data.size()) == 1 &&
            n == wire.size() - body_size);
}

void verify(View wire, View offer, const Suite& suite, bool pad) {
    auto h = prefix(!offer.empty(), suite.id, pad);
    require(wire.size() == offer_size && std::equal(h.begin(), h.end(), wire.begin()));
    auto pk = import(dsa, wire.subspan(pk_offset, 2592));
    auto data = join(offer, wire.first(body_size));
    auto c = own<EVP_MD_CTX_free>(EVP_MD_CTX_new());
    require(EVP_DigestVerifyInit(c.get(), nullptr, nullptr, nullptr, pk.get()) == 1 &&
            EVP_DigestVerify(c.get(), wire.data() + body_size, wire.size() - body_size, data.data(),
                             data.size()) == 1);
}

void agree(const PKey& key, View peer, Mutable out) {
    auto pub = import(dh, peer.subspan(12 + 1568, 32));
    auto c = context(key.get());
    size_t n = out.size();
    require(EVP_PKEY_derive_init(c.get()) == 1 && EVP_PKEY_derive_set_peer(c.get(), pub.get()) == 1 &&
            EVP_PKEY_derive(c.get(), out.data(), &n) == 1 && n == out.size());
}

Secret mac(View key, View input) {
    Secret out(64);
    size_t n = 0;
    require(EVP_Q_mac(nullptr, "HMAC", nullptr, "SHA512", nullptr, key.data(), key.size(), input.data(),
                      input.size(), out.data(), out.size(), &n) &&
            n == out.size());
    return out;
}

Secret expand(View key, Byte label) {
    // Single-block HKDF-Expand, disjoint direction, confirmation and chain labels.
    const Byte info[]{'A', 'S', 'C', 1, label, 1};
    return mac(key, info);
}

void encrypt(View key, View nonce, View aad, View plain, Mutable cipher, Mutable tag) {
    auto c = own<EVP_CIPHER_CTX_free>(EVP_CIPHER_CTX_new());
    int n = 0, last = 0;
    require(EVP_EncryptInit_ex(c.get(), EVP_aes_256_gcm(), nullptr, key.data(), nonce.data()) == 1 &&
            EVP_EncryptUpdate(c.get(), nullptr, &n, aad.data(), int(aad.size())) == 1 &&
            EVP_EncryptUpdate(c.get(), cipher.data(), &n, plain.data(), int(plain.size())) == 1 &&
            size_t(n) == plain.size() && EVP_EncryptFinal_ex(c.get(), cipher.data() + n, &last) == 1 &&
            last == 0 &&
            EVP_CIPHER_CTX_ctrl(c.get(), EVP_CTRL_GCM_GET_TAG, int(tag.size()), tag.data()) == 1);
}

bool decrypt(View key, View nonce, View aad, View cipher, View tag, Mutable plain) {
    auto c = own<EVP_CIPHER_CTX_free>(EVP_CIPHER_CTX_new());
    int n = 0, last = 0;
    return EVP_DecryptInit_ex(c.get(), EVP_aes_256_gcm(), nullptr, key.data(), nonce.data()) == 1 &&
           EVP_DecryptUpdate(c.get(), nullptr, &n, aad.data(), int(aad.size())) == 1 &&
           EVP_DecryptUpdate(c.get(), plain.data(), &n, cipher.data(), int(cipher.size())) == 1 &&
           size_t(n) == cipher.size() &&
           EVP_CIPHER_CTX_ctrl(c.get(), EVP_CTRL_GCM_SET_TAG, int(tag.size()),
                               const_cast<Byte*>(tag.data())) == 1 &&
           EVP_DecryptFinal_ex(c.get(), plain.data() + n, &last) == 1 && last == 0;
}

std::array<Byte, 12> nonce(uint64_t count) {
    std::array<Byte, 12> iv{};
    for (int i = 11; i >= 4; --i, count >>= 8) {
        iv[i] = Byte(count);
    }
    return iv;
}

void valid_message(Kind kind, View data) {
    switch (kind) {
    case Kind::ready:
        require(data.empty());
        break;
    case Kind::photo:
        require(data.size() == photo_size);
        break;
    case Kind::text:
        require(!data.empty() && data.size() <= text_limit &&
                std::all_of(data.begin(), data.end(), [](Byte x) { return x >= 32 && x <= 126; }));
        break;
    default:
        require(false);
    }
}

void validate(Suite s, const Secret& pad) {
    require(s.id && s.encrypt && s.decrypt &&
            (s.id != standard.id || (s.encrypt == standard.encrypt && s.decrypt == standard.decrypt)));
    require(!pad.size() || (pad.size() % 2 == 0 && pad.size() >= text_record * 4), "Pad too short");
}
} // namespace

const Suite standard{1, encrypt, decrypt};

void init_crypto() {
    require(OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, nullptr) == 1);
}

struct Handshake::Keys {
    PKey k = generate(kem), x = generate(dh);
};

Handshake::~Handshake() = default;

Handshake::Handshake(Secret pad, Suite suite)
    : keys_(std::make_unique<Keys>()), wire_(offer_size), suite_(suite), pad_(std::move(pad)) {
    validate(suite_, pad_);
    auto h = prefix(false, suite.id, pad_.size() != 0);
    std::copy(h.begin(), h.end(), wire_.begin());
    publish(keys_->k, Mutable(wire_).subspan(12, 1568));
    publish(keys_->x, Mutable(wire_).subspan(12 + 1568, 32));
    sign(wire_, {});
}

Reply Handshake::answer(View offer, Secret pad, Suite suite) {
    validate(suite, pad);
    verify(offer, {}, suite, pad.size() != 0);
    Bytes response(answer_size);
    auto h = prefix(true, suite.id, pad.size() != 0);
    std::copy(h.begin(), h.end(), response.begin());
    Secret combined(64);
    auto peer = import(kem, offer.subspan(12, 1568));
    auto c = context(peer.get());
    size_t a = 1568, b = 32;
    require(EVP_PKEY_encapsulate_init(c.get(), nullptr) == 1 &&
            EVP_PKEY_encapsulate(c.get(), response.data() + 12, &a, combined.data(), &b) == 1 &&
            a == 1568 && b == 32);
    auto x = generate(dh);
    publish(x, Mutable(response).subspan(12 + 1568, 32));
    agree(x, offer, combined.edit().last(32));
    sign(response, offer);
    Channel session(combined.view(), join(offer, response), false, suite, std::move(pad));
    return {std::move(response), std::move(session)};
}

Channel Handshake::finish(View response) {
    require(keys_ != nullptr);
    auto keys = std::move(keys_);
    verify(response, wire_, suite_, pad_.size() != 0);
    Secret combined(64);
    auto c = context(keys->k.get());
    size_t n = 32;
    require(EVP_PKEY_decapsulate_init(c.get(), nullptr) == 1 &&
            EVP_PKEY_decapsulate(c.get(), combined.data(), &n, response.data() + 12, 1568) == 1 &&
            n == 32);
    agree(keys->x, response, combined.edit().last(32));
    return Channel(combined.view(), join(wire_, response), true, suite_, std::move(pad_));
}

Channel::Channel(View combined, View transcript, bool host, Suite suite, Secret pad)
    : suite_(suite), pad_(pad.size() != 0) {
    std::array<Byte, 64> salt{};
    require(EVP_Digest(transcript.data(), transcript.size(), salt.data(), nullptr, EVP_sha512(),
                       nullptr) == 1);
    auto root = mac(salt, combined);
    tx_.chain = expand(root.view(), host ? 1 : 2);
    rx_.chain = expand(root.view(), host ? 2 : 1);
    auto confirm = expand(root.view(), 3);
    std::copy_n(confirm.data(), binding_.size(), binding_.data());
    if (pad_) {
        size_t n = pad.size() / 2;
        tx_.pad = Secret(n);
        rx_.pad = Secret(n);
        std::copy_n(pad.data(), n, host ? tx_.pad.data() : rx_.pad.data());
        std::copy_n(pad.data() + n, n, host ? rx_.pad.data() : tx_.pad.data());
    }
}

std::string Channel::fingerprint() const {
    std::string s;
    constexpr char hex[] = "0123456789ABCDEF";
    for (auto b : binding_) {
        s += hex[b >> 4];
        s += hex[b & 15];
    }
    return s;
}

Secret Channel::Direction::key() const {
    require(chain.size() == 64 && counter != std::numeric_limits<uint64_t>::max());
    return expand(chain.view(), 4);
}

void Channel::Direction::advance(size_t bytes) {
    chain = expand(chain.view(), 5);
    ++counter;
    if (pad.size()) {
        wipe(pad.edit().subspan(offset, bytes));
        offset += bytes;
    }
}

Bytes Channel::seal(Kind kind, View data) {
    require(confirmed_ && !failed_, "Confirm peer first");
    valid_message(kind, data);
    size_t size = kind == Kind::photo ? image_record : text_record;
    require(!pad_ || size <= tx_.pad.size() - tx_.offset, "Pad exhausted");
    Secret plain(size);
    randomize(plain.edit());
    plain.data()[0] = Byte(kind);
    plain.data()[1] = Byte(data.size());
    std::copy(data.begin(), data.end(), plain.data() + 4);
    auto key = tx_.key();
    if (pad_) {
        // Authenticate the unmasked record too, so a damaged/different sheet
        // cannot produce plausible text. The inner MAC itself is pad-masked.
        auto tag = mac(key.view().last(32), plain.view().first(size - inner_tag));
        std::copy_n(tag.data(), inner_tag, plain.data() + size - inner_tag);
        for (size_t i = 0; i < size; ++i) {
            plain.data()[i] ^= tx_.pad.data()[tx_.offset + i];
        }
    }
    auto iv = nonce(tx_.counter);
    Bytes wire(size + tag_size);
    // Commit before handing bytes to the transport. A send failure ends the session.
    tx_.advance(size);
    suite_.encrypt(key.view().first(32), iv, binding_, plain.view(), Mutable(wire).first(size),
                   Mutable(wire).last(tag_size));
    return wire;
}

void Channel::forget_unopened_text() {
    // Burn the expected inbound slot without reconstructing its plaintext.
    // The next record must still authenticate under the next chain key.
    require(confirmed_ && !failed_);
    require(!pad_ || text_record <= rx_.pad.size() - rx_.offset, "Pad exhausted");
    rx_.advance(text_record);
}

Message Channel::open(View wire) {
    require(confirmed_ && !failed_ &&
            (wire.size() == text_record + tag_size || wire.size() == image_record + tag_size));
    size_t size = wire.size() - tag_size;
    require(!pad_ || size <= rx_.pad.size() - rx_.offset, "Pad exhausted");
    auto key = rx_.key();
    Secret plain(size);
    require(suite_.decrypt(key.view().first(32), nonce(rx_.counter), binding_, wire.first(size),
                           wire.last(tag_size), plain.edit()));
    if (pad_) {
        for (size_t i = 0; i < size; ++i) {
            plain.data()[i] ^= rx_.pad.data()[rx_.offset + i];
        }
        auto tag = mac(key.view().last(32), plain.view().first(size - inner_tag));
        if (CRYPTO_memcmp(tag.data(), plain.data() + size - inner_tag, inner_tag) != 0) {
            failed_ = true;
            rx_ = Direction{};
            tx_ = Direction{};
            throw std::runtime_error("Inconsistent one-time pad");
        }
    }
    rx_.advance(size);
    auto kind = Kind(plain.data()[0]);
    require((kind == Kind::photo) == (size == image_record));
    size_t n = kind == Kind::photo ? photo_size : plain.data()[1];
    require(n <= size - 4);
    View data = plain.view().subspan(4, n);
    valid_message(kind, data);
    Secret result;
    if (n) {
        result = Secret(n);
        std::copy(data.begin(), data.end(), result.data());
    }
    return {kind, std::move(result)};
}
} // namespace asc

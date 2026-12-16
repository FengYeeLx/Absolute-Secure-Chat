#include "core/input.hpp"
#include <algorithm>

namespace asc {
namespace {
constexpr std::string_view lower = "abcdefghijklmnopqrstuvwxyz1234567890-=[]\\;',./\x60 ";
constexpr std::string_view upper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()_+{}|:\"<>?~ ";
static_assert(lower.size() == 48 && upper.size() == 48);
const Mapping strategies[] = {
    {[](Byte a, Byte b) { return Byte(a ^ b); }, [](Byte a, Byte b) { return Byte(a ^ b); }},
    {[](Byte a, Byte b) { return Byte(a + b); }, [](Byte a, Byte b) { return Byte(a - b); }},
    {[](Byte a, Byte b) { return Byte(b - a); }, [](Byte a, Byte b) { return Byte(b - a); }}};
} // namespace

std::span<const Mapping> default_mappings() {
    return strategies;
}

Keyboard::Keyboard(std::span<const Mapping> policies) : policies_(policies) {
    require(!policies.empty());
    for (auto m : policies) {
        require(m.encode && m.decode);
    }
    shuffle();
}

void Keyboard::shuffle() {
    auto before = layout_;
    auto alphabet = shifted_ ? upper : lower;
    do {
        std::copy(alphabet.begin(), alphabet.end(), layout_.begin());
        for (unsigned i = layout_.size(); i > 1; --i) {
            std::swap(layout_[i - 1], layout_[uniform(i)]);
        }
    } while (layout_ == before);
}

void Keyboard::shift() {
    shifted_ = !shifted_;
    shuffle();
}

void Keyboard::pack(View text) {
    cancel();
    if (text.empty()) {
        return;
    }
    current_ = policies_[uniform(unsigned(policies_.size()))];
    used_ = 8 + text.size() + uniform(17);
    randomize(noise_.edit().first(used_));
    randomize(coded_.edit().first(used_));
    for (size_t i = 0; i < text.size(); ++i) {
        coded_.data()[8 + i] = current_.encode(text[i], noise_.data()[8 + i]);
    }
    count_ = text.size();
}

void Keyboard::select(size_t key) {
    require(key < layout_.size());
    if (count_ == text_limit) {
        return;
    }
    Secret next(count_ + 1);
    for (size_t i = 0; i < count_; ++i) {
        next.data()[i] = current_.decode(coded_.data()[8 + i], noise_.data()[8 + i]);
    }
    next.data()[count_] = layout_[key];
    pack(next.view());
    shuffle();
}

void Keyboard::erase() {
    if (count_) {
        auto text = preview();
        pack(text.view().first(count_ - 1));
    }
    shuffle();
}

Secret Keyboard::preview() const {
    if (!count_) {
        return {};
    }
    Secret tmp(count_);
    for (size_t i = 0; i < count_; ++i) {
        tmp.data()[i] = current_.decode(coded_.data()[8 + i], noise_.data()[8 + i]);
    }
    return tmp;
}

Secret Keyboard::take() {
    auto result = preview();
    cancel();
    return result;
}

void Keyboard::cancel() noexcept {
    wipe(noise_.edit());
    wipe(coded_.edit());
    used_ = count_ = 0;
}

std::string placeholders(size_t length) {
    require(length && length <= text_limit);
    // The length distribution is independent of the message, including accidental matches.
    std::string s(1 + uniform(text_limit), ' ');
    constexpr std::string_view glyphs = "#@$*+?!~&%";
    for (char& c : s) {
        c = glyphs[uniform(unsigned(glyphs.size()))];
    }
    return s;
}

void Exposure::reveal(Message message, uint64_t now) {
    require(message.kind != Kind::ready && message.payload.size() != 0);
    active_ = std::move(message);
    until_ = now + 10000;
}

void Exposure::hide() noexcept {
    active_.payload.reset();
    until_ = 0;
}

bool Exposure::visible(uint64_t now) {
    if (now >= until_) {
        hide();
    }
    return active_.payload.size() != 0;
}

View Exposure::contents(uint64_t now) {
    return visible(now) ? active_.payload.view() : View{};
}
} // namespace asc

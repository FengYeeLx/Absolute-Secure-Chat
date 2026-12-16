#include "core/photo.hpp"
#include <openssl/evp.h>

namespace asc {
std::string request_id(View offer) {
    require(offer.size() == offer_size);
    Byte digest[32];
    require(EVP_Digest(offer.data(), offer.size(), digest, nullptr, EVP_sha256(), nullptr) == 1);
    std::string result;
    for (auto b : digest) {
        const char* hex = "0123456789ABCDEF";
        result += hex[b >> 4];
        result += hex[b & 15];
    }
    return result;
}

PhotoRequest::PhotoRequest(Secret pad) : request_(std::make_unique<Handshake>(std::move(pad))) {
}

View PhotoRequest::offer() const {
    require(bool(request_));
    return request_->offer();
}

std::string PhotoRequest::load(Bytes packet) {
    require(request_ && packet.size() == sealed_photo_size);
    auto r = std::move(request_);
    auto channel = r->finish(View(packet).first(answer_size));
    channel_ = std::make_unique<Channel>(std::move(channel));
    envelope_ = std::move(packet);
    return channel_->fingerprint();
}

Message PhotoRequest::reveal() {
    require(bool(channel_));
    auto channel = std::move(channel_);
    auto packet = std::move(envelope_);
    channel->confirm();
    auto image = channel->open(View(packet).subspan(answer_size));
    require(image.kind == Kind::photo);
    return image;
}

PhotoSender::PhotoSender(View offer, Secret pad) : reply_(Handshake::answer(offer, std::move(pad))) {
}

Bytes PhotoSender::seal(Secret pixels) {
    require(permitted_ && !spent_);
    spent_ = true;
    auto image = reply_.channel.seal(Kind::photo, pixels.view());
    pixels.reset();
    auto packet = std::move(reply_.wire);
    packet.insert(packet.end(), image.begin(), image.end());
    return packet;
}
} // namespace asc

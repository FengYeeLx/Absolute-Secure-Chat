#pragma once
#include "core/crypto.hpp"

namespace asc {
constexpr size_t sealed_photo_size = answer_size + image_record + 16;
std::string request_id(View offer);

// One request accepts one response. No private data is serialised.
class PhotoRequest {
    std::unique_ptr<Handshake> request_;
    std::unique_ptr<Channel> channel_;
    Bytes envelope_;

  public:
    explicit PhotoRequest(Secret pad = {});
    View offer() const;
    std::string load(Bytes packet);
    Message reveal();
};

class PhotoSender {
    Reply reply_;
    bool permitted_ = false;
    bool spent_ = false;

  public:
    explicit PhotoSender(View offer, Secret pad = {});

    std::string fingerprint() const { return reply_.channel.fingerprint(); }

    void confirm_request() {
        permitted_ = true;
        reply_.channel.confirm();
    }

    Bytes seal(Secret pixels);
};
} // namespace asc

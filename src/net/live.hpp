#pragma once
#include "net/link.hpp"
#include <deque>
#include <mutex>
#include <thread>

namespace asc::net {
// All message encryption and all display state belong to the caller. The worker
// only exchanges packets and transfers ownership of freshly established keys.
class Live {
    struct Packet {
        size_t peer;
        Bytes bytes;
        Time arrived;
    };

    struct Contact {
        Channel channel;
        bool verified = false, ready = false;
        std::optional<Packet> pending;
    };

    std::vector<Contact> contacts_;
    bool publisher_ = false, subscriber_ = false;
    Time idle_ = Clock::now() + 90s;
    std::mutex lock_;
    std::vector<Channel> established_;
    std::deque<Packet> incoming_, outgoing_;
    std::string failure_;
    std::jthread worker_;
    void work(std::stop_token, const Config&, Secret);
    void enqueue(size_t, Bytes);
    void process(Packet);

  public:
    Live(Config cfg, Secret pad = {});
    ~Live();
    void update();

    size_t size() const { return contacts_.size(); }

    bool active() const;

    bool can_send() const { return active() && !subscriber_; }

    size_t current() const;
    std::string fingerprint() const;
    void confirm();
    void send_text(View text);
    bool pending() const;
    Message reveal();
};
} // namespace asc::net

#include "net/live.hpp"
#include <algorithm>
#include <utility>

namespace asc::net {
Live::Live(Config cfg, Secret pad)
    : publisher_(cfg.mode == Mode::broadcast && cfg.host),
      subscriber_(cfg.mode == Mode::broadcast && !cfg.host),
      worker_([this, cfg = std::move(cfg), pad = std::move(pad)](std::stop_token t) mutable {
          work(t, cfg, std::move(pad));
      }) {
}

Live::~Live() {
    worker_.request_stop();
    contacts_.clear();
    worker_.join();
}

void Live::work(std::stop_token t, const Config& c, Secret pad) try {
    auto peers = net::connect(c, t, std::move(pad));
    {
        std::lock_guard guard(lock_);
        for (auto& peer : peers) {
            established_.push_back(std::move(peer.channel));
        }
    }
    while (!t.stop_requested()) {
        std::deque<Packet> sending;
        {
            std::lock_guard guard(lock_);
            sending.swap(outgoing_);
        }
        for (auto& p : sending) {
            require(!t.stop_requested() && Clock::now() < p.arrived + 8s, "Outbound packet expired");
            peers.at(p.peer).link->send(p.bytes);
        }
        for (size_t i = 0; i < peers.size(); ++i) {
            if (auto data = peers[i].link->poll(i == 0 ? 15ms : 0ms)) {
                require(data->size() == sealed_text_size, "Unexpected live frame");
                std::lock_guard guard(lock_);
                require(incoming_.size() < 16, "Incoming queue full");
                incoming_.push_back({i, std::move(*data), Clock::now()});
            }
        }
    }
} catch (const std::exception& e) {

    std::lock_guard guard(lock_);
    failure_ = e.what();
}

void Live::enqueue(size_t i, Bytes bytes) {
    std::lock_guard guard(lock_);
    require(outgoing_.size() < 16, "Outgoing queue full");
    outgoing_.push_back({i, std::move(bytes), Clock::now()});
}

bool Live::active() const {
    return !contacts_.empty() &&
           std::ranges::all_of(contacts_, [](auto& x) { return x.ready && x.verified; });
}

size_t Live::current() const {
    size_t i = 0;
    while (i < contacts_.size() && contacts_[i].verified) {
        ++i;
    }
    return i;
}

std::string Live::fingerprint() const {
    return contacts_.at(current()).channel.fingerprint();
}

void Live::process(Packet p) {
    auto& member = contacts_.at(p.peer);
    if (member.verified && !member.ready) {
        require(member.channel.open(p.bytes).kind == Kind::ready);
        member.ready = true;
        idle_ = Clock::now() + 120s;
        return;
    }
    require(!publisher_ || !member.verified, "Unexpected subscriber message");
    if (member.pending) {
        require(member.ready, "Unexpected data before verification");
        member.channel.forget_unopened_text();
        wipe(member.pending->bytes);
    }
    member.pending = std::move(p);
}

void Live::update() {
    require(Clock::now() < idle_, "Session expired");
    std::deque<Packet> queue;
    {
        std::lock_guard guard(lock_);
        if (!failure_.empty()) {
            throw std::runtime_error(failure_);
        }
        if (!established_.empty()) {
            for (auto& channel : established_) {
                contacts_.push_back({std::move(channel), false, false, {}});
            }
            established_.clear();
            idle_ = Clock::now() + 90s;
        }
        queue.swap(incoming_);
    }
    for (auto& p : queue) {
        process(std::move(p));
    }
    for (auto& x : contacts_) {
        if (x.pending && x.ready && Clock::now() >= x.pending->arrived + 20s) {
            x.channel.forget_unopened_text();
            wipe(x.pending->bytes);
            x.pending.reset();
        }
    }
}

void Live::confirm() {
    size_t index = current();
    auto& x = contacts_.at(index);
    x.channel.confirm();
    x.verified = true;
    enqueue(index, x.channel.seal(Kind::ready, {}));
    if (x.pending) {
        Packet p = std::move(*x.pending);
        x.pending.reset();
        process(std::move(p));
    }
}

void Live::send_text(View text) {
    require(can_send());
    for (size_t i = 0; i < size(); ++i) {
        enqueue(i, contacts_[i].channel.seal(Kind::text, text));
    }
    idle_ = Clock::now() + 120s;
}

bool Live::pending() const {
    return active() && !publisher_ && contacts_.front().pending.has_value();
}

Message Live::reveal() {
    require(pending());
    auto& x = contacts_.front();
    Packet p = std::move(*x.pending);
    x.pending.reset();
    require(Clock::now() < p.arrived + 20s, "Message expired");
    auto m = x.channel.open(p.bytes);
    require(m.kind == Kind::text);
    idle_ = Clock::now() + 120s;
    return m;
}
} // namespace asc::net

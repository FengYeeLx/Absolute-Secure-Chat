#include "net/socket.hpp"
#include <openssl/evp.h>
#include <map>
#include <thread>

namespace asc::net {
namespace {
using Slot = std::array<Byte, 32>;

struct Item {
    Time until;
    Bytes data;

    ~Item() { wipe(data); }
};

// Each direction and sequence uses a different take-once address. The room is
// out-of-band rendezvous data only. It never enters the channel key schedule.
class Mailbox final : public Link {
    Config cfg;
    std::stop_token stop;
    uint32_t tx = 0, rx = 0;
    Time next{};

    Socket request(bool write) {
        Bytes key(cfg.room.begin(), cfg.room.end());
        key.resize(key.size() + 5);
        key[cfg.room.size()] = Byte(write == cfg.host);
        put(key.data() + key.size() - 4, write ? tx : rx);
        Byte header[33]{Byte(write)};
        require(EVP_Digest(key.data(), key.size(), header + 1, nullptr, EVP_sha256(), nullptr) == 1);
        auto s = tcp(cfg, stop);
        s.write(header, Clock::now() + 2s);
        return s;
    }

  public:
    Mailbox(Config c, std::stop_token t) : cfg(std::move(c)), stop(t) {
        require(cfg.room.size() >= 16 && cfg.room.size() <= 64,
                "Use a fresh room ID (16-64 characters)");
    }

    void send(View data) override {
        auto s = request(true);
        s.frame(data);
        Byte ok[1];
        s.read(ok, Clock::now() + 3s);
        require(ok[0] == 1, "Mailbox occupied");
        ++tx;
    }

    std::optional<Bytes> poll(std::chrono::milliseconds timeout) override {
        if (Clock::now() < next) {
            std::this_thread::sleep_for(timeout);
            return {};
        }
        next = Clock::now() + 250ms;
        auto frame = request(false).receive();
        if (frame.empty()) {
            return {};
        }
        ++rx;
        return frame;
    }
};
} // namespace

std::unique_ptr<Link> mailbox(const Config& cfg, std::stop_token t) {
    return std::make_unique<Mailbox>(cfg, t);
}

void serve_queue(const Config& cfg, std::stop_token t) {
    auto server = listener(cfg, t);
    std::map<Slot, Item> slots;
    while (!t.stop_requested()) {
        try {
            std::erase_if(slots, [](const auto& p) { return Clock::now() >= p.second.until; });
            if (!server.ready(false, Clock::now() + 100ms)) {
                continue;
            }
            auto s = accept_one(server, Clock::now() + 1s);
            Byte op[1];
            Slot id;
            auto end = Clock::now() + 1500ms;
            s.read(op, end);
            s.read(id, end);
            if (op[0] == 1) {
                auto frame = s.receive();
                if (frame.empty() || slots.contains(id) || slots.size() >= 16) {
                    continue;
                }
                auto& slot = slots[id];
                slot.data = std::move(frame);
                slot.until = Clock::now() + 20s;
                const Byte ok[]{1};
                s.write(ok, Clock::now() + 1s);
            } else if (op[0] == 0) {
                auto slot = slots.extract(id);
                if (slot.empty() || slot.mapped().until <= Clock::now()) {
                    s.frame({});
                } else {
                    s.frame(slot.mapped().data);
                }
            }
        } catch (const std::runtime_error&) {
            // A stalled, malformed or disconnected client cannot restart a consumed slot.
        }
    }
}
} // namespace asc::net

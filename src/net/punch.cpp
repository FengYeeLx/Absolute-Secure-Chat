#include "net/socket.hpp"
#include <openssl/evp.h>
#include <map>

namespace asc::net {
namespace {
using Token = std::array<Byte, 16>;

Token room_id(std::string_view room) {
    require(room.size() >= 16 && room.size() <= 64, "Use a fresh room ID (16-64 characters)");
    Byte hash[32];
    require(EVP_Digest(room.data(), room.size(), hash, nullptr, EVP_sha256(), nullptr) == 1);
    Token token;
    std::copy_n(hash, token.size(), token.begin());
    return token;
}

bool same(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

struct Meeting {
    Time until;
    sockaddr_in side[2]{};
};

void introduce(Socket& socket, const Token& id, const sockaddr_in& to, const sockaddr_in& other) {
    Byte reply[23]{'R'};
    std::copy(id.begin(), id.end(), reply + 1);
    std::memcpy(reply + 17, &other.sin_addr, 4);
    std::memcpy(reply + 21, &other.sin_port, 2);
    socket.datagram(to, reply);
}

constexpr size_t piece = 1100;

class Punch final : public Link {
    Socket s;
    sockaddr_in peer{};
    Token token;
    uint32_t sent = 0, received = 0;
    Bytes partial;
    std::optional<Bytes> pending;

    std::array<Byte, 25> header(Byte type, uint32_t id, uint32_t length) const {
        std::array<Byte, 25> data{type};
        std::copy(token.begin(), token.end(), data.begin() + 1);
        put(data.data() + 17, id);
        put(data.data() + 21, length);
        return data;
    }

    // Pump both directions even while waiting for a fragment acknowledgement.
    bool step(Time end) {
        Byte buf[1200];
        sockaddr_in src{};
        int len = s.packet(src, buf, end);
        if (len < 25 || !same(peer, src) || !std::equal(token.begin(), token.end(), buf + 1)) {
            return false;
        }
        auto id = get(buf + 17), total = get(buf + 21);
        if (buf[0] == 'A') {
            return len == 25 && id == sent;
        }
        if (buf[0] != 'D' || len == 25 || len > int(25 + piece) || !total || total > offer_size) {
            return false;
        }
        if (id == received && !pending) {
            require(partial.size() < total &&
                    size_t(len - 25) == std::min(piece, total - partial.size()));
            partial.insert(partial.end(), buf + 25, buf + len);
            if (partial.size() == total) {
                pending.emplace(std::move(partial));
                partial.clear();
            }
            ++received;
        }
        if (received != 0 && id == received - 1) {
            s.datagram(peer, header('A', id, 0));
        }
        return false;
    }

  public:
    Punch(const Config& c, std::stop_token t) : s(udp(t)), token(room_id(c.room)) {
        auto meeting = address(c.address, c.port);
        sockaddr_in local{};
        local.sin_family = AF_INET;
        s.bind_to(local);
        auto end = Clock::now() + 30s;
        while (true) {
            check(t, end);
            auto request = header(c.host ? 'H' : 'J', 0, 0);
            if (!peer.sin_port) {
                s.datagram(meeting, request);
            } else {
                s.datagram(peer, header('P', 0, 0));
            }
            auto next = Clock::now() + 150ms;
            while (Clock::now() < next) {
                Byte b[1200];
                sockaddr_in src{};
                int n = s.packet(src, b, next);
                if (n < 0) {
                    break;
                }
                if (n < 17 || !std::equal(token.begin(), token.end(), b + 1)) {
                    continue;
                }
                if (same(src, meeting) && n == 23 && b[0] == 'R' && !peer.sin_port) {
                    peer.sin_family = AF_INET;
                    std::memcpy(&peer.sin_addr, b + 17, 4);
                    std::memcpy(&peer.sin_port, b + 21, 2);
                    auto ip = ntohl(peer.sin_addr.s_addr);
                    require(peer.sin_port && ip && (ip >> 24) < 224, "Invalid rendezvous reply");
                    break;
                }
                if (peer.sin_port && same(peer, src) && n == 25 && b[0] == 'P') {
                    for (int k = 0; k < 3; ++k) {
                        s.datagram(peer, header('P', 0, 0));
                    }
                    return;
                }
            }
        }
    }

    void send(View frame) override {
        require(!frame.empty() && frame.size() <= offer_size);
        auto end = Clock::now() + 8s;
        for (size_t i = 0; i < frame.size(); i += piece) {
            auto h = header('D', sent, uint32_t(frame.size()));
            Bytes packet(h.begin(), h.end());
            auto part = frame.subspan(i, std::min(piece, frame.size() - i));
            packet.insert(packet.end(), part.begin(), part.end());
            bool done = false;
            while (!done) {
                check(s.stop, end);
                s.datagram(peer, packet);
                auto retry = Clock::now() + 200ms;
                while (!done && Clock::now() < retry) {
                    done = step(retry);
                }
            }
            ++sent;
        }
    }

    std::optional<Bytes> poll(std::chrono::milliseconds timeout) override {
        auto end = Clock::now() + timeout;
        if (!pending) {
            do {
                step(end);
            } while (!pending && Clock::now() < end);
        }
        return std::exchange(pending, {});
    }
};
} // namespace

std::unique_ptr<Link> punch(const Config& cfg, std::stop_token t) {
    return std::make_unique<Punch>(cfg, t);
}

void serve_punch(const Config& cfg, std::stop_token t) {
    auto server = udp(t);
    server.bind_to(address(cfg.address, cfg.port));
    std::map<Token, Meeting> rooms;
    while (!t.stop_requested()) {
        try {
            std::erase_if(rooms, [](const auto& p) { return p.second.until <= Clock::now(); });
            Byte buffer[1200];
            sockaddr_in src{};
            int n = server.packet(src, buffer, Clock::now() + 100ms);
            if (n != 25 || (buffer[0] != 'H' && buffer[0] != 'J')) {
                continue;
            }
            Token id;
            std::copy_n(buffer + 1, 16, id.begin());
            if (!rooms.contains(id) && rooms.size() >= 64) {
                continue;
            }
            auto& m = rooms[id];
            if (m.until == Time{}) {
                m.until = Clock::now() + 30s;
            }
            auto& slot = m.side[buffer[0] == 'H'];
            if (slot.sin_port && !same(slot, src)) {
                continue;
            }
            slot = src;
            if (m.side[0].sin_port && m.side[1].sin_port) {
                introduce(server, id, m.side[0], m.side[1]);
                introduce(server, id, m.side[1], m.side[0]);
                m.until = std::min(m.until, Clock::now() + 3s);
            }
        } catch (const std::runtime_error&) {
        }
    }
}
} // namespace asc::net

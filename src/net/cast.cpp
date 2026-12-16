#include "net/socket.hpp"

namespace asc::net {
namespace {
// Each subscriber negotiates independent keys over TCP. Only the encrypted
// host-to-subscriber records travel over the topic, with no multicast replies.
class Cast final : public Link {
    Socket control, group;
    sockaddr_in dst;
    bool host;
    std::array<Byte, 16> tag{};

  public:
    Cast(const Config& cfg, Socket s, View offer)
        : control(std::move(s)), group(udp(control.stop)), dst(address(cfg.group, cfg.port)),
          host(cfg.host) {
        require((ntohl(dst.sin_addr.s_addr) >> 24) == 239,
                "Choose an administratively scoped multicast group");
        sockaddr_in local{};
        Len size = sizeof local;
        require(getsockname(control.fd, reinterpret_cast<sockaddr*>(&local), &size) == 0);
        std::copy_n(offer.data() + 12, tag.size(), tag.data());
        if (!host) {
            int yes = 1;
            require(setsockopt(group.fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&yes),
                               sizeof yes) == 0);
            group.bind_to(address("0.0.0.0", cfg.port));
            ip_mreq m{dst.sin_addr, local.sin_addr};
            require(setsockopt(group.fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<char*>(&m),
                               sizeof m) == 0,
                    "Cannot join multicast topic");
        } else {
            int ttl = 1;
            require(setsockopt(group.fd, IPPROTO_IP, IP_MULTICAST_IF,
                               reinterpret_cast<char*>(&local.sin_addr), sizeof local.sin_addr) == 0);
            require(setsockopt(group.fd, IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<char*>(&ttl),
                               sizeof ttl) == 0);
        }
    }

    void send(View frame) override {
        if (!host) {
            control.frame(frame);
            return;
        }
        require(frame.size() < 1180, "Topic payload too large");
        Bytes packet(tag.begin(), tag.end());
        packet.insert(packet.end(), frame.begin(), frame.end());
        group.datagram(dst, packet);
    }

    std::optional<Bytes> poll(std::chrono::milliseconds timeout) override {
        if (host) {
            if (control.ready(false, Clock::now() + timeout)) {
                return control.receive();
            }
            return {};
        }
        require(!control.ready(false, Clock::now()), "Publisher disconnected");
        auto end = Clock::now() + timeout;
        do {
            Byte buf[1200];
            sockaddr_in source{};
            int n = group.packet(source, buf, end);
            if (n < 0) {
                break;
            }
            if (n > 16 && std::equal(tag.begin(), tag.end(), buf)) {
                return Bytes(buf + 16, buf + n);
            }
        } while (Clock::now() < end);
        return {};
    }
};
} // namespace

std::unique_ptr<Link> cast(const Config& cfg, Socket s, View offer) {
    return std::make_unique<Cast>(cfg, std::move(s), offer);
}
} // namespace asc::net

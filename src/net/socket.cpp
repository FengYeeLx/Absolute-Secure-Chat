#include "net/socket.hpp"
#ifdef _WIN32
#include <ws2bth.h>
#include <charconv>
#endif
namespace asc::net {
void start() {
#ifdef _WIN32
    static const bool ok = [] {
        WSADATA w;
        return WSAStartup(MAKEWORD(2, 2), &w) == 0;
    }();
    require(ok, "Winsock not available");
#endif
}

void check(std::stop_token stop, Time deadline) {
    require(!stop.stop_requested(), "Session ended");
    require(Clock::now() < deadline, "Connection timed out");
}

bool transient() {
#ifdef _WIN32
    auto e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINTR || e == WSAEINPROGRESS;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS;
#endif
}

sockaddr_in address(const std::string& ip, uint16_t port) {
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    require(port && inet_pton(AF_INET, ip.c_str(), &sa.sin_addr) == 1, "Invalid IPv4 endpoint");
    return sa;
}

Socket::Socket(Native handle, std::stop_token token) : fd(handle), stop(token) {
    require(fd != invalid, "Socket unavailable");
#ifdef _WIN32
    u_long nonblock = 1;
    if (ioctlsocket(fd, FIONBIO, &nonblock) != 0) {
        closesocket(fd);
        require(false, "Socket mode failed");
    }
#else
    if (fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) < 0) {
        close(fd);
        require(false, "Socket mode failed");
    }
#ifdef SO_NOSIGPIPE
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
#endif
}

Socket::~Socket() {
    if (fd == invalid) {
        return;
    }
#ifdef _WIN32
    closesocket(fd);
#else
    close(fd);
#endif
}

void Socket::bind_to(const sockaddr_in& sa) {
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&sa), sizeof sa) != 0) {
#ifdef _WIN32
        int error = WSAGetLastError();
#else
        int error = errno;
#endif
        throw std::runtime_error("Cannot bind port " + std::to_string(ntohs(sa.sin_port)) + " (OS " +
                                 std::to_string(error) + ")");
    }
}

bool Socket::ready(bool writing, Time end) const {
    do {
        require(!stop.stop_requested(), "Session ended");
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now());
        int ms = int(std::clamp(duration, 0ms, 40ms).count());
#ifdef _WIN32
        fd_set a, b;
        FD_ZERO(&a);
        FD_ZERO(&b);
        FD_SET(fd, &a);
        FD_SET(fd, &b);
        timeval t{0, ms * 1000};
        int n = select(0, writing ? nullptr : &a, writing ? &a : nullptr, &b, &t);
#else
        pollfd p{fd, short(writing ? POLLOUT : POLLIN), 0};
        int n = ::poll(&p, 1, ms);
#endif
        if (n > 0) {
            return true;
        }
        require(n >= 0 || transient(), "Socket wait failed");
    } while (Clock::now() < end);
    return false;
}

void Socket::dial(const sockaddr* destination, Len len) {
    if (::connect(fd, destination, len) == 0) {
        return;
    }
    require(transient() && ready(true, Clock::now() + 6s), "Connection failed");
    int status = 1;
    Len size = sizeof status;
    require(getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&status), &size) == 0 &&
                status == 0,
            "Peer unavailable");
}

void Socket::write(View data, Time end) const {
    while (!data.empty()) {
        check(stop, end);
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif
        int n = ::send(fd, reinterpret_cast<const char*>(data.data()), int(data.size()), flags);
        if (n > 0) {
            data = data.subspan(n);
        } else {
            require(n < 0 && transient() && ready(true, end), "Send failed");
        }
    }
}

void Socket::read(Mutable data, Time end) const {
    while (!data.empty()) {
        check(stop, end);
        int n = ::recv(fd, reinterpret_cast<char*>(data.data()), int(data.size()), 0);
        if (n > 0) {
            data = data.subspan(n);
        } else {
            require(n < 0 && transient() && ready(false, end), "Peer closed or stalled");
        }
    }
}

void Socket::frame(View data) const {
    require(data.size() <= max_frame);
    Byte sz[4];
    put(sz, uint32_t(data.size()));
    auto end = Clock::now() + 5s;
    write(sz, end);
    write(data, end);
}

Bytes Socket::receive() const {
    Byte sz[4];
    auto end = Clock::now() + 5s;
    read(sz, end);
    require(get(sz) <= max_frame, "Frame too large");
    Bytes packet(get(sz));
    read(packet, end);
    return packet;
}

void Socket::datagram(const sockaddr_in& dst, View data) const {
    require(!stop.stop_requested());
    require(sendto(fd, reinterpret_cast<const char*>(data.data()), int(data.size()), 0,
                   reinterpret_cast<const sockaddr*>(&dst), sizeof dst) == int(data.size()),
            "UDP send failed");
}

int Socket::packet(sockaddr_in& peer, Mutable buffer, Time end) const {
    while (ready(false, end)) {
        Len n = sizeof peer;
        int r = recvfrom(fd, reinterpret_cast<char*>(buffer.data()), int(buffer.size()), 0,
                         reinterpret_cast<sockaddr*>(&peer), &n);
        if (r >= 0) {
            return r;
        }
        require(transient(), "UDP receive failed");
        if (Clock::now() >= end) {
            break;
        }
    }
    return -1;
}

Socket udp(std::stop_token t) {
    return {socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP), t};
}

static Socket stream(const Config& cfg, std::stop_token t, bool listen) {
#ifdef _WIN32
    if (cfg.mode == Mode::bluetooth) {
        SOCKADDR_BTH bt{};
        bt.addressFamily = AF_BTH;
        bt.port = cfg.port;
        require(bt.port > 0 && bt.port <= 30, "Use Bluetooth channel 1-30");
        if (!listen) {
            uint64_t addr = 0;
            auto first = cfg.address.data(), last = first + cfg.address.size();
            auto r = std::from_chars(first, last, addr, 16);
            require(last - first == 12 && r.ec == std::errc{} && r.ptr == last && addr,
                    "Expected 12 hex digits");
            bt.btAddr = addr;
        }
        Socket s(socket(AF_BTH, SOCK_STREAM, BTHPROTO_RFCOMM), t);
        ULONG yes = 1;
        for (auto option : {unsigned(SO_BTH_AUTHENTICATE), unsigned(SO_BTH_ENCRYPT)}) {
            require(setsockopt(s.fd, SOL_RFCOMM, int(option), reinterpret_cast<const char*>(&yes),
                               sizeof yes) == 0,
                    "Bluetooth link security unavailable");
        }
        auto p = reinterpret_cast<const sockaddr*>(&bt);
        if (listen) {
            require(::bind(s.fd, p, sizeof bt) == 0, "Bluetooth bind failed");
        } else {
            s.dial(p, sizeof bt);
        }
        return s;
    }
#else
    require(cfg.mode != Mode::bluetooth, "RFCOMM adapter unavailable");
#endif
    Socket s(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP), t);
    auto sa = address(cfg.address, cfg.port);
    if (listen) {
        s.bind_to(sa);
    } else {
        s.dial(reinterpret_cast<const sockaddr*>(&sa), sizeof sa);
    }
    return s;
}

Socket tcp(const Config& c, std::stop_token t) {
    return stream(c, t, false);
}

Socket listener(const Config& c, std::stop_token t) {
    auto s = stream(c, t, true);
    require(listen(s.fd, 4) == 0, "Cannot listen");
    return s;
}

Socket accept_one(const Socket& s, Time until) {
    require(s.ready(false, until), "No peer connected");
    return {accept(s.fd, nullptr, nullptr), s.stop};
}

struct Stream final : Link {
    Socket s;

    explicit Stream(Socket value) : s(std::move(value)) {}

    void send(View data) override { s.frame(data); }

    std::optional<Bytes> poll(std::chrono::milliseconds timeout) override {
        if (s.ready(false, Clock::now() + timeout)) {
            return s.receive();
        }
        return {};
    }
};

Bytes Link::wait(Time end) {
    while (Clock::now() < end) {
        if (auto r = poll(50ms)) {
            return std::move(*r);
        }
    }
    throw std::runtime_error("Pairing timed out");
}

std::vector<Peer> connect(const Config& cfg, std::stop_token token, Secret pad) {
    start();
    unsigned count = (cfg.mode == Mode::broadcast && cfg.host) ? cfg.peers : 1;
    require(count >= 1 && count <= 8 && (count == 1 || !pad.size()), "A pad is exclusive to one peer");
    std::optional<Socket> acceptor;
    if (cfg.host &&
        (cfg.mode == Mode::direct || cfg.mode == Mode::bluetooth || cfg.mode == Mode::broadcast)) {
        acceptor.emplace(listener(cfg, token));
    }
    std::vector<Peer> result;
    auto end = Clock::now() + 90s;
    for (unsigned i = 0; i < count; ++i) {
        std::unique_ptr<Link> path;
        if (cfg.mode == Mode::queue) {
            path = mailbox(cfg, token);
        } else if (cfg.mode == Mode::punch) {
            path = punch(cfg, token);
        } else {
            path = std::make_unique<Stream>(acceptor ? accept_one(*acceptor, end) : tcp(cfg, token));
        }
        if (cfg.host) {
            Handshake h(std::move(pad), cfg.suite);
            path->send(h.offer());
            Channel ch = h.finish(path->wait(end));
            if (cfg.mode == Mode::broadcast) {
                path = cast(cfg, std::move(static_cast<Stream&>(*path).s), h.offer());
            }
            result.push_back({std::move(path), std::move(ch)});
        } else {
            auto offer = path->wait(end);
            auto answer = Handshake::answer(offer, std::move(pad), cfg.suite);
            if (cfg.mode == Mode::broadcast) {
                // Join the UDP group before telling the publisher we can receive.
                path = cast(cfg, std::move(static_cast<Stream&>(*path).s), offer);
            }
            path->send(answer.wire);
            result.push_back({std::move(path), std::move(answer.channel)});
        }
    }
    return result;
}

void serve(const Config& cfg, std::stop_token t) {
    start();
    if (cfg.mode == Mode::queue) {
        serve_queue(cfg, t);
    } else if (cfg.mode == Mode::punch) {
        serve_punch(cfg, t);
    } else {
        require(false, "Unknown service");
    }
}
} // namespace asc::net

#pragma once
#include "net/link.hpp"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netinet/in.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#endif
#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

namespace asc::net {
#ifdef _WIN32
using Native = SOCKET;
using Len = int;
constexpr Native invalid = INVALID_SOCKET;
#else
using Native = int;
using Len = socklen_t;
constexpr Native invalid = -1;
#endif
inline void put(Byte* p, uint32_t n) {
    n = htonl(n);
    std::memcpy(p, &n, 4);
}

inline uint32_t get(const Byte* p) {
    uint32_t n;
    std::memcpy(&n, p, 4);
    return ntohl(n);
}

sockaddr_in address(const std::string&, uint16_t port);
void check(std::stop_token, Time deadline);
bool transient();

struct Socket {
    Native fd = invalid;
    std::stop_token stop;
    Socket() = default;
    Socket(Native fd, std::stop_token token);
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& o) noexcept : fd(std::exchange(o.fd, invalid)), stop(std::move(o.stop)) {}

    ~Socket();
    void bind_to(const sockaddr_in&);
    void dial(const sockaddr* destination, Len len);
    bool ready(bool writing, Time end) const;
    void write(View data, Time end) const;
    void read(Mutable data, Time end) const;
    void frame(View data) const;
    Bytes receive() const;
    void datagram(const sockaddr_in& target, View data) const;
    int packet(sockaddr_in& source, Mutable buffer, Time end) const;
};

Socket udp(std::stop_token);
Socket tcp(const Config&, std::stop_token);
Socket listener(const Config&, std::stop_token);
Socket accept_one(const Socket&, Time);
std::unique_ptr<Link> mailbox(const Config&, std::stop_token);
std::unique_ptr<Link> punch(const Config&, std::stop_token);
std::unique_ptr<Link> cast(const Config&, Socket, View offer);
void serve_queue(const Config&, std::stop_token);
void serve_punch(const Config&, std::stop_token);
} // namespace asc::net

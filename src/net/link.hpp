#pragma once
#include "core/crypto.hpp"
#include <chrono>
#include <optional>
#include <stop_token>

namespace asc::net {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using namespace std::chrono_literals;
enum class Mode { direct, relay, queue, punch, broadcast, bluetooth };

struct Config {
    Mode mode = Mode::direct;
    bool host = true;
    std::string address = "127.0.0.1";
    uint16_t port = 46921;
    std::string room;
    std::string group = "239.75.23.17";
    unsigned peers = 1;
    Suite suite = standard;
};

struct Link {
    virtual ~Link() = default;
    virtual void send(View packet) = 0;
    virtual std::optional<Bytes> poll(std::chrono::milliseconds timeout) = 0;
    Bytes wait(Time deadline);
};

struct Peer {
    std::unique_ptr<Link> link;
    Channel channel;
};

void start();
std::vector<Peer> connect(const Config&, std::stop_token stop, Secret pad = {});
void serve(const Config&, std::stop_token stop);
} // namespace asc::net

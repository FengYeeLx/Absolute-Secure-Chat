#include "net/socket.hpp"
#include "net/live.hpp"
#include <future>
#include <iostream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

using namespace asc;
using namespace asc::net;

namespace {
uint16_t free_port(bool datagram = false) {
    Socket s(socket(AF_INET, datagram ? SOCK_DGRAM : SOCK_STREAM, 0), {});
    auto a = address("127.0.0.1", 1);
    a.sin_port = 0;
    s.bind_to(a);
    Len n = sizeof a;
    require(getsockname(s.fd, reinterpret_cast<sockaddr*>(&a), &n) == 0);
    return ntohs(a.sin_port);
}

uint16_t test_port(Mode mode) {
    if (mode != Mode::broadcast) {
        return free_port(mode == Mode::punch);
    }
    // A free TCP port can be excluded or occupied for UDP on the same machine.
    for (int attempt = 0; attempt < 32; ++attempt) {
        const auto port = free_port();
        auto udp_probe = udp({});
        auto local = address("0.0.0.0", port);
        if (::bind(udp_probe.fd, reinterpret_cast<sockaddr*>(&local), sizeof local) == 0) {
            return port;
        }
    }
    throw std::runtime_error("No shared TCP/UDP test port available");
}
#ifdef _WIN32
struct TestRelay {
    PROCESS_INFORMATION proc{};
    uint16_t port = free_port();

    explicit TestRelay(uint16_t upstream = 0) {
        STARTUPINFOW start{};
        start.cb = sizeof start;
        std::wstring args = L"asc-relay.exe 127.0.0.1 " + std::to_wstring(port);
        if (upstream) {
            args += L" 127.0.0.1 " + std::to_wstring(upstream);
        }
        wchar_t path[MAX_PATH];
        auto len = GetModuleFileNameW(nullptr, path, MAX_PATH);
        require(len && len < MAX_PATH);
        std::wstring file = path;
        file.resize(file.find_last_of(L"\\") + 1);
        file += L"asc-relay.exe";
        require(CreateProcessW(file.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                               nullptr, nullptr, &start, &proc) != 0,
                "Cannot start relay");
        CloseHandle(proc.hThread);
        std::this_thread::sleep_for(350ms);
    }

    void measure() {
        require(WaitForSingleObject(proc.hProcess, 0) == WAIT_TIMEOUT, "Relay startup failed");
        PROCESS_MEMORY_COUNTERS_EX m{};
        require(GetProcessMemoryInfo(proc.hProcess, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),
                                     sizeof m));
        std::cout << "Idle working set " << m.WorkingSetSize << " B, private commit " << m.PrivateUsage
                  << " B\n";
    }

    ~TestRelay() {
        TerminateProcess(proc.hProcess, 0);
        WaitForSingleObject(proc.hProcess, 1000);
        CloseHandle(proc.hProcess);
    }
};
#endif
void roundtrip(Mode mode, uint16_t host_port = 0, uint16_t join_port = 0) {
    Config c;
    c.mode = mode;
    c.port = host_port ? host_port : test_port(mode);
    c.room = "ephemeral-test-123456";
    c.peers = mode == Mode::broadcast ? 2 : 1;
    std::jthread service;
    if (mode == Mode::punch || mode == Mode::queue) {
        service = std::jthread([c](std::stop_token t) {
            try {
                serve(c, t);
            } catch (...) {
                if (!t.stop_requested()) {
                    throw;
                }
            }
        });
        std::this_thread::sleep_for(80ms);
    }
    std::stop_source src;
    auto stop = src.get_token();
    auto left = std::async(std::launch::async, [c, stop] { return net::connect(c, stop); });
    std::this_thread::sleep_for(90ms);
    try {
        c.host = false;
        if (join_port) {
            c.port = join_port;
        }
        std::vector<Peer> receivers;
        for (unsigned i = 0; i < c.peers; ++i) {
            auto peers = net::connect(c, stop);
            receivers.push_back(std::move(peers.front()));
        }
        auto host = left.get();
        require(host.size() == c.peers);
        Bytes body{'a', 'b', 'd'};
        for (unsigned i = 0; i < c.peers; ++i) {
            auto& a = host[i];
            auto& b = receivers[i];
            require(a.channel.fingerprint() == b.channel.fingerprint());
            a.channel.confirm();
            b.channel.confirm();
        }
        for (int turn = 0; turn < 2; ++turn) {
            for (unsigned i = 0; i < c.peers; ++i) {
                auto& a = host[i];
                auto& b = receivers[i];
                auto send = std::async(std::launch::async,
                                       [&] { a.link->send(a.channel.seal(Kind::text, body)); });
                auto f = b.link->wait(Clock::now() + 4s);
                send.get();
                require(std::ranges::equal(b.channel.open(f).payload.view(), body));
                auto back = std::async(std::launch::async,
                                       [&] { b.link->send(b.channel.seal(Kind::ready, {})); });
                auto r = a.link->wait(Clock::now() + 4s);
                back.get();
                require(a.channel.open(r).kind == Kind::ready);
            }
        }
    } catch (...) {
        src.request_stop();
        throw;
    }
}

void live(Mode mode) {
    Config cfg;
    cfg.port = test_port(mode);
    cfg.mode = mode;
    Live host(cfg);
    std::this_thread::sleep_for(100ms);
    cfg.host = false;
    Live peer(cfg);
    auto until = Clock::now() + 6s;
    auto wait = [&](auto condition) {
        while (!condition()) {
            check({}, until);
            std::string errors;
            try {
                host.update();
            } catch (const std::exception& e) {
                errors = std::string("Host: ") + e.what();
            }
            try {
                peer.update();
            } catch (const std::exception& e) {
                errors += std::string(" Peer: ") + e.what();
            }
            if (!errors.empty()) {
                throw std::runtime_error(errors + " port " + std::to_string(cfg.port));
            }
            std::this_thread::sleep_for(10ms);
        }
    };
    wait([&] { return host.size() && peer.size(); });
    require(!host.can_send() && host.fingerprint() == peer.fingerprint());
    peer.confirm();
    std::this_thread::sleep_for(70ms);
    host.update();
    host.confirm();
    wait([&] { return host.active() && peer.active(); });
    Bytes content{'a', 'b', 'd'};
    host.send_text(content);
    wait([&] { return peer.pending(); });
    require(std::ranges::equal(peer.reveal().payload.view(), content) && !peer.pending());
    host.send_text(Bytes{'X'});
    wait([&] { return peer.pending(); });
    host.send_text(Bytes{'Y'});
    std::this_thread::sleep_for(180ms);
    peer.update();
    require(std::ranges::equal(peer.reveal().payload.view(), Bytes{'Y'}) && !peer.pending());
    require(peer.can_send() == (mode != Mode::broadcast));
}
} // namespace

int main(int argc, char** argv) try {
    start();
    init_crypto();
    std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "direct") {
        roundtrip(Mode::direct);
        live(Mode::direct);
    } else if (mode == "punch") {
        roundtrip(Mode::punch);
    } else if (mode == "queue") {
        roundtrip(Mode::queue);
    } else if (mode == "broadcast") {
        roundtrip(Mode::broadcast);
        live(Mode::broadcast);
    }
#ifdef _WIN32
    else if (mode == "relay" && argc == 2) {
        TestRelay relay;
        relay.measure();
        roundtrip(Mode::relay, relay.port, relay.port);
        TestRelay upstream(relay.port);
        roundtrip(Mode::relay, upstream.port, relay.port);
    }
#endif
    else if (mode == "relay" && argc == 4)
        roundtrip(Mode::relay, uint16_t(std::stoi(argv[2])), uint16_t(std::stoi(argv[3])));
    else {
        return 2;
    }
    std::cout << mode << " round trip passed\n";
} catch (const std::exception& ex) {

    std::cerr << ex.what() << '\n';
    return 1;
}

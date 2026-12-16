#include "net/link.hpp"
#include <charconv>
#include <cstdio>

int main(int argc, char** argv) try {
    using namespace asc;
    net::Config c;
    require(argc == 4);
    std::string mode = argv[1];
    require(mode == "queue" || mode == "punch");
    c.mode = mode == "queue" ? net::Mode::queue : net::Mode::punch;
    c.address = argv[2];
    std::string port = argv[3];
    auto r = std::from_chars(port.data(), port.data() + port.size(), c.port);
    require(r.ec == std::errc{} && r.ptr == port.data() + port.size() && c.port);
    net::serve(c, {});
    return 0;
} catch (...) {

    std::fputs("Usage: asc-service queue|punch BIND_IPV4 PORT (check binding)\n", stderr);
    return 1;
}

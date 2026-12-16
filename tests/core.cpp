#include "core/input.hpp"
#include "core/photo.hpp"
#include <algorithm>
#include <iostream>
using namespace asc;

template <typename F> void rejects(F f) {
    try {
        f();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::logic_error("Expected rejection");
}

Secret duplicate(View data) {
    Secret s(data.size());
    std::copy(data.begin(), data.end(), s.data());
    return s;
}

void exchange(bool otp) {
    Secret a, b;
    if (otp) {
        a = Secret(1024);
        randomize(a.edit());
        b = duplicate(a.view());
    }
    Handshake first(std::move(a));
    auto second = Handshake::answer(first.offer(), std::move(b));
    auto host = first.finish(second.wire);
    auto& peer = second.channel;
    rejects([&] { first.finish(second.wire); });
    require(host.fingerprint() == peer.fingerprint() && host.fingerprint().size() == 64);
    const Bytes input{'a', 'b', 'd'};
    rejects([&] { host.seal(Kind::text, input); });
    host.confirm();
    auto wire = host.seal(Kind::text, input);
    rejects([&] { peer.open(wire); });
    peer.confirm();
    auto broken = wire;
    broken[2] ^= 1;
    rejects([&] { peer.open(broken); });
    rejects([&] { peer.open(View(wire).first(2)); });
    rejects([&] { host.open(wire); });
    auto message = peer.open(wire);
    require(message.kind == Kind::text && std::ranges::equal(message.payload.view(), input));
    rejects([&] { peer.open(wire); });
    Exposure exposure;
    exposure.reveal(std::move(message), 100);
    require(exposure.visible(101) && exposure.contents(10100).empty());
    auto back = peer.seal(Kind::text, input);
    require(wire != back);
    exposure.reveal(host.open(back), 10);
    exposure.hide();
    require(exposure.contents(11).empty());
    auto next = host.seal(Kind::text, Bytes(144, 'j'));
    require(wire.size() == next.size() && peer.open(next).payload.size() == 144);
    if (otp) {
        rejects([&] { host.seal(Kind::text, input); });
    } else {
        Secret image(photo_size);
        randomize(image.edit());
        auto encrypted = peer.seal(Kind::photo, image.view());
        require(std::ranges::equal(host.open(encrypted).payload.view(), image.view()));
        rejects([&] { host.open(encrypted); });
        rejects([&] { host.seal(Kind::text, Bytes{0, 1}); });
    }
}

int main() try {
    init_crypto();
    Handshake h;
    auto wire = Bytes(h.offer().begin(), h.offer().end());
    wire.back() ^= 1;
    rejects([&] { Handshake::answer(wire); });
    rejects([&] { Handshake::answer(h.offer(), Secret(1024)); });
    auto answer = Handshake::answer(h.offer());
    Handshake other;
    rejects([&] { other.finish(answer.wire); });
    answer.wire[45] ^= 1;
    rejects([&] { h.finish(answer.wire); });
    exchange(false);
    exchange(true);
    {
        Secret pad(1024);
        randomize(pad.edit());
        auto corrupt = duplicate(pad.view());
        corrupt.data()[4] ^= 1;
        Handshake host(std::move(pad));
        auto guest = Handshake::answer(host.offer(), std::move(corrupt));
        auto tx = host.finish(guest.wire);
        guest.channel.confirm();
        tx.confirm();
        auto packet = tx.seal(Kind::text, Bytes{'A'});
        rejects([&] { guest.channel.open(packet); });
        rejects([&] { guest.channel.seal(Kind::text, Bytes{'B'}); });
    }
    for (bool otp : {false, true}) {
        Secret a, b;
        if (otp) {
            a = Secret(photo_pad_size);
            randomize(a.edit());
            b = duplicate(a.view());
        }
        PhotoRequest request(std::move(a));
        PhotoSender camera(request.offer(), std::move(b));
        rejects([&] { camera.seal(Secret(photo_size)); });
        camera.confirm_request();
        auto photo = Secret(photo_size);
        photo.data()[42] = 87;
        auto packet = camera.seal(std::move(photo));
        require(request.load(std::move(packet)) == camera.fingerprint());
        require(request.reveal().payload.data()[42] == 87);
        rejects([&] { request.reveal(); });
        rejects([&] { camera.seal(Secret(photo_size)); });
    }
    Keyboard keys;
    for (Byte c : Bytes{'a', 'b', 'd'}) {
        auto layout = Bytes(keys.layout().begin(), keys.layout().end());
        auto it = std::ranges::find(layout, c);
        keys.select(it - layout.begin());
        require(!std::ranges::equal(layout, keys.layout()));
    }
    require(keys.encoded_size() >= 11 && keys.encoded_size() <= 27);
    keys.erase();
    require(std::ranges::equal(keys.take().view(), Bytes{'a', 'b'}) && keys.size() == 0);
    keys.shift();
    keys.select(0);
    keys.cancel();
    require(keys.preview().size() == 0);
    std::cout << "Pairing, rejection, one-read, OTP exhaustion, photo and input tests passed\n";
} catch (const std::exception& e) {

    std::cerr << e.what() << '\n';
    return 1;
}

#pragma once
#include "windows/window.hpp"
#include "net/live.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <memory>

namespace asc::win {
namespace {
using net::Mode;
constexpr Box begin{544, 532, 208, 56}, importPhoto{64, 532, 220, 56}, verify{402, 476, 333, 54},
    cancel{80, 476, 294, 54}, exitSession{648, 92, 136, 40}, readNow{48, 550, 303, 55},
    shiftButton{48, 475, 213, 50}, eraseButton{273, 475, 183, 50}, sendButton{468, 475, 300, 50};

constexpr Box keybox(int i) {
    return {48 + (i % 12) * 60, 259 + (i / 12) * 53, 55, 47};
}

constexpr Box option(int i) {
    return {52 + (i % 3) * 240, 166 + (i / 3) * 50, 230, 43};
}

constexpr Box field(int i) {
    constexpr Box fields[] = {{52, 320, 392, 46}, {458, 320, 301, 46}, {52, 409, 707, 46}};
    return fields[i];
}

constexpr Box role(bool host) {
    return {host ? 440 : 604, 96, 155, 44};
}

constexpr Text modes[]{L"直连  /  TCP", L"固定中转",   L"单向队列",
                       L"UDP 打洞",     L"局域网广播", L"蓝牙  /  RFCOMM"};

unsigned number(const std::string& s, unsigned maximum) {
    unsigned n = 0;
    auto result = std::from_chars(s.data(), s.data() + s.size(), n);
    require(result.ptr == s.data() + s.size() && result.ec == std::errc{} && n > 0 && n <= maximum,
            "Invalid port or group size");
    return n;
}

struct Client final : Window {
    net::Config config;
    std::array<std::string, 3> settings{"127.0.0.1", "46921", ""};
    int edit = -1, cursor = -1;
    bool replace = false, otp = false, spent = false;
    Str info;
    Keyboard keyboard;
    Exposure exposed;
    std::string mask;
    uint64_t lastInput = 0, masked = 0, until = 0;
    std::unique_ptr<net::Live> live;
    std::unique_ptr<PhotoRequest> photo;
    std::string code;
    bool received = false, showing = false, dialog = false;
    unsigned lastState = 0;

    bool room() const { return config.mode == Mode::queue || config.mode == Mode::punch; }

    bool cast() const { return config.mode == Mode::broadcast; }

    bool bt() const { return config.mode == Mode::bluetooth; }

    bool extra() const { return room() || (cast() && config.host); }

    void configure(Mode mode) {
        config.mode = mode;
        edit = -1;
        settings[0] = bt() ? "000000000000" : "127.0.0.1";
        settings[1] = bt() ? "7" : "46921";
        settings[2] = cast() ? "2" : "";
        if (room() && config.host) {
            for (int i = 0; i < 24; ++i) {
                settings[2] += "0123456789ABCDEF"[uniform(16)];
            }
        }
    }

    void setup(Canvas& c) {
        c.header(otp ? L"一次一密  /  外部密钥管道" : L"本次会话有效  ·  无历史记录");
        c.label({52, 91, 351, 52}, L"建立私密连接", 27, ink, FW_BOLD);
        for (bool host : {true, false}) {
            c.button(role(host), host ? L"发起" : L"加入", host == config.host);
        }
        for (int i = 0; i < 6; ++i) {
            auto b = option(i);
            bool on = i == int(config.mode);
            c.fill(b, on ? dim : panel, 12);
            c.label(b, modes[i], 17, on ? accent : ink, FW_SEMIBOLD, true);
        }
        for (int i = 0; i < (extra() ? 3 : 2); ++i) {
            auto b = field(i);
            Text title = i == 0   ? (bt() ? L"蓝牙地址   /   仅加入方填写"
                                     : (config.mode == Mode::direct || cast())
                                         ? (config.host ? L"本机监听地址" : L"对方 IPv4 地址")
                                         : L"服务器 IPv4 地址")
                         : i == 1 ? (bt() ? L"通道  1–30" : L"端口")
                         : room() ? L"本次房间号   /   双方相同，每次更换"
                                  : L"接收人数  1–8";
            c.label({b.x, b.y - 35, b.w, 32}, title, 15, muted);
            c.fill(b, edit == i ? dim : raised, 10);
            c.label({b.x + 16, b.y, b.w - 24, b.h}, wide(settings[i]) + (edit == i ? L"_" : L""), 20,
                    edit == i ? accent : ink, FW_NORMAL, false, true);
        }
        if (!extra()) {
            c.label({52, 390, 712, 38},
                    bt()     ? L"请先配对设备。输入 12 位十六进制蓝牙地址。"
                    : cast() ? L"加入发布者的 TCP 端点，密文通过本地组播接收。"
                    : config.mode == Mode::relay
                        ? L"两端连接同一中转，或连接固定路由的两端。"
                        : L"两台设备通信时，发起方填写本机局域网地址，加入方填写同一地址。",
                    16, muted);
            c.label({52, 428, 712, 28}, L"仅连接设置可使用实体键盘。聊天正文通过独立虚拟键盘输入。", 15,
                    muted);
        }
        c.label({52, 470, 724, 38},
                info.empty() ? L"首次使用可在本机启动两个客户端，分别选择发起和加入。" : info, 16,
                info.empty() ? muted : warn);
        c.button(importPhoto, L"接收离线照片");
        c.button(begin, config.host ? L"发起会话" : L"加入会话", true);
    }

    void pairing(Canvas& c) {
        c.header(photo ? L"离线照片  /  单次请求" : L"会话认证  /  端到端加密");
        bool waiting = live && (!live->size() || live->current() == live->size());
        if (waiting) {
            c.label({40, 194, 736, 60}, live->size() ? L"等待对方核对指纹" : L"等待对方连接", 29, ink,
                    FW_BOLD, true);
            c.label({36, 267, 744, 44}, room() ? wide(settings[2]) : L"保持窗口开启。会话不写入磁盘。",
                    19, accent, FW_NORMAL, true);
            c.button({263, 426, 290, 51}, L"取消并清除");
            return;
        }
        Str title;
        if (photo) {
            title = received ? L"核对拍摄端的会话指纹" : L"等待加密照片";
        } else {
            title = L"核对双方会话指纹  " + std::to_wstring(live->current() + 1) + L" / " +
                    std::to_wstring(live->size());
        }
        c.label({40, 116, 736, 47}, title, 28, ink, FW_BOLD, true);
        c.label({40, 168, 736, 36},
                photo && !received ? L"将 .asq 公开请求交给拍摄端，让对方核对以下请求指纹。"
                                   : L"请当面或通过独立可信渠道，逐组比对以下全部字符。",
                17, muted, FW_NORMAL, true);
        c.code(photo ? code : live->fingerprint());
        c.label({40, 391, 736, 39},
                photo && !received ? L"此窗口只保留 5 分钟。退出后原请求永久失效。"
                                   : L"任何字符不同都应立即结束。指纹只对本次连接有效。",
                16, warn, FW_NORMAL, true);
        c.button(cancel, L"结束并清除");
        c.button(verify,
                 photo ? (received ? L"一致，按住查看一次" : L"导入密文  .asc") : L"全部一致，确认",
                 true);
    }

    void chat(Canvas& c) {
        auto t = now();
        c.header(otp ? L"一次一密  ·  单次会话" : L"已核对  ·  ML-KEM + X25519");
        c.label({48, 93, 574, 39},
                live->can_send() ? L"仅此处显示草稿  ·  确认后立即清除" : L"只接收广播", 16, muted);
        c.button(exitSession, L"结束会话");
        c.fill({48, 144, 720, 99}, panel, 14);
        if (focused && keyboard.size()) {
            auto text = keyboard.preview();
            c.plaintext(text.view(), 150);
        } else if (!mask.empty() && t < masked) {
            c.plaintext({reinterpret_cast<const Byte*>(mask.data()), mask.size()}, 150, accent);
        } else {
            c.label({64, 150, 680, 85}, L"没有明文", 18, muted);
        }
        if (live->can_send()) {
            for (int i = 0; i < 48; ++i) {
                auto b = keybox(i);
                Byte ch = keyboard.layout()[i];
                c.fill(b, cursor == i ? accent : raised, 10);
                c.label(b, ch == ' ' ? L"空格" : Str(1, wchar_t(ch)), ch == ' ' ? 15 : 23,
                        cursor == i ? bg : ink, FW_SEMIBOLD, true, ch != ' ');
            }
            c.button(shiftButton, keyboard.shifted() ? L"小写  /  F2" : L"大写与符号  /  F2");
            c.button(eraseButton, L"退格");
            c.button(sendButton, L"确认并加密发送", true, keyboard.size() > 0);
        }
        c.button(readNow, live->pending() ? L"按住查看一次" : L"暂无未读密文", live->pending(),
                 live->pending());
        c.label({368, 538, 418, 36},
                live->pending() ? L"松开即消失，最长 10 秒。" : L"方向键选位，回车输入。Esc 清除。", 16,
                muted);
        c.label({368, 574, 418, 32}, L"未读只保留最新一条，20 秒后清除。", 15, warn);
    }

    void paint(Canvas& c) override {
        if (showing && focused && exposed.visible(now())) {
            c.header(L"松开即清除  /  最长 10 秒");
            auto data = exposed.contents(now());
            if (data.empty()) {
                return;
            }
            if (exposed.kind() == Kind::photo) {
                c.image(data, 88, 101);
            } else {
                c.fill({48, 220, 720, 143}, panel, 18);
                c.plaintext(data, 246);
            }
        } else if (photo || (live && !live->active())) {
            pairing(c);
        } else if (live) {
            chat(c);
        } else {
            setup(c);
        }
    }

    Secret consume_pad(size_t count) {
        if (!otp) {
            return {};
        }
        require(!spent, "Restart with a new one-time pad");
        spent = true;
        return read_pad(count);
    }

    void connect() {
        config.address = settings[0];
        config.port = uint16_t(number(settings[1], bt() ? 30 : 65535));
        config.room = room() ? settings[2] : "";
        config.peers = cast() && config.host ? number(settings[2], 8) : 1;
        require(!room() || config.room.size() >= 16, "Use 16-64 hex digits for the room");
        require(!otp || config.peers == 1, "OTP requires exactly one recipient");
        info.clear();
        edit = -1;
        live = std::make_unique<net::Live>(config, consume_pad(65536));
    }

    void request() {
        dialog = true;
        auto path = choose(hwnd, true, true);
        dialog = false;
        if (!path) {
            return;
        }
        photo = std::make_unique<PhotoRequest>(consume_pad(photo_pad_size));
        code = request_id(photo->offer());
        write_new(*path, photo->offer());
        until = now() + 300000;
    }

    void hold(Message m) {
        keyboard.cancel();
        exposed.reveal(std::move(m), now());
        showing = true;
        SetCapture(hwnd);
        require(GetCapture() == hwnd, "Pointer capture failed");
    }

    void startRead() {
        if (live) {
            hold(live->reveal());
        } else if (received) {
            hold(photo->reveal());
        } else {
            dialog = true;
            auto path = choose(hwnd, false, false);
            dialog = false;
            if (!path || !photo) {
                return;
            }
            require(now() < until, "Photo request expired");
            code = photo->load(read_packet(*path, sealed_photo_size));
            received = true;
            until = now() + 90000;
        }
    }

    void release() override {
        exposed.hide();
        if (showing && photo) {
            photo.reset();
            received = false;
            code.clear();
            info = L"本次照片已清除。";
        }
        showing = false;
    }

    void interrupt(bool end) override {
        keyboard.cancel();
        cursor = -1;
        mask.clear();
        release();
        if (GetCapture() == hwnd) {
            ReleaseCapture();
        }
        if (end) {
            photo.reset();
            received = false;
            code.clear();
            live.reset();
            lastState = 0;
            if (room()) {
                configure(config.mode);
            }
        }
    }

    void failed(Text reason) override {
        dialog = false;
        interrupt(true);
        info = Str(reason);
    }

    void send() {
        if (!keyboard.size() || !live || !live->can_send()) {
            return;
        }
        auto draft = keyboard.take();
        live->send_text(draft.view());
        auto n = draft.size();
        draft.reset();
        mask = placeholders(n);
        masked = now() + 2500;
        cursor = -1;
        redraw(true);
    }

    void click(int x, int y) override {
        if (dialog || showing) {
            return;
        }
        if (photo || (live && !live->active())) {
            if (live && (!live->size() || live->current() == live->size())) {
                if (Box{263, 426, 290, 51}.hit(x, y)) {
                    interrupt(true);
                }
            } else if (cancel.hit(x, y)) {
                interrupt(true);
            } else if (verify.hit(x, y)) {
                if (photo) {
                    startRead();
                } else {
                    live->confirm();
                }
            }
            return;
        }
        if (live) {
            if (exitSession.hit(x, y)) {
                interrupt(true);
                return;
            }
            if (readNow.hit(x, y) && live->pending()) {
                startRead();
                return;
            }
            if (!live->can_send()) {
                return;
            }
            for (int i = 0; i < 48; ++i) {
                if (keybox(i).hit(x, y)) {
                    keyboard.select(i);
                    cursor = -1;
                    lastInput = now();
                    mask.clear();
                    return;
                }
            }
            if (shiftButton.hit(x, y)) {
                keyboard.shift();
            }
            if (eraseButton.hit(x, y)) {
                keyboard.erase();
            }
            if (sendButton.hit(x, y)) {
                send();
            }
            return;
        }
        for (bool host : {false, true}) {
            if (role(host).hit(x, y)) {
                config.host = host;
                if (room()) {
                    configure(config.mode);
                }
            }
        }
        for (int i = 0; i < 6; ++i) {
            if (option(i).hit(x, y)) {
                configure(Mode(i));
            }
        }
        for (int i = 0; i < (extra() ? 3 : 2); ++i) {
            if (field(i).hit(x, y)) {
                edit = i;
                replace = true;
            }
        }
        if (begin.hit(x, y)) {
            connect();
        }
        if (importPhoto.hit(x, y)) {
            request();
        }
    }

    void key(unsigned k) override {
        if (dialog) {
            return;
        }
        if (showing) {
            interrupt(false);
            return;
        }
        if (k == VK_ESCAPE) {
            if (keyboard.size() || showing) {
                interrupt(false);
            } else {
                interrupt(true);
            }
            return;
        }
        if (photo) {
            return;
        }
        if (live) {
            if (!live->can_send()) {
                return;
            }
            if (k == VK_F2) {
                keyboard.shift();
            }
            if (k == VK_BACK) {
                keyboard.erase();
            }
            if (k == VK_RETURN && GetKeyState(VK_CONTROL) < 0) {
                send();
            } else if (k == VK_RETURN && cursor >= 0) {
                keyboard.select(cursor);
                lastInput = now();
                cursor = -1;
                mask.clear();
            }
            if (k >= VK_LEFT && k <= VK_DOWN) {
                int delta = k == VK_LEFT ? -1 : k == VK_RIGHT ? 1 : k == VK_UP ? -12 : 12;
                cursor = cursor < 0 ? 0 : (cursor + delta + 48) % 48;
            }
            return;
        }
        if (k == VK_TAB) {
            edit = (edit + 1) % (extra() ? 3 : 2);
            replace = true;
            return;
        }
        if (k == VK_RETURN) {
            connect();
            return;
        }
        if (edit < 0) {
            return;
        }
        auto& field = settings[edit];
        if (k == VK_BACK) {
            if (!field.empty()) {
                field.pop_back();
            }
            replace = false;
            return;
        }
        if (k >= VK_NUMPAD0 && k <= VK_NUMPAD9) {
            k = k - VK_NUMPAD0 + '0';
        }
        bool hex = (bt() && edit == 0) || (edit == 2 && room());
        bool dot = (k == VK_OEM_PERIOD || k == VK_DECIMAL) && !edit && !bt();
        if (dot || (k >= '0' && k <= '9') || (hex && k >= 'A' && k <= 'F')) {
            if (replace) {
                field.clear();
                replace = false;
            }
            if (field.size() < (edit == 2 ? 40u : 15u)) {
                field += dot ? '.' : char(k);
            }
        }
    }

    void tick() override {
        auto t = now();
        if (photo && t >= until) {
            failed(L"请求已过期，私钥已清除。");
            redraw(true);
            return;
        }
        if (showing && !exposed.visible(t)) {
            release();
            ReleaseCapture();
            redraw(true);
        }
        if ((keyboard.size() && t - lastInput >= 15000) || (!mask.empty() && t >= masked)) {
            keyboard.cancel();
            mask.clear();
            redraw(true);
        }
        if (live) {
            live->update();
            unsigned state = unsigned(live->size()) + unsigned(live->current()) * 16 +
                             unsigned(live->active()) * 256 + unsigned(live->pending()) * 512;
            if (state != lastState) {
                lastState = state;
                redraw();
            }
        }
    }
};
} // namespace
} // namespace asc::win

#include "windows/window.hpp"
#include "windows/capture.hpp"

namespace asc::win {
namespace {
constexpr Box action{440, 494, 316, 58}, abortShot{60, 494, 322, 58};

struct Camera final : Window {
    bool otp = false, spent = false, dialog = false;
    Str info;
    std::unique_ptr<PhotoSender> sender;
    std::unique_ptr<Capture> sensor;
    Secret frame;
    Bytes sealed;
    std::string code;
    uint64_t until = 0, lastFrame = 0;

    void paint(Canvas& c) override {
        c.header(L"离线相机  /  不写入系统相册");
        if (sensor) {
            if (focused && frame.size()) {
                c.image(frame.view(), 88, 88, 640, 480);
            } else {
                c.label({40, 280, 736, 52}, L"正在等待相机画面…", 21, muted, FW_NORMAL, true);
            }
            c.button({88, 576, 215, 48}, L"取消并清除");
            c.button({315, 576, 413, 48}, L"拍下当前画面并立即加密", true, frame.size() != 0);
            return;
        }
        if (!code.empty()) {
            c.label({44, 115, 728, 54}, sender ? L"先核对收件请求" : L"照片已在本机加密", 28, ink,
                    FW_BOLD, true);
            c.label({44, 174, 728, 29},
                    sender ? L"通过独立渠道与收件人逐组核对请求指纹。"
                           : L"请收件人在打开密文前，独立核对以下会话指纹。",
                    16, muted, FW_NORMAL, true);
            c.code(code);
            c.label({40, 405, 736, 43},
                    sender           ? L"确认后才会启用相机。失焦或 30 秒未拍摄即清除。"
                    : sealed.empty() ? L"已导出。只将加密文件交给收件人。"
                                     : L"文件只包含公钥材料和经过认证的密文。",
                    16, muted, FW_NORMAL, true);
            c.button(abortShot, L"结束并清除");
            if (sender || !sealed.empty()) {
                c.button(action, sender ? L"一致，打开相机" : L"导出加密文件  .asc", true);
            }
            return;
        }
        c.label({56, 119, 692, 50}, L"用照片传递手写信息", 30, ink, FW_BOLD);
        c.fill({56, 195, 704, 202}, panel, 20);
        c.label({80, 211, 656, 46}, L"01    请收件人用聊天客户端生成一次性 .asq 请求。", 18);
        c.label({80, 271, 656, 46}, L"02    完全断网后导入请求，核对指纹，再拍摄。", 18);
        c.label({80, 331, 656, 46}, L"03    仅导出加密照片。纸上的笔迹和背景仍可能暴露身份。", 18);
        c.label({60, 417, 704, 46},
                info.empty() ? L"相机不会自动启用。检测到活动网络接口时拒绝拍摄。" : info, 16, warn);
        c.button(action, L"导入公开请求  .asq", true);
    }

    void click(int x, int y) override {
        if (dialog) {
            return;
        }
        if (sensor) {
            if (Box{88, 576, 215, 48}.hit(x, y)) {
                interrupt(true);
                return;
            }
            if (!Box{315, 576, 413, 48}.hit(x, y) || !frame.size()) {
                return;
            }
            require(offline() && now() < until && now() - lastFrame < 600,
                    "Network active or stale frame");
            auto pixels = std::move(frame);
            code = sender->fingerprint();
            sealed = sender->seal(std::move(pixels));
            sender.reset();
            redraw(true);
            sensor.reset();
            until = now() + 120000;
            return;
        }
        if (abortShot.hit(x, y)) {
            interrupt(true);
            return;
        }
        if (!action.hit(x, y)) {
            return;
        }
        if (sender) {
            require(offline() && now() < until, "Offline request expired or network active");
            sender->confirm_request();
            sensor = std::make_unique<Capture>();
            until = now() + 30000;
        } else if (!sealed.empty()) {
            dialog = true;
            auto path = choose(hwnd, true, false);
            dialog = false;
            if (!path || sealed.empty()) {
                return;
            }
            require(offline() && now() < until, "Network active or export expired");
            write_new(*path, sealed);
            wipe(sealed);
            sealed.clear();
        } else if (code.empty()) {
            require(offline(), "Disconnect all active network interfaces first");
            dialog = true;
            auto path = choose(hwnd, false, true);
            dialog = false;
            if (!path) {
                return;
            }
            auto offer = read_packet(*path, offer_size);
            require(!spent && offline(), "New pad or offline device required");
            spent = otp;
            sender = std::make_unique<PhotoSender>(offer, otp ? read_pad(photo_pad_size) : Secret{});
            code = request_id(offer);
            until = now() + 120000;
        }
    }

    void interrupt(bool end) override {
        if (end || sensor) {
            frame.reset();
            sender.reset();
            code.clear();
            wipe(sealed);
            sealed.clear();
            until = 0;
            if (sensor) {
                redraw(true);
            }
            sensor.reset();
        }
    }

    void key(unsigned k) override {
        if (k == VK_ESCAPE) {
            interrupt(true);
        }
    }

    void failed(Text reason) override {
        dialog = false;
        interrupt(true);
        info = Str(reason);
    }

    void tick() override {
        if (until && now() >= until) {
            failed(L"已超时并清除。");
            redraw(true);
            return;
        }
        if (sensor) {
            if (!focused || !offline()) {
                failed(L"拍摄已停止，请保持断网。");
                redraw(true);
                return;
            }
            auto fresh = sensor->next();
            if (fresh.size()) {
                frame = std::move(fresh);
                lastFrame = now();
                redraw();
            } else if (frame.size() && now() - lastFrame >= 600) {
                frame.reset();
                redraw(true);
            }
        }
    }
};
} // namespace
} // namespace asc::win

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) try {
    asc::init_crypto();
    asc::win::Camera camera;
    camera.otp = asc::win::pad_option();
    return camera.run(instance, L"AbsoluteSecureChat  /  Offline Camera");
} catch (const std::exception& ex) {

    MessageBoxW(nullptr, asc::win::wide(ex.what()).c_str(), L"AbsoluteSecureChat", MB_ICONERROR);
    return 1;
}

#include "windows/client.hpp"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) try {
    asc::init_crypto();
    asc::win::Client client;
    client.otp = asc::win::pad_option();
    return client.run(instance, L"AbsoluteSecureChat");
} catch (const std::exception& ex) {

    MessageBoxW(nullptr, asc::win::wide(ex.what()).c_str(), L"AbsoluteSecureChat", MB_ICONERROR);
    return 1;
}

#include "app.hpp"

#include <shellapi.h>
#include <objbase.h>

#include <memory>
#include <string>
#include <vector>

namespace {

namespace fs = hbc::fs;

fs::path DefaultDataDir() {
    if (const char* explicitDir = std::getenv("HBC_DATA_DIR")) {
        if (explicitDir && explicitDir[0]) return fs::absolute(hbc::U8Path(explicitDir));
    }
    if (const char* appData = std::getenv("APPDATA")) {
        if (appData && appData[0]) return hbc::U8Path(appData) / L"HiteBirthCraft";
    }
    return hbc::ExecutableDir() / L"data";
}

void EnableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    using Fn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (fn) fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    else SetProcessDPIAware();
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    EnableDpiAwareness();
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    fs::path dataDir = DefaultDataDir();
    bool debugMode = false;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (arg == L"--debug") debugMode = true;
            else if (arg == L"--data-dir" && i + 1 < argc) dataDir = fs::absolute(fs::path(argv[++i]));
            else if (hbc::StartsWith(hbc::Utf8(arg), "--data-dir="))
                dataDir = fs::absolute(hbc::U8Path(hbc::Utf8(arg).substr(11)));
        }
        LocalFree(argv);
    }
    if (const char* debugEnv = std::getenv("HBC_DEBUG")) {
        if (debugEnv[0] == '1') debugMode = true;
    }
    std::error_code ec;
    fs::create_directories(dataDir, ec);
    if (ec) {
        MessageBoxW(nullptr, L"无法创建启动器数据目录，请检查写入权限。", L"Hite Birth Craft", MB_ICONERROR);
        return 1;
    }
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int exitCode = 1;
    {
        auto app = std::make_shared<hbc::App>(hInstance, dataDir, debugMode);
        exitCode = app->Run();
        // If a background request thread still holds a reference, let process teardown reclaim it.
        (void)app;
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return exitCode;
}

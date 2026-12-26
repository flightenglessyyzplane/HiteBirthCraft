#include "app.hpp"
#include "platform/webview_iids.h"

#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <algorithm>
#include <fstream>

namespace hbc {

namespace {

constexpr UINT WM_APP_POST_WEB = WM_APP + 0x41;
constexpr UINT WM_APP_UI_CALL = WM_APP + 0x42;
constexpr UINT WM_APP_TRAY = WM_APP + 0x50;
constexpr UINT kEmbeddedManifestId = 100;
constexpr UINT kAppIconId = 101;

struct EmbeddedResource {
    const unsigned char* data = nullptr;
    size_t size = 0;
};

EmbeddedResource LoadEmbeddedResource(UINT id) {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!res) return {};
    DWORD size = SizeofResource(module, res);
    HGLOBAL handle = LoadResource(module, res);
    if (!handle) return {};
    void* data = LockResource(handle);
    if (!data) return {};
    return {static_cast<const unsigned char*>(data), static_cast<size_t>(size)};
}

bool WriteBinaryAtomic(const fs::path& path, const unsigned char* data, size_t size) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return false;
    fs::path tmp = path;
    tmp += L".tmp";
    {
        std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
        if (!file) return false;
        file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        file.flush();
        if (!file) return false;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(path, ec);
        ec.clear();
        fs::rename(tmp, path, ec);
    }
    return !ec;
}

template <typename T>
class ComRef {
public:
    ComRef() = default;
    explicit ComRef(T* p) : ptr_(p) {}
    ~ComRef() { Reset(); }
    ComRef(const ComRef&) = delete;
    ComRef& operator=(const ComRef&) = delete;
    T* Get() const { return ptr_; }
    T** Put() { Reset(); return &ptr_; }
    void Reset() {
        if (ptr_) ptr_->Release();
        ptr_ = nullptr;
    }
private:
    T* ptr_ = nullptr;
};

class EnvironmentOptions : public ICoreWebView2EnvironmentOptions {
public:
    std::wstring additionalArgs;
    std::atomic<ULONG> refs{1};

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == hbc_wv::IIDV2_ICoreWebView2EnvironmentOptions) {
            *ppv = static_cast<ICoreWebView2EnvironmentOptions*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (n == 0) delete this;
        return n;
    }
    static LPWSTR CopyString(const std::wstring& s) {
        auto* p = (LPWSTR)CoTaskMemAlloc((s.size() + 1) * sizeof(wchar_t));
        if (p) wcscpy(p, s.c_str());
        return p;
    }
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* value) override {
        if (!value) return E_POINTER;
        *value = CopyString(additionalArgs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR value) override {
        additionalArgs = value ? value : L"";
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* value) override {
        if (!value) return E_POINTER;
        *value = CopyString(L"150.0.0.0");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* value) override {
        if (!value) return E_POINTER;
        *value = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) override { return S_OK; }
};

class EnvCompletedHandler : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
public:
    App* owner;
    std::atomic<ULONG> refs{1};
    explicit EnvCompletedHandler(App* app) : owner(app) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == hbc_wv::IIDV2_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Environment* env) override {
        owner->OnEnvironmentReady(result, env);
        return S_OK;
    }
};

class ControllerCompletedHandler : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
public:
    App* owner;
    std::atomic<ULONG> refs{1};
    explicit ControllerCompletedHandler(App* app) : owner(app) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == hbc_wv::IIDV2_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Controller* controller) override {
        owner->OnControllerReady(result, controller);
        return S_OK;
    }
};

class WebMessageHandler : public ICoreWebView2WebMessageReceivedEventHandler {
public:
    App* owner;
    std::atomic<ULONG> refs{1};
    explicit WebMessageHandler(App* app) : owner(app) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == hbc_wv::IIDV2_ICoreWebView2WebMessageReceivedEventHandler) {
            *ppv = static_cast<ICoreWebView2WebMessageReceivedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* /*sender*/, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        LPWSTR message = nullptr;
        if (args && SUCCEEDED(args->TryGetWebMessageAsString(&message)) && message) {
            std::wstring text(message);
            CoTaskMemFree(message);
            owner->OnWebMessage(text);
        }
        return S_OK;
    }
};

class NewWindowHandler : public ICoreWebView2NewWindowRequestedEventHandler {
public:
    std::atomic<ULONG> refs{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == hbc_wv::IIDV2_ICoreWebView2NewWindowRequestedEventHandler) {
            *ppv = static_cast<ICoreWebView2NewWindowRequestedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* /*sender*/, ICoreWebView2NewWindowRequestedEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR uri = nullptr;
        if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
            std::wstring url(uri);
            CoTaskMemFree(uri);
            if (StartsWith(ToLower(Utf8(url)), "https://") || StartsWith(ToLower(Utf8(url)), "http://")) {
                ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
        args->put_Handled(TRUE);
        return S_OK;
    }
};

std::optional<std::wstring> WindowText(HWND hwnd) {
    int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return std::nullopt;
    std::wstring text(len + 1, L'\0');
    GetWindowTextW(hwnd, text.data(), len + 1);
    text.resize(len);
    return text;
}

} // namespace

App::App(HINSTANCE instance, const fs::path& dataDir, bool debugMode)
    : hInst_(instance), dataDir_(dataDir), debugMode_(debugMode) {
    store_ = std::make_shared<Store>(dataDir_);
    store_->Load();
    servers_ = std::make_shared<ServerManager>(store_->Root());
    auto emit = [this](const std::string& event, const Json& data) { EmitToWeb(event, data); };
    tasks_ = std::make_shared<TaskManager>(emit, 3);
    versions_ = std::make_shared<Versions>(*store_, emit);
    mods_ = std::make_shared<Mods>(store_, emit);
    resources_ = std::make_shared<Resources>(store_, versions_, mods_, emit);
    accounts_ = std::make_shared<Accounts>(store_, emit);
    diagnostics_ = std::make_shared<Diagnostics>(store_, versions_, mods_);
    friends_ = std::make_shared<Friends>(store_);
    modpacks_ = std::make_shared<Modpacks>(store_, versions_, mods_, resources_, emit);
    std::weak_ptr<Accounts> weakAccounts = accounts_;
    std::weak_ptr<Diagnostics> weakDiagnostics = diagnostics_;
    auto prepareAccount = [weakAccounts](const std::string& id) -> Json {
        auto a = weakAccounts.lock();
        if (!a) throw AppError("SHUTTING_DOWN", "应用正在退出");
        return a->PrepareForLaunch(id);
    };
    auto analyzeOnExit = [weakDiagnostics](const std::string& id, int) -> Json {
        auto d = weakDiagnostics.lock();
        if (!d) return Json::array();
        auto r = d->AnalyzeSingleInstance(id);
        return r.value("reports", Json::array());
    };
    launcher_ = std::make_shared<Launcher>(store_, versions_, emit, prepareAccount, analyzeOnExit);
    smtc_ = std::make_shared<Smtc>();
}

App::~App() {
    CloseWebView();
    if (envHandler_) static_cast<IUnknown*>(envHandler_)->Release();
    if (controllerHandler_) static_cast<IUnknown*>(controllerHandler_)->Release();
    if (messageHandler_) static_cast<IUnknown*>(messageHandler_)->Release();
    if (newWindowHandler_) static_cast<IUnknown*>(newWindowHandler_)->Release();
}

void App::CloseWebView() {
    webViewReady_ = false;
    if (webview_) {
        webview_->Release();
        webview_ = nullptr;
    }
    if (controller_) {
        controller_->Close();
        controller_->Release();
        controller_ = nullptr;
    }
}

fs::path App::FindWebDir() const {
    {
        std::error_code ec;
        if (!embeddedWebDir_.empty() && fs::exists(embeddedWebDir_ / L"index.html", ec)) return embeddedWebDir_;
    }
    std::vector<fs::path> candidates = {
        ExecutableDir() / L"web",
        ExecutableDir().parent_path() / L"web",
        fs::current_path() / L"web",
        ResourceDir().parent_path() / L"web",
    };
    std::error_code ec;
    for (const auto& c : candidates)
        if (fs::exists(c / L"index.html", ec)) return c;
    return ExecutableDir() / L"web";
}

void App::PrepareEmbeddedRuntime() {
    embeddedWebDir_.clear();
    embeddedLoaderPath_.clear();
    embeddedReady_ = false;
    EmbeddedResource manifestRes = LoadEmbeddedResource(kEmbeddedManifestId);
    if (!manifestRes.data) return;
    Json manifest;
    try {
        manifest = Json::parse(std::string(reinterpret_cast<const char*>(manifestRes.data), manifestRes.size));
    } catch (...) {
        store_->Log("ERROR", "embed", "内嵌资源清单无效");
        return;
    }
    std::string tag = manifest.value("version", "unknown");
    fs::path runtimeRoot = store_->Root() / L"runtime";
    fs::path webRoot = runtimeRoot / U8Path("assets-" + tag);
    fs::path seedPath = runtimeRoot / L"resources" / L"seed" / L"version_manifest_v2.json";
    int extracted = 0;
    for (const auto& entry : manifest.value("files", Json::array())) {
        if (!entry.is_object()) continue;
        UINT id = entry.value("id", 0);
        std::string rel = entry.value("path", "");
        EmbeddedResource res = LoadEmbeddedResource(id);
        if (!res.data || rel.empty()) {
            store_->Log("ERROR", "embed", "内嵌资源缺失：" + rel);
            return;
        }
        fs::path target;
        if (rel.rfind("loader/", 0) == 0) target = runtimeRoot / U8Path(rel);
        else if (rel.rfind("seed/", 0) == 0) target = seedPath;
        else target = webRoot / U8Path(rel);
        std::error_code ec;
        if (fs::exists(target, ec) && fs::file_size(target, ec) == res.size) continue;
        if (!WriteBinaryAtomic(target, res.data, res.size)) {
            store_->Log("ERROR", "embed", "无法释放内嵌资源：" + Utf8(target.wstring()));
            return;
        }
        ++extracted;
    }
    if (!FileExists(webRoot / L"index.html") || !FileExists(runtimeRoot / L"loader" / L"WebView2Loader.dll") ||
        !FileExists(seedPath)) {
        store_->Log("ERROR", "embed", "内嵌运行时文件释放不完整");
        return;
    }
    embeddedWebDir_ = webRoot;
    embeddedLoaderPath_ = (runtimeRoot / L"loader" / L"WebView2Loader.dll").wstring();
    SetEnvironmentVariableW(L"HBC_RUNTIME_RESOURCE_DIR", (runtimeRoot / L"resources").c_str());
    embeddedReady_ = true;
    store_->Log("INFO", "embed", "内嵌运行时 " + tag + " 就绪（本次释放 " + std::to_string(extracted) + " 个文件）");
}

bool App::CreateMainWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &App::StaticWndProc;
    wc.hInstance = hInst_;
    wc.hIcon = static_cast<HICON>(LoadImageW(hInst_, MAKEINTRESOURCEW(kAppIconId), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInst_, MAKEINTRESOURCEW(kAppIconId), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    if (!wc.hIconSm) wc.hIconSm = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = nullptr;
    wc.lpszClassName = className_.c_str();
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int workW = work.right - work.left;
    int workH = work.bottom - work.top;
    width_ = std::min(1440, std::max(1080, workW - 40));
    height_ = std::min(900, std::max(700, workH - 40));
    int x = work.left + (workW - width_) / 2;
    int y = work.top + (workH - height_) / 2;
    DWORD style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN;
    hwnd_ = CreateWindowExW(WS_EX_APPWINDOW, className_.c_str(), L"Hite Birth Craft", style, x, y, width_, height_,
                            nullptr, nullptr, hInst_, this);
    if (!hwnd_) return false;
    BOOL dark = TRUE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE = 20, DWMWA_WINDOW_CORNER_PREFERENCE = 33.
    DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));
    DWORD corner = 2; // DWMWCP_ROUND (Windows 11; ignored on older Windows 10 builds)
    DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof(corner));
    HRGN region = CreateRoundRectRgn(0, 0, width_ + 1, height_ + 1, 18, 18);
    if (region) SetWindowRgn(hwnd_, region, FALSE);
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    return true;
}

LRESULT CALLBACK App::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    App* app = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        app = static_cast<App*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
        app->hwnd_ = hwnd;
    } else {
        app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (app) return app->WndProc(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT App::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam) return 0;
            break;
        case WM_NCACTIVATE:
            return TRUE;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = 1080;
            mmi->ptMinTrackSize.y = 690;
            HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{sizeof(mi)};
            if (GetMonitorInfoW(monitor, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
                mmi->ptMaxTrackSize.x = mmi->ptMaxSize.x;
                mmi->ptMaxTrackSize.y = mmi->ptMaxSize.y;
            }
            return 0;
        }
        case WM_SIZE:
            ResizeWebView();
            if (wParam != SIZE_MINIMIZED && !IsZoomed(hwnd)) {
                int w = LOWORD(lParam), h = HIWORD(lParam);
                if (w > 0 && h > 0) {
                    HRGN region = CreateRoundRectRgn(0, 0, w + 1, h + 1, 18, 18);
                    if (region) SetWindowRgn(hwnd, region, FALSE);
                }
            } else if (wParam != SIZE_MINIMIZED) {
                SetWindowRgn(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_ACTIVATE:
            if (LOWORD(wParam) != WA_INACTIVE && controller_) {
                controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
            }
            break;
        case WM_APP_POST_WEB: {
            auto* message = reinterpret_cast<std::wstring*>(lParam);
            if (message) {
                if (webview_ && webViewReady_) {
                    webview_->PostWebMessageAsJson(message->c_str());
                } else {
                    std::lock_guard<std::mutex> lock(uiMutex_);
                    pendingUiMessages_.push_back(*message);
                }
                delete message;
            }
            return 0;
        }
        case WM_APP_UI_CALL: {
            // UI-thread-only bridge calls are handled inline before spawning a worker.
            return 0;
        }
        case WM_CLOSE:
            if (!forceQuit_ && store_ && store_->Settings().value("closeToTray", false)) {
                HideTrayIcon();
                ShowWindow(hwnd_, SW_HIDE);
                ShowTrayIcon();
                return 0;
            }
            HideTrayIcon();
            DestroyWindow(hwnd);
            return 0;
        case WM_APP_TRAY:
            if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
                RestoreMainWindow();
            } else if (lParam == WM_RBUTTONUP) {
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, 1001, L"显示主界面");
                AppendMenuW(menu, MF_STRING, 1002, L"退出 Hite Birth Craft");
                POINT pt{};
                GetCursorPos(&pt);
                SetForegroundWindow(hwnd);
                int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(menu);
                if (command == 1001) RestoreMainWindow();
                else if (command == 1002) {
                    forceQuit_ = true;
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                }
                PostMessageW(hwnd, WM_NULL, 0, 0);
            }
            return 0;
        case WM_DESTROY:
            HideTrayIcon();
            PostQuitMessage(0);
            return 0;
        case WM_DPICHANGED:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void App::ResizeWebView() {
    if (!controller_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    controller_->put_Bounds(rc);
}

void App::ShowTrayIcon() {
    if (!hwnd_) return;
    if (!trayAdded_) {
        ZeroMemory(&tray_, sizeof(tray_));
        tray_.cbSize = sizeof(tray_);
        tray_.hWnd = hwnd_;
        tray_.uID = 1;
        tray_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        tray_.uCallbackMessage = WM_APP_TRAY;
        tray_.hIcon = static_cast<HICON>(LoadImageW(hInst_, MAKEINTRESOURCEW(kAppIconId), IMAGE_ICON,
                                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        if (!tray_.hIcon) tray_.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
        wcscpy_s(tray_.szTip, L"Hite Birth Craft · 点击恢复窗口");
    }
    Shell_NotifyIconW(trayAdded_ ? NIM_MODIFY : NIM_ADD, &tray_);
    trayAdded_ = true;
}

void App::HideTrayIcon() {
    if (trayAdded_) {
        Shell_NotifyIconW(NIM_DELETE, &tray_);
        trayAdded_ = false;
    }
}

void App::RestoreMainWindow() {
    if (!hwnd_) return;
    HideTrayIcon();
    ShowWindow(hwnd_, SW_SHOW);
    if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
    if (controller_) controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

void App::InitializeWebView() {
    auto webDir = FindWebDir();
    if (!FileExists(webDir / L"index.html")) {
        MessageBoxW(hwnd_, L"找不到前端资源目录 web\\index.html。\n请从完整发布包运行，或重新执行构建脚本。", L"Hite Birth Craft", MB_ICONERROR);
        return;
    }
    std::wstring loaderPath;
    if (!embeddedLoaderPath_.empty() && FileExists(fs::path(embeddedLoaderPath_))) loaderPath = embeddedLoaderPath_;
    else loaderPath = (ExecutableDir() / L"WebView2Loader.dll").wstring();
    HMODULE loader = LoadLibraryW(loaderPath.c_str());
    if (!loader) loader = LoadLibraryW((ExecutableDir() / L"WebView2Loader.dll").c_str());
    if (!loader) loader = LoadLibraryW(L"WebView2Loader.dll");
    if (!loader) {
        MessageBoxW(hwnd_,
                    L"缺少 WebView2Loader.dll。\n请确认它与启动器位于同一目录，或重新下载完整发布包。",
                    L"Hite Birth Craft", MB_ICONERROR);
        return;
    }
    using EnvFn = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                          ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
    auto createEnv = reinterpret_cast<EnvFn>(GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"));
    if (!createEnv) {
        MessageBoxW(hwnd_, L"WebView2Loader.dll 不完整（缺少 CreateCoreWebView2EnvironmentWithOptions）。", L"Hite Birth Craft", MB_ICONERROR);
        return;
    }
    auto userData = store_->Root() / L"webview";
    EnsureDir(userData);
    auto* options = new EnvironmentOptions();
    if (debugMode_) options->additionalArgs = L"--remote-debugging-port=9333 --disable-features=msWebOOUI,msPdfOOUI";
    if (const char* port = std::getenv("HBC_DEVTOOLS_PORT")) {
        if (port[0]) options->additionalArgs = L"--remote-debugging-port=" + Wide(port);
    }
    auto* handler = new EnvCompletedHandler(this);
    envHandler_ = static_cast<IUnknown*>(static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(handler));
    HRESULT hr = createEnv(nullptr, userData.c_str(), options, handler);
    options->Release();
    if (FAILED(hr)) {
        wchar_t buf[256];
        swprintf(buf, 256, L"无法初始化 WebView2（HRESULT 0x%08lX）。\n请安装 Microsoft Edge WebView2 Runtime 后重试。", (unsigned long)hr);
        MessageBoxW(hwnd_, buf, L"Hite Birth Craft", MB_ICONERROR);
    }
}

void App::OnEnvironmentReady(HRESULT hr, ICoreWebView2Environment* env) {
    if (FAILED(hr) || !env) {
        MessageBoxW(hwnd_, L"WebView2 环境初始化失败。请安装或修复 Microsoft Edge WebView2 Runtime。", L"Hite Birth Craft", MB_ICONERROR);
        PostQuitMessage(1);
        return;
    }
    LPWSTR version = nullptr;
    if (SUCCEEDED(env->get_BrowserVersionString(&version)) && version) {
        webviewVersion_ = version;
        CoTaskMemFree(version);
    }
    auto* handler = new ControllerCompletedHandler(this);
    controllerHandler_ = static_cast<IUnknown*>(static_cast<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*>(handler));
    HRESULT hr2 = env->CreateCoreWebView2Controller(hwnd_, handler);
    if (FAILED(hr2)) {
        MessageBoxW(hwnd_, L"无法创建 WebView2 控制器。", L"Hite Birth Craft", MB_ICONERROR);
        PostQuitMessage(1);
    }
}

void App::OnControllerReady(HRESULT hr, ICoreWebView2Controller* controller) {
    if (FAILED(hr) || !controller) {
        MessageBoxW(hwnd_, L"WebView2 控制器创建失败。", L"Hite Birth Craft", MB_ICONERROR);
        PostQuitMessage(1);
        return;
    }
    controller_ = controller;
    controller_->AddRef();
    if (FAILED(controller_->get_CoreWebView2(&webview_)) || !webview_) {
        MessageBoxW(hwnd_, L"无法取得 WebView2 实例。", L"Hite Birth Craft", MB_ICONERROR);
        PostQuitMessage(1);
        return;
    }
    ICoreWebView2Controller2* controller2 = nullptr;
    if (SUCCEEDED(controller_->QueryInterface(hbc_wv::IIDV2_ICoreWebView2Controller2,
                                               reinterpret_cast<void**>(&controller2))) &&
        controller2) {
        COREWEBVIEW2_COLOR bg{255, 11, 15, 27};
        controller2->put_DefaultBackgroundColor(bg);
        controller2->Release();
    }
    controller_->put_IsVisible(TRUE);
    ResizeWebView();
    controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);

    ICoreWebView2Settings* settings = nullptr;
    if (SUCCEEDED(webview_->get_Settings(&settings)) && settings) {
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_IsWebMessageEnabled(TRUE);
        settings->put_IsZoomControlEnabled(FALSE);
        settings->put_AreDevToolsEnabled(debugMode_ ? TRUE : FALSE);
        ICoreWebView2Settings3* settings3 = nullptr;
        if (SUCCEEDED(settings->QueryInterface(hbc_wv::IIDV2_ICoreWebView2Settings3,
                                                reinterpret_cast<void**>(&settings3))) &&
            settings3) {
            if (!debugMode_) settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
            settings3->Release();
        }
        settings->Release();
    }
    // Local virtual hosts: web assets and user data (backgrounds / music) stay offline-capable.
    ICoreWebView2_3* webview3 = nullptr;
    if (SUCCEEDED(webview_->QueryInterface(hbc_wv::IIDV2_ICoreWebView2_3, reinterpret_cast<void**>(&webview3))) &&
        webview3) {
        auto webDir = FindWebDir();
        webview3->SetVirtualHostNameToFolderMapping(L"app.hbc.local", webDir.c_str(),
                                                    COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        webview3->SetVirtualHostNameToFolderMapping(L"data.hbc.local", store_->Root().c_str(),
                                                    COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        webview3->Release();
    } else {
        MessageBoxW(hwnd_, L"当前 WebView2 Runtime 版本过旧，缺少虚拟主机映射接口（需要 ICoreWebView2_3）。请更新 WebView2 Runtime。", L"Hite Birth Craft", MB_ICONERROR);
        PostQuitMessage(1);
        return;
    }
    auto* handler = new WebMessageHandler(this);
    messageHandler_ = static_cast<IUnknown*>(static_cast<ICoreWebView2WebMessageReceivedEventHandler*>(handler));
    EventRegistrationToken token{};
    webview_->add_WebMessageReceived(handler, &token);
    auto* newWindow = new NewWindowHandler();
    newWindowHandler_ = static_cast<IUnknown*>(newWindow);
    webview_->add_NewWindowRequested(newWindow, &token);
    webViewReady_ = true;
    webview_->Navigate(L"https://app.hbc.local/index.html");
    FlushPendingUiMessages();
    if (store_->Settings().value("smtcEnabled", true)) {
        smtc_->Initialize(hwnd_, [this](const std::string& button) {
            EmitToWeb("smtc.button", Json{{"button", button}});
        }, [this](bool ok, bool enabled) {
            EmitToWeb("smtc.state", Json{{"ok", ok}, {"enabled", enabled}, {"error", smtc_->LastError()}});
        });
    }
}

void App::FlushPendingUiMessages() {
    if (!webview_ || !webViewReady_) return;
    std::deque<std::wstring> pending;
    {
        std::lock_guard<std::mutex> lock(uiMutex_);
        pending.swap(pendingUiMessages_);
    }
    for (const auto& message : pending) webview_->PostWebMessageAsJson(message.c_str());
}

void App::PostToUi(const Json& payload) {
    auto* text = new std::wstring(Wide(payload.dump()));
    if (!hwnd_ || !PostMessageW(hwnd_, WM_APP_POST_WEB, 0, reinterpret_cast<LPARAM>(text))) delete text;
}

void App::EmitToWeb(const std::string& event, const Json& data) {
    PostToUi(Json{{"event", event}, {"data", data}});
}

void App::OnWebMessage(const std::wstring& raw) {
    Json message;
    try {
        message = Json::parse(Utf8(raw));
    } catch (...) {
        return;
    }
    if (!message.is_object() || !message.contains("id") || !message.contains("method")) return;
    Json id = message["id"];
    std::string method = message.value("method", "");
    Json params = message.value("params", Json::object());
    if (!bridgeStarted_) {
        bridgeStarted_ = true;
    }
    // Window operations and SMTC updates must run on the UI thread.
    if (method == "window.control" || method == "media.smtcUpdate") {
        Json response;
        try {
            Json data = HandleUiCall(method, params);
            response = Json{{"id", id}, {"ok", true}, {"data", data}};
        } catch (const std::exception& e) {
            response = Json{{"id", id}, {"ok", false},
                            {"error", Json{{"code", ErrorCode(e)}, {"message", e.what()}}}};
        }
        PostToUi(response);
        return;
    }
    auto self = shared_from_this();
    std::thread([self, id, method, params]() {
        HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Json response;
        try {
            Json data = self->HandleCall(method, params);
            response = Json{{"id", id}, {"ok", true}, {"data", data}};
        } catch (const AppError& e) {
            response = Json{{"id", id}, {"ok", false},
                            {"error", Json{{"code", e.code}, {"message", e.what()}, {"details", e.details}}}};
        } catch (const std::exception& e) {
            response = Json{{"id", id}, {"ok", false},
                            {"error", Json{{"code", "INTERNAL_ERROR"}, {"message", e.what()}}}};
        }
        self->PostToUi(response);
        if (SUCCEEDED(com)) CoUninitialize();
    }).detach();
}

Json App::HandleUiCall(const std::string& method, const Json& params) {
    if (method == "window.control") {
        std::string action = params.value("action", "");
        if (action == "minimize") {
            ShowWindow(hwnd_, SW_MINIMIZE);
            return Json{{"ok", true}};
        }
        if (action == "maximize") {
            if (IsZoomed(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
            else ShowWindow(hwnd_, SW_MAXIMIZE);
            return Json{{"ok", true}, {"maximized", IsZoomed(hwnd_) != 0}};
        }
        if (action == "close") {
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            return Json{{"ok", true}};
        }
        if (action == "drag") {
            ReleaseCapture();
            SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return Json{{"ok", true}};
        }
        throw AppError("INVALID_PARAMS", "未知的窗口操作");
    }
    if (method == "media.smtcUpdate") {
        if (!store_->Settings().value("smtcEnabled", true)) {
            smtc_->Clear();
            return Json{{"ok", true}, {"enabled", false}};
        }
        if (!smtc_->Available()) {
            smtc_->Initialize(hwnd_, [this](const std::string& button) {
                EmitToWeb("smtc.button", Json{{"button", button}});
            }, [this](bool ok, bool enabled) {
                EmitToWeb("smtc.state", Json{{"ok", ok}, {"enabled", enabled}, {"error", smtc_->LastError()}});
            });
        }
        smtc_->Update(params.value("title", ""), params.value("artist", "Hite Birth Craft"),
                      params.value("album", "Hite Birth Craft · 背景音乐"), params.value("status", "stopped"),
                      params.value("duration", 0.0), params.value("position", 0.0));
        return Json{{"ok", true}, {"enabled", smtc_->Available()}};
    }
    throw AppError("UNKNOWN_METHOD", "未知方法：" + method);
}

int App::Run() {
    PrepareEmbeddedRuntime();
    if (!CreateMainWindow()) return 1;
    InitializeWebView();
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    store_->Log("INFO", "app", "启动器退出");
    if (smtc_) smtc_->Shutdown();
    if (tasks_) tasks_->Shutdown();
    if (launcher_) launcher_->Shutdown();
    if (accounts_) accounts_->SetEmitter({});
    CloseWebView();
    return (int)msg.wParam;
}

} // namespace hbc

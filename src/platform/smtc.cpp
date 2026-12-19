#include "smtc.hpp"

#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <wrl/client.h>
#include <windows.foundation.h>
#include <windows.media.h>

#include <chrono>
#include <atomic>

namespace hbc {

// This interop interface is not present in MinGW's windows.media.h. Its UUID is
// documented by Microsoft (ISystemMediaTransportControlsInterop).
MIDL_INTERFACE("ddb0472d-c911-4a1f-86d9-dc3d71a95f5a")
ISystemMediaTransportControlsInteropHbc : public IInspectable {
public:
    virtual HRESULT STDMETHODCALLTYPE GetForWindow(HWND appWindow, REFIID riid, void** mediaTransportControl) = 0;
};

using ABI::Windows::Foundation::ITypedEventHandler;
using ABI::Windows::Foundation::TimeSpan;
using ABI::Windows::Media::IMusicDisplayProperties;
using ABI::Windows::Media::ISystemMediaTransportControls;
using ABI::Windows::Media::ISystemMediaTransportControls2;
using ABI::Windows::Media::ISystemMediaTransportControlsButtonPressedEventArgs;
using ABI::Windows::Media::ISystemMediaTransportControlsDisplayUpdater;
using ABI::Windows::Media::ISystemMediaTransportControlsTimelineProperties;
using ABI::Windows::Media::MediaPlaybackStatus;
using ABI::Windows::Media::MediaPlaybackType;
using ABI::Windows::Media::SystemMediaTransportControls;
using ABI::Windows::Media::SystemMediaTransportControlsButton;
using ABI::Windows::Media::SystemMediaTransportControlsButtonPressedEventArgs;

using ButtonHandlerInterface =
    ITypedEventHandler<SystemMediaTransportControls*, SystemMediaTransportControlsButtonPressedEventArgs*>;

namespace {

template <typename T>
std::wstring HStringToWide(T value) {
    UINT32 len = 0;
    PCWSTR ptr = WindowsGetStringRawBuffer(value, &len);
    return std::wstring(ptr, len);
}

} // namespace

class SmtcButtonHandler : public ButtonHandlerInterface {
public:
    virtual ~SmtcButtonHandler() = default;
    std::function<void(int)> callback;
    std::atomic<ULONG> refs{1};

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ButtonHandlerInterface)) {
            *ppv = static_cast<ButtonHandlerInterface*>(this);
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
    HRESULT STDMETHODCALLTYPE Invoke(ISystemMediaTransportControls* /*sender*/,
                                     ISystemMediaTransportControlsButtonPressedEventArgs* args) override {
        if (!args) return E_POINTER;
        SystemMediaTransportControlsButton button{};
        args->get_Button(&button);
        if (callback) callback((int)button);
        return S_OK;
    }
};

struct Smtc::Impl {
    Microsoft::WRL::ComPtr<ISystemMediaTransportControls> controls;
    Microsoft::WRL::ComPtr<ISystemMediaTransportControls2> controls2;
    Microsoft::WRL::ComPtr<ISystemMediaTransportControlsDisplayUpdater> updater;
    Microsoft::WRL::ComPtr<IMusicDisplayProperties> music;
    Microsoft::WRL::ComPtr<SmtcButtonHandler> handler;
    EventRegistrationToken token{};
    ButtonCallback onButton;
    StateCallback onState;
    HWND hwnd = nullptr;
    bool initialized = false;
    bool hasToken = false;
    std::string lastError;
    std::mutex mutex;

    ~Impl() { Shutdown(); }
    void Shutdown() {
        if (controls && hasToken) {
            controls->remove_ButtonPressed(token);
            hasToken = false;
        }
        if (controls) {
            controls->put_IsEnabled(FALSE);
            controls->put_PlaybackStatus(ABI::Windows::Media::MediaPlaybackStatus_Stopped);
        }
        if (updater) {
            updater->ClearAll();
            updater->Update();
        }
        updater.Reset();
        music.Reset();
        controls2.Reset();
        controls.Reset();
        initialized = false;
    }
};

Smtc::Smtc() : impl_(std::make_unique<Impl>()) {}
Smtc::~Smtc() = default;

bool Smtc::Available() const { return impl_ && impl_->initialized && impl_->controls; }
std::string Smtc::LastError() const { return impl_ ? impl_->lastError : "SMTC 未初始化"; }

bool Smtc::Initialize(HWND hwnd, ButtonCallback onButton, StateCallback onState) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->initialized) {
        impl_->onButton = std::move(onButton);
        impl_->onState = std::move(onState);
        return true;
    }
    impl_->hwnd = hwnd;
    impl_->onButton = std::move(onButton);
    impl_->onState = std::move(onState);
    HSTRING classId = nullptr;
    const wchar_t* name = L"Windows.Media.SystemMediaTransportControls";
    HRESULT hr = WindowsCreateString(name, (UINT32)wcslen(name), &classId);
    if (FAILED(hr)) {
        impl_->lastError = "WindowsCreateString 失败";
        if (impl_->onState) impl_->onState(false, false);
        return false;
    }
    Microsoft::WRL::ComPtr<ISystemMediaTransportControlsInteropHbc> interop;
    const IID interopIid = {0xddb0472d, 0xc911, 0x4a1f, {0x86, 0xd9, 0xdc, 0x3d, 0x71, 0xa9, 0x5f, 0x5a}};
    hr = RoGetActivationFactory(classId, interopIid, reinterpret_cast<void**>(interop.GetAddressOf()));
    WindowsDeleteString(classId);
    if (FAILED(hr) || !interop) {
        impl_->lastError = "无法获取 SMTC 激活工厂";
        if (impl_->onState) impl_->onState(false, false);
        return false;
    }
    hr = interop->GetForWindow(hwnd, __uuidof(ISystemMediaTransportControls),
                               reinterpret_cast<void**>(impl_->controls.GetAddressOf()));
    if (FAILED(hr) || !impl_->controls) {
        impl_->lastError = "无法为窗口创建 SMTC 控制器";
        if (impl_->onState) impl_->onState(false, false);
        return false;
    }
    impl_->controls->put_IsEnabled(TRUE);
    impl_->controls->put_IsPlayEnabled(TRUE);
    impl_->controls->put_IsPauseEnabled(TRUE);
    impl_->controls->put_IsNextEnabled(TRUE);
    impl_->controls->put_IsPreviousEnabled(TRUE);
    impl_->controls->put_IsStopEnabled(TRUE);
    impl_->controls->put_PlaybackStatus(ABI::Windows::Media::MediaPlaybackStatus_Stopped);
    impl_->controls.As(&impl_->controls2);
    if (SUCCEEDED(impl_->controls->get_DisplayUpdater(impl_->updater.GetAddressOf())) && impl_->updater) {
        impl_->updater->put_Type(ABI::Windows::Media::MediaPlaybackType_Music);
        impl_->updater->get_MusicProperties(impl_->music.GetAddressOf());
    }
    impl_->handler.Attach(new SmtcButtonHandler());
    impl_->handler->callback = [this](int button) {
        std::string name;
        if (button == (int)ABI::Windows::Media::SystemMediaTransportControlsButton_Play) name = "play";
        else if (button == (int)ABI::Windows::Media::SystemMediaTransportControlsButton_Pause) name = "pause";
        else if (button == (int)ABI::Windows::Media::SystemMediaTransportControlsButton_Next) name = "next";
        else if (button == (int)ABI::Windows::Media::SystemMediaTransportControlsButton_Previous) name = "previous";
        else if (button == (int)ABI::Windows::Media::SystemMediaTransportControlsButton_Stop) name = "stop";
        ButtonCallback cb;
        {
            std::lock_guard<std::mutex> callbackLock(impl_->mutex);
            cb = impl_->onButton;
        }
        if (cb && !name.empty()) cb(name);
    };
    hr = impl_->controls->add_ButtonPressed(impl_->handler.Get(), &impl_->token);
    impl_->hasToken = SUCCEEDED(hr);
    impl_->initialized = true;
    impl_->lastError.clear();
    if (impl_->onState) impl_->onState(true, true);
    return true;
}

void Smtc::Update(const std::string& title, const std::string& artist, const std::string& album,
                  const std::string& status, double durationSec, double positionSec) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized || !impl_->controls || !impl_->updater) return;
    if (status == "stopped") {
        impl_->controls->put_PlaybackStatus(ABI::Windows::Media::MediaPlaybackStatus_Stopped);
        impl_->updater->ClearAll();
        impl_->updater->Update();
        return;
    }
    HSTRING hTitle = nullptr, hArtist = nullptr, hAlbum = nullptr;
    std::wstring wTitle = Wide(title), wArtist = Wide(artist), wAlbum = Wide(album);
    if (!wTitle.empty()) WindowsCreateString(wTitle.c_str(), (UINT32)wTitle.size(), &hTitle);
    WindowsCreateString(wArtist.c_str(), (UINT32)wArtist.size(), &hArtist);
    WindowsCreateString(wAlbum.c_str(), (UINT32)wAlbum.size(), &hAlbum);
    if (impl_->music) {
        if (title.empty()) impl_->music->put_Title(nullptr);
        else impl_->music->put_Title(hTitle);
        impl_->music->put_Artist(hArtist);
        if (!artist.empty()) impl_->music->put_AlbumArtist(hArtist);
    }
    impl_->updater->put_Type(ABI::Windows::Media::MediaPlaybackType_Music);
    impl_->updater->Update();
    WindowsDeleteString(hTitle);
    WindowsDeleteString(hArtist);
    WindowsDeleteString(hAlbum);
    impl_->controls->put_PlaybackStatus(status == "playing" ? ABI::Windows::Media::MediaPlaybackStatus_Playing
                                                           : ABI::Windows::Media::MediaPlaybackStatus_Paused);
    if (impl_->controls2 && durationSec > 0) {
        HSTRING timelineClass = nullptr;
        const wchar_t* timelineName = L"Windows.Media.SystemMediaTransportControlsTimelineProperties";
        if (SUCCEEDED(WindowsCreateString(timelineName, (UINT32)wcslen(timelineName), &timelineClass))) {
            IInspectable* inspectable = nullptr;
            if (SUCCEEDED(RoActivateInstance(timelineClass, &inspectable)) && inspectable) {
                ISystemMediaTransportControlsTimelineProperties* timeline = nullptr;
                if (SUCCEEDED(inspectable->QueryInterface(__uuidof(ISystemMediaTransportControlsTimelineProperties),
                                                           reinterpret_cast<void**>(&timeline))) &&
                    timeline) {
                    auto ticks = [](double seconds) -> TimeSpan {
                        TimeSpan ts{};
                        ts.Duration = (LONGLONG)(seconds * 10000000.0);
                        return ts;
                    };
                    TimeSpan zero = ticks(0);
                    timeline->put_StartTime(zero);
                    timeline->put_MinSeekTime(zero);
                    timeline->put_EndTime(ticks(durationSec));
                    timeline->put_MaxSeekTime(ticks(durationSec));
                    double clamped = std::max(0.0, std::min(durationSec, positionSec));
                    timeline->put_Position(ticks(clamped));
                    impl_->controls2->UpdateTimelineProperties(timeline);
                    timeline->Release();
                }
                inspectable->Release();
            }
            WindowsDeleteString(timelineClass);
        }
    }
}

void Smtc::Clear() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->controls) return;
    impl_->controls->put_PlaybackStatus(ABI::Windows::Media::MediaPlaybackStatus_Stopped);
    if (impl_->updater) {
        impl_->updater->ClearAll();
        impl_->updater->Update();
    }
}

void Smtc::Shutdown() {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->Shutdown();
}

} // namespace hbc

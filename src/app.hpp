#pragma once

#include "core/accounts.hpp"
#include "core/diagnostics.hpp"
#include "core/errors.hpp"
#include "core/friends.hpp"
#include "core/launcher.hpp"
#include "core/modpacks.hpp"
#include "core/mods.hpp"
#include "core/resources.hpp"
#include "core/servers.hpp"
#include "core/store.hpp"
#include "core/tasks.hpp"
#include "core/util.hpp"
#include "core/versions.hpp"
#include "platform/smtc.hpp"

#include "WebView2.h"
#include <shellapi.h>

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace hbc {

struct Upload;

class App : public std::enable_shared_from_this<App> {
public:
    App(HINSTANCE instance, const fs::path& dataDir, bool debugMode);
    ~App();

    int Run();
    void EmitToWeb(const std::string& event, const Json& data);
    void OnEnvironmentReady(HRESULT hr, ICoreWebView2Environment* env);
    void OnControllerReady(HRESULT hr, ICoreWebView2Controller* controller);
    void OnWebMessage(const std::wstring& raw);

private:
    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    fs::path dataDir_;
    bool debugMode_ = false;
    std::wstring className_ = L"HBCLauncherWindowClass";
    int width_ = 1440;
    int height_ = 900;

    std::shared_ptr<Store> store_;
    std::shared_ptr<ServerManager> servers_;
    std::mutex selectionMutex_;
    std::unordered_map<std::string, std::pair<std::string, std::string>> selectedPrograms_;
    std::shared_ptr<TaskManager> tasks_;
    std::shared_ptr<Versions> versions_;
    std::shared_ptr<Mods> mods_;
    std::shared_ptr<Resources> resources_;
    std::shared_ptr<Accounts> accounts_;
    std::shared_ptr<Diagnostics> diagnostics_;
    std::shared_ptr<Friends> friends_;
    std::shared_ptr<Modpacks> modpacks_;
    std::shared_ptr<Launcher> launcher_;
    std::shared_ptr<Smtc> smtc_;

    ICoreWebView2Controller* controller_ = nullptr;
    ICoreWebView2* webview_ = nullptr;
    void* envHandler_ = nullptr;
    void* controllerHandler_ = nullptr;
    void* messageHandler_ = nullptr;
    void* newWindowHandler_ = nullptr;
    bool webViewReady_ = false;
    bool bridgeStarted_ = false;
    std::wstring webviewVersion_;
    fs::path embeddedWebDir_;
    std::wstring embeddedLoaderPath_;
    bool embeddedReady_ = false;
    bool forceQuit_ = false;
    bool trayAdded_ = false;
    NOTIFYICONDATAW tray_{};
    std::mutex uiMutex_;
    std::deque<std::wstring> pendingUiMessages_;

    std::mutex uploadsMutex_;
    std::unordered_map<std::string, std::shared_ptr<Upload>> uploads_;

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    bool CreateMainWindow();
    void InitializeWebView();
    void PrepareEmbeddedRuntime();
    void PostToUi(const Json& payload);
    void FlushPendingUiMessages();
    void ResizeWebView();
    void CloseWebView();
    void ShowTrayIcon();
    void HideTrayIcon();
    void RestoreMainWindow();
    fs::path FindWebDir() const;

    Json HandleCall(const std::string& method, const Json& params);
    Json HandleUiCall(const std::string& method, const Json& params);
    Json BuildBootstrap();
    Json ComponentsFor(const Json& instance) const;
    Json EnrichInstance(Json instance) const;
    Json EnrichInstances(std::vector<Json> instances) const;
    Json BackgroundsList();
    Json MusicTracksList();
    Json OpenDialog(const std::string& kind, bool save, const std::string& defaultName);
    Json ChooseBackground();
    Json ChooseMusic();
    Json RemoveMusic(const std::string& id);
    Json StartUpload(const Json& params);
    Json UploadChunk(const Json& params);
    Json FinishUpload(const Json& params);
    Json CancelUpload(const Json& params);
    Json ExportModpack(const Json& params);
    Json ExportDiagnostics(const Json& params);
    Json InstallModpackResource(const Json& params);
    Json AccountPayload(const Json& account);
    std::string DefaultSaveDirName(const std::string& kind, const Json& params);
};

} // namespace hbc

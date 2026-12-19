#pragma once

#include "errors.hpp"
#include "http.hpp"
#include "store.hpp"
#include "tasks.hpp"
#include "util.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace hbc {

class Accounts {
public:
    Accounts(std::shared_ptr<Store> store, EventEmitter emitter = {});
    ~Accounts();

    void SetEmitter(EventEmitter emitter);

    Json AddOffline(const std::string& name);
    Json MsStart(const Json& params);
    Json MsStatus(const std::string& flowId);
    Json YggConnectStart(const std::string& server, const std::string& clientIdOverride);
    Json YggStatus(const std::string& flowId);
    Json YggLogin(const Json& params);
    Json YggSelect(const std::string& flowId, const std::string& profileId);
    void CancelFlow(const std::string& flowId);
    Json PrepareForLaunch(const std::string& accountId);
    bool EnsureAuthlibInjector();

    static Json PublicAccount(const Json& raw);
    static Json PublicAccounts(const std::shared_ptr<Store>& store);
    static std::string NormalizeServerUrl(std::string server);
    static std::string DecodeJwtPayload(const std::string& jwt);

private:
    struct Flow {
        std::string id;
        std::string provider;
        std::string status = "pending"; // pending / success / error / expired / cancelled
        std::string error;
        Json account = Json();
        std::string server;
        std::string serverName;
        std::string clientId;
        std::string tokenEndpoint;
        std::string deviceCode;
        std::string userCode;
        std::string verificationUri;
        std::string issuer;
        std::string mode;
        std::string redirectUri;
        std::string codeVerifier;
        std::string oauthState;
        uintptr_t listenSocket = (uintptr_t)-1;
        std::string email;
        std::string clientToken;
        Json pendingResponse = Json();
        int intervalSec = 5;
        int expiresIn = 0;
        int64_t createdAtMs = 0;
        std::mutex mutex;
        std::condition_variable cv;
        bool cancelRequested = false;
        bool finished = false;
        std::thread worker;
    };

    std::shared_ptr<Store> store_;
    EventEmitter emitter_;
    std::mutex emitMutex_;
    std::mutex flowsMutex_;
    std::unordered_map<std::string, std::shared_ptr<Flow>> flows_;
    std::atomic<bool> stopping_{false};
    std::mutex injectorMutex_;

    void Emit(const std::string& event, const Json& data);
    std::shared_ptr<Flow> GetFlow(const std::string& id);
    Json FlowStatus(const std::shared_ptr<Flow>& flow);
    void FinishFlow(const std::shared_ptr<Flow>& flow, const std::string& status, const std::string& error);
    bool SleepInterruptible(const std::shared_ptr<Flow>& flow, int seconds);
    void PollMicrosoft(std::shared_ptr<Flow> flow);
    void PollMicrosoftCode(std::shared_ptr<Flow> flow);
    void PollYggConnect(std::shared_ptr<Flow> flow);
    static std::string ExtractOidcError(const Json& data, const HttpResult* res = nullptr);
    Json CompleteMicrosoft(const std::string& msAccessToken, const std::string& msRefreshToken,
                           const std::string& clientId, const std::string& existingId = "");
    static std::string BuiltInMsClientId();
    static std::string BuiltInYggClientId(const std::string& host);
    Json CompleteYggConnect(const std::shared_ptr<Flow>& flow, const Json& tokenData);
    Json LoadAuthlibMetadata(const std::string& server, const std::string& clientIdOverride, Json& oidcMeta,
                             Json& apiMeta, std::string& serverName);
    Json AddOrUpdateYggAccount(const Json& profile, const Json& authResponse, const std::string& server,
                               const std::string& serverName, const std::string& email, const std::string& clientToken,
                               const std::string& existingId = "");
};

} // namespace hbc

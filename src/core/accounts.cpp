#include <winsock2.h>
#include <ws2tcpip.h>
#include <shellapi.h>

#include "accounts.hpp"
#include "crypto.hpp"
#include "http.hpp"
#include <wincrypt.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <regex>
#include <thread>

namespace hbc {

namespace {

std::optional<Json> TryParseJson(const std::string& text) {
    try {
        return Json::parse(text);
    } catch (...) {
        return std::nullopt;
    }
}

// OAuth / Xbox / Minecraft responses sometimes contain explicit JSON nulls for
// optional fields (for example refresh_token). nlohmann's object.value(key, default)
// throws type_error.306 when the key exists but is null, so all login-path reads go
// through these type-checked helpers instead.
std::string JsonString(const Json& object, const char* key, const std::string& fallback = "") {
    if (!object.is_object()) return fallback;
    auto it = object.find(key);
    if (it == object.end() || !it->is_string()) return fallback;
    return it->get<std::string>();
}

int64_t JsonInt(const Json& object, const char* key, int64_t fallback = 0) {
    if (!object.is_object()) return fallback;
    auto it = object.find(key);
    if (it == object.end()) return fallback;
    if (it->is_number_integer()) return it->get<int64_t>();
    if (it->is_number_unsigned()) return static_cast<int64_t>(it->get<uint64_t>());
    if (it->is_number_float()) return static_cast<int64_t>(it->get<double>());
    return fallback;
}

std::string XblDisplayClaimUhs(const Json& root) {
    if (!root.is_object()) return "";
    auto claims = root.find("DisplayClaims");
    if (claims == root.end() || !claims->is_object()) return "";
    auto xui = claims->find("xui");
    if (xui == claims->end() || !xui->is_array() || xui->empty()) return "";
    return JsonString((*xui)[0], "uhs");
}

std::string QueryHost(const std::string& url) {
    auto scheme = url.find("://");
    if (scheme == std::string::npos) return url;
    auto start = scheme + 3;
    auto slash = url.find('/', start);
    return url.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
}

void EnsureWinsock() {
    static struct Init {
        Init() {
            WSADATA data{};
            WSAStartup(MAKEWORD(2, 2), &data);
        }
    } init;
    (void)init;
}

std::vector<uint8_t> HexDecode(const std::string& hex) {
    std::vector<uint8_t> out;
    if (hex.size() % 2 != 0) return out;
    out.reserve(hex.size() / 2);
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 0;
    };
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        out.push_back((uint8_t)((val(hex[i]) << 4) | val(hex[i + 1])));
    return out;
}

void SendLoopbackPage(SOCKET client, const std::string& status, const std::string& title, const std::string& message,
                      bool success) {
    std::string logo;
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(102), RT_RCDATA);
    if (resource) {
        auto bytes = static_cast<const uint8_t*>(LockResource(LoadResource(nullptr, resource)));
        if (bytes) logo = "<img width='56' height='56' alt='' src='data:image/svg+xml;base64," +
                          Base64Encode(bytes, SizeofResource(nullptr, resource)) + "'>";
    }
    std::string html = std::string("<!doctype html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>Hite Birth Craft Launcher · ") +
                       title + "</title><style>html,body{height:100%;margin:0}body{display:grid;place-items:center;background:radial-gradient(1200px 600px at 20% 10%,#15354a,#070b17 65%);color:#eaf4f7;font-family:'Segoe UI','Microsoft YaHei UI',sans-serif}.card{max-width:520px;padding:40px 44px;border-radius:26px;background:rgba(16,28,44,.78);border:1px solid rgba(255,255,255,.12);box-shadow:0 24px 80px rgba(0,0,0,.45);text-align:center}.badge{width:66px;height:66px;margin:0 auto 18px;border-radius:20px;display:grid;place-items:center;background:" +
                       std::string(success ? "#78e0d0" : "#ff8c95") +
                       ";color:#08131c;font-size:34px;font-weight:800}h1{font-size:24px;margin:0 0 12px}p{line-height:1.75;color:#b5cad7;margin:0}.brand{margin-top:22px;font-size:12px;letter-spacing:.14em;color:#7b98ab}</style></head><body><div class=\"card\"><div class=\"badge\">" +
                       logo + "</div><h1>" + title + "</h1><p>" + message +
                       "</p><div class=\"brand\">Hite Birth Craft Launcher · Microsoft 登录</div></div></body></html>";
    std::string response = "HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                           std::to_string(html.size()) + "\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n" + html;
    send(client, response.data(), (int)response.size(), 0);
}

std::string RandomUrlToken(size_t bytes) {
    std::vector<uint8_t> data(bytes);
    for (size_t i = 0; i < bytes; ++i) data[i] = (uint8_t)(rand() & 0xff);
    // Use a cryptographically strong source for PKCE/state values.
    HCRYPTPROV prov = 0;
    if (CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        CryptGenRandom(prov, (DWORD)bytes, data.data());
        CryptReleaseContext(prov, 0);
    }
    return Base64UrlEncode(std::string(reinterpret_cast<const char*>(data.data()), data.size()));
}

} // namespace

std::string Accounts::NormalizeServerUrl(std::string server) {
    server = Trim(server);
    if (server.empty()) return server;
    if (!StartsWith(ToLower(server), "http://") && !StartsWith(ToLower(server), "https://")) server = "https://" + server;
    while (server.size() > 8 && server.back() == '/') server.pop_back();
    return server;
}

std::string Accounts::DecodeJwtPayload(const std::string& jwt) {
    auto parts = Split(jwt, '.', true);
    if (parts.size() < 2) return "";
    auto decoded = Base64UrlDecode(parts[1]);
    return decoded.value_or("");
}

Accounts::Accounts(std::shared_ptr<Store> store, EventEmitter emitter) : store_(std::move(store)), emitter_(std::move(emitter)) {}

Accounts::~Accounts() {
    stopping_ = true;
    std::vector<std::shared_ptr<Flow>> active;
    {
        std::lock_guard<std::mutex> lock(flowsMutex_);
        for (auto& [id, f] : flows_) {
            active.push_back(f);
            std::lock_guard<std::mutex> fl(f->mutex);
            f->cancelRequested = true;
            f->cv.notify_all();
        }
    }
    for (auto& f : active)
        if (f->worker.joinable()) f->worker.join();
}

void Accounts::SetEmitter(EventEmitter emitter) {
    std::lock_guard<std::mutex> lock(emitMutex_);
    emitter_ = std::move(emitter);
}

void Accounts::Emit(const std::string& event, const Json& data) {
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(emitMutex_);
        emitter = emitter_;
    }
    if (emitter) emitter(event, data);
}

Json Accounts::PublicAccount(const Json& raw) {
    Json a = raw;
    for (const char* key : {"accessToken", "accessTokenEnc", "refreshToken", "refreshTokenEnc", "msAccessTokenEnc",
                            "clientToken", "clientTokenEnc", "password", "pendingResponse", "oidcTokenEndpoint"}) {
        a.erase(key);
    }
    bool hasToken = raw.contains("accessTokenEnc") && raw["accessTokenEnc"].is_string() &&
                    !raw["accessTokenEnc"].get<std::string>().empty();
    a["hasToken"] = hasToken;
    std::string type = raw.value("type", "");
    std::string status = raw.value("status", "ok");
    int64_t expiresAt = raw.value("expiresAt", (int64_t)0);
    if (type != "offline" && hasToken && expiresAt > 0 && expiresAt < NowMs()) {
        // For legacy Yggdrasil, tokens do not carry a reliable expiry; only OAuth-style accounts do.
        if (type == "microsoft" || type == "yggdrasil_connect") status = "expired";
    }
    a["status"] = status;
    return a;
}

Json Accounts::PublicAccounts(const std::shared_ptr<Store>& store) {
    Json out = Json::array();
    for (const auto& a : store->Accounts()) out.push_back(PublicAccount(a));
    return out;
}

Json Accounts::AddOffline(const std::string& rawName) {
    std::string name = Trim(rawName);
    if (name.size() < 3 || name.size() > 16 ||
        !std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; })) {
        throw AppError("INVALID_USERNAME", "离线用户名需为 3–16 位英文字母、数字或下划线");
    }
    std::string uuid = OfflineUuid(name);
    Json account;
    for (const auto& existing : store_->Accounts()) {
        if (existing.value("type", "") == "offline" && existing.value("uuid", "") == uuid) {
            account = existing;
            account["name"] = name;
            break;
        }
    }
    if (account.is_null()) {
        account = Json{{"id", Store::NewAccountId()}, {"type", "offline"}, {"name", name}, {"uuid", uuid},
                       {"hasToken", false}, {"createdAt", NowIso()}, {"lastUsed", ""}, {"status", "ok"}};
    }
    store_->AddAccount(account, true);
    return Json{{"account", PublicAccount(account)}, {"accounts", PublicAccounts(store_)},
                {"activeAccountId", store_->ActiveAccountId()}};
}

std::string Accounts::BuiltInMsClientId() {
    // PCL CE-compatible public OAuth client identifier (not a secret). PCL CE 2.15.x
    // ships this identifier inside its release build; we keep an override path for
    // forks via HBC_MS_CLIENT_ID while making the stock experience zero-config.
    return "c14b0370-8d75-42f8-b329-5b60d39e319f";
}

std::string Accounts::BuiltInYggClientId(const std::string& host) {
    // PCL CE's built-in Yggdrasil Connect client registration map. LittleSkin does
    // not publish shared_client_id, so PCL CE supplies its own registered client 1514.
    std::string normalized = ToLower(Trim(host));
    while (!normalized.empty() && normalized.back() == '.') normalized.pop_back();
    if (normalized == "littleskin.cn" || normalized == "www.littleskin.cn") return "1514";
    return "";
}

Json Accounts::MsStart(const Json& params) {
    auto settings = store_->Settings();
    std::string clientId = Trim(params.value("clientId", ""));
    if (clientId.empty()) {
        if (const char* env = std::getenv("HBC_MS_CLIENT_ID")) clientId = Trim(env ? env : "");
    }
    if (clientId.empty()) clientId = Trim(settings.value("microsoftClientId", ""));
#ifdef HBC_PUBLIC_MS_CLIENT_ID
    if (clientId.empty()) clientId = HBC_PUBLIC_MS_CLIENT_ID;
#endif
    if (clientId.empty()) clientId = BuiltInMsClientId();
    // PCL CE 2.15.x ships this built-in public client for the device-code flow. Its
    // Azure app registration does not accept a localhost redirect URI, so the browser
    // authorization-code flow must not be used with the built-in identifier. Keep the
    // loopback + PKCE flow available only when the user overrides Client ID with an
    // app they registered themselves.
    std::string mode = ToLower(Trim(params.value("mode", "device")));
    if (mode != "device" && clientId == BuiltInMsClientId()) mode = "device";
    const std::string authority = "https://login.microsoftonline.com/consumers/oauth2/v2.0/";
    if (mode != "device") {
        // PCL CE 2.15+ primary flow: Authorization Code + PKCE in the system browser,
        // receiving the callback on a 127.0.0.1 loopback listener with an ephemeral port.
        EnsureWinsock();
        SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) throw AppError("NETWORK_ERROR", "无法创建微软登录回环监听套接字");
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (bind(listener, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(listener, 4) != 0) {
            closesocket(listener);
            throw AppError("NETWORK_ERROR", "无法在 127.0.0.1 上启动微软登录回调服务");
        }
        int addrLen = sizeof(addr);
        getsockname(listener, (sockaddr*)&addr, &addrLen);
        int port = ntohs(addr.sin_port);
        auto flow = std::make_shared<Flow>();
        flow->id = "flow-" + NewId(6);
        flow->provider = "microsoft";
        flow->mode = "oauth";
        flow->clientId = clientId;
        flow->redirectUri = "http://localhost:" + std::to_string(port) + "/";
        flow->codeVerifier = RandomUrlToken(32);
        auto digest = HexDecode(Sha256(flow->codeVerifier));
        std::string challenge = Base64UrlEncode(std::string(reinterpret_cast<const char*>(digest.data()), digest.size()));
        flow->oauthState = RandomUrlToken(16);
        flow->listenSocket = (uintptr_t)listener;
        flow->expiresIn = 900;
        flow->intervalSec = 2;
        flow->createdAtMs = NowMs();
        const std::string scopes = "XboxLive.signin offline_access";
        flow->verificationUri = authority + "authorize?client_id=" + UrlEncode(clientId) +
                                "&response_type=code&redirect_uri=" + UrlEncode(flow->redirectUri) +
                                "&response_mode=query&scope=" + UrlEncode(scopes) +
                                "&state=" + UrlEncode(flow->oauthState) +
                                "&code_challenge=" + UrlEncode(challenge) + "&code_challenge_method=S256" +
                                "&prompt=select_account";
        {
            std::lock_guard<std::mutex> lock(flowsMutex_);
            flows_[flow->id] = flow;
        }
        flow->worker = std::thread([this, flow] { PollMicrosoftCode(flow); });
        bool openBrowser = params.value("openBrowser", true);
        if (openBrowser) {
            ShellExecuteW(nullptr, L"open", Wide(flow->verificationUri).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return Json{{"flowId", flow->id}, {"mode", "oauth"}, {"userCode", ""},
                    {"verificationUri", flow->verificationUri}, {"verificationUriComplete", flow->verificationUri},
                    {"expiresIn", flow->expiresIn}, {"interval", flow->intervalSec},
                    {"message", "已在系统浏览器中打开微软登录页面，请完成登录后返回启动器。"}};
    }
    // Device-code fallback. Uses the same built-in PCL CE client identifier so users never
    // have to register or paste an Azure application ID.
    std::string form = "client_id=" + UrlEncode(clientId) + "&scope=" + UrlEncode("XboxLive.signin offline_access");
    auto res = HttpPostForm(authority + "devicecode", form);
    if (!res.transportOk()) throw AppError("NETWORK_ERROR", "无法连接微软登录服务：" + res.error);
    auto parsed = TryParseJson(res.body);
    std::string deviceCode = parsed ? JsonString(*parsed, "device_code") : "";
    if (!res.ok() || !parsed || deviceCode.empty()) {
        std::string desc = parsed ? ExtractOidcError(*parsed, &res) : res.error;
        throw AppError("MS_START_FAILED", "无法启动微软设备登录：" + (desc.empty() ? "HTTP " + std::to_string(res.status) : desc));
    }
    auto flow = std::make_shared<Flow>();
    flow->id = "flow-" + NewId(6);
    flow->provider = "microsoft";
    flow->mode = "device";
    flow->clientId = clientId;
    flow->deviceCode = deviceCode;
    flow->userCode = JsonString(*parsed, "user_code");
    flow->verificationUri = JsonString(*parsed, "verification_uri", "https://microsoft.com/devicelogin");
    flow->intervalSec = std::max(5, static_cast<int>(JsonInt(*parsed, "interval", 5)));
    flow->expiresIn = static_cast<int>(JsonInt(*parsed, "expires_in", 900));
    flow->createdAtMs = NowMs();
    {
        std::lock_guard<std::mutex> lock(flowsMutex_);
        flows_[flow->id] = flow;
    }
    flow->worker = std::thread([this, flow] { PollMicrosoft(flow); });
    return Json{{"flowId", flow->id}, {"mode", "device"}, {"userCode", flow->userCode},
                {"verificationUri", flow->verificationUri}, {"verificationUriComplete", flow->verificationUri},
                {"expiresIn", flow->expiresIn}, {"interval", flow->intervalSec},
                {"message", JsonString(*parsed, "message")}};
}

std::shared_ptr<Accounts::Flow> Accounts::GetFlow(const std::string& id) {
    std::lock_guard<std::mutex> lock(flowsMutex_);
    auto it = flows_.find(id);
    return it == flows_.end() ? nullptr : it->second;
}

Json Accounts::FlowStatus(const std::shared_ptr<Flow>& flow) {
    std::lock_guard<std::mutex> lock(flow->mutex);
    Json out{{"flowId", flow->id}, {"status", flow->status}, {"error", flow->error}};
    if (!flow->account.is_null() && flow->status == "success") out["account"] = PublicAccount(flow->account);
    return out;
}

Json Accounts::MsStatus(const std::string& flowId) {
    auto flow = GetFlow(flowId);
    if (!flow) throw AppError("FLOW_NOT_FOUND", "登录会话不存在或已过期");
    return FlowStatus(flow);
}

Json Accounts::YggStatus(const std::string& flowId) {
    auto flow = GetFlow(flowId);
    if (!flow) throw AppError("FLOW_NOT_FOUND", "登录会话不存在或已过期");
    return FlowStatus(flow);
}

bool Accounts::SleepInterruptible(const std::shared_ptr<Flow>& flow, int seconds) {
    std::unique_lock<std::mutex> lock(flow->mutex);
    flow->cv.wait_for(lock, std::chrono::seconds(std::max(1, seconds)),
                      [&] { return flow->cancelRequested || stopping_.load(); });
    return flow->cancelRequested || stopping_.load();
}

void Accounts::FinishFlow(const std::shared_ptr<Flow>& flow, const std::string& status, const std::string& error) {
    Json publicAccount = Json();
    {
        std::lock_guard<std::mutex> lock(flow->mutex);
        flow->status = status;
        flow->error = error;
        flow->finished = true;
        if (status == "success" && !flow->account.is_null()) publicAccount = PublicAccount(flow->account);
        flow->cv.notify_all();
    }
    Emit("auth.status", Json{{"flowId", flow->id}, {"status", status}, {"message", error}});
    Json done{{"flowId", flow->id}, {"ok", status == "success"}};
    if (!publicAccount.is_null()) done["account"] = publicAccount;
    if (!error.empty()) done["error"] = error;
    Emit("auth.complete", done);
}

std::string Accounts::ExtractOidcError(const Json& data, const HttpResult* res) {
    if (data.is_object()) {
        auto err = JsonString(data, "error");
        auto desc = JsonString(data, "error_description");
        if (!err.empty()) return desc.empty() ? err : (err + ": " + desc);
        auto message = JsonString(data, "message");
        if (!message.empty()) return message;
    }
    if (res) return res->error.empty() ? "HTTP " + std::to_string(res->status) : res->error;
    return "未知错误";
}

void Accounts::PollMicrosoft(std::shared_ptr<Flow> flow) {
    int interval = flow->intervalSec;
    auto deadline = NowMs() + (int64_t)flow->expiresIn * 1000;
    while (true) {
        if (SleepInterruptible(flow, interval)) {
            bool cancelled;
            {
                std::lock_guard<std::mutex> lock(flow->mutex);
                cancelled = flow->cancelRequested;
            }
            FinishFlow(flow, cancelled ? "cancelled" : "error", cancelled ? "" : "登录已取消");
            return;
        }
        std::string form = "grant_type=" + UrlEncode("urn:ietf:params:oauth:grant-type:device_code") +
                           "&client_id=" + UrlEncode(flow->clientId) + "&device_code=" + UrlEncode(flow->deviceCode);
        auto res = HttpPostForm("https://login.microsoftonline.com/consumers/oauth2/v2.0/token", form);
        auto parsed = TryParseJson(res.body);
        std::string msAccessToken = parsed ? JsonString(*parsed, "access_token") : "";
        if (parsed && !msAccessToken.empty()) {
            try {
                auto account = CompleteMicrosoft(msAccessToken, JsonString(*parsed, "refresh_token"), flow->clientId);
                {
                    std::lock_guard<std::mutex> lock(flow->mutex);
                    flow->account = account;
                }
                FinishFlow(flow, "success", "");
            } catch (const std::exception& e) {
                FinishFlow(flow, "error", e.what());
            }
            return;
        }
        std::string error = parsed ? JsonString(*parsed, "error") : "";
        std::string desc = parsed ? JsonString(*parsed, "error_description")
                                  : (res.error.empty() ? "HTTP " + std::to_string(res.status) : res.error);
        if (error == "authorization_pending") {
            if (NowMs() > deadline) {
                FinishFlow(flow, "expired", "设备代码已过期，请重新开始微软登录");
                return;
            }
            continue;
        }
        if (error == "slow_down") {
            interval += 5;
            if (NowMs() > deadline) {
                FinishFlow(flow, "expired", "设备代码已过期，请重新开始微软登录");
                return;
            }
            continue;
        }
        if (error == "expired_token") {
            FinishFlow(flow, "expired", "设备代码已过期，请重新开始微软登录");
            return;
        }
        if (error == "authorization_declined" || error == "access_denied") {
            FinishFlow(flow, "error", "用户拒绝了授权");
            return;
        }
        FinishFlow(flow, "error", "微软登录失败：" + (desc.empty() ? error : desc));
        return;
    }
}

void Accounts::PollMicrosoftCode(std::shared_ptr<Flow> flow) {
    SOCKET listener = (SOCKET)flow->listenSocket;
    const std::string tokenEndpoint = "https://login.microsoftonline.com/consumers/oauth2/v2.0/token";
    const std::string scopes = "XboxLive.signin offline_access";
    const int64_t deadline = NowMs() + (int64_t)flow->expiresIn * 1000;
    auto cleanup = [&]() {
        if (listener != INVALID_SOCKET) closesocket(listener);
        listener = INVALID_SOCKET;
        flow->listenSocket = (uintptr_t)-1;
    };
    while (true) {
        bool cancelled = false;
        {
            std::lock_guard<std::mutex> lock(flow->mutex);
            cancelled = flow->cancelRequested;
        }
        if (cancelled || stopping_.load()) {
            cleanup();
            FinishFlow(flow, "cancelled", "");
            return;
        }
        if (NowMs() > deadline) {
            cleanup();
            FinishFlow(flow, "expired", "微软登录超时，请重新开始登录");
            return;
        }
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listener, &readSet);
        timeval tv{0, 200000};
        int ready = select(0, &readSet, nullptr, nullptr, &tv);
        if (ready <= 0) continue;
        SOCKET client = accept(listener, nullptr, nullptr);
        if (client == INVALID_SOCKET) continue;
        DWORD timeout = 4000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
        std::string request;
        char buffer[4096];
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < 32768) {
            int got = recv(client, buffer, sizeof(buffer), 0);
            if (got <= 0) break;
            request.append(buffer, got);
        }
        if (request.empty()) {
            closesocket(client);
            continue;
        }
        auto lineEnd = request.find("\r\n");
        std::string requestLine = request.substr(0, lineEnd);
        auto sp1 = requestLine.find(' ');
        auto sp2 = sp1 == std::string::npos ? std::string::npos : requestLine.find(' ', sp1 + 1);
        std::string target = (sp1 != std::string::npos && sp2 != std::string::npos)
                                 ? requestLine.substr(sp1 + 1, sp2 - sp1 - 1)
                                 : "/";
        auto qm = target.find('?');
        std::string path = qm == std::string::npos ? target : target.substr(0, qm);
        std::string query = qm == std::string::npos ? "" : target.substr(qm + 1);
        if (path != "/" && !path.empty()) {
            std::string notFound = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send(client, notFound.data(), (int)notFound.size(), 0);
            closesocket(client);
            continue;
        }
        std::map<std::string, std::string> params;
        for (const auto& part : Split(query, '&', true)) {
            auto eq = part.find('=');
            std::string key = UrlDecode(eq == std::string::npos ? part : part.substr(0, eq));
            std::string value = eq == std::string::npos ? "" : UrlDecode(part.substr(eq + 1));
            params[key] = value;
        }
        if (!params.count("code") && !params.count("error")) {
            SendLoopbackPage(client, "200 OK", "等待微软账户授权",
                             "请在这个浏览器页面中完成微软账户登录与授权，完成后会自动返回启动器。", true);
            closesocket(client);
            continue;
        }
        if (params.count("error")) {
            std::string desc = params["error_description"].empty() ? params["error"] : params["error_description"];
            SendLoopbackPage(client, "200 OK", "登录未完成",
                             "微软返回了错误：" + HtmlEscape(desc) + "。请关闭此页面并返回启动器重试。", false);
            closesocket(client);
            cleanup();
            FinishFlow(flow, "error", "微软登录未完成：" + desc);
            return;
        }
        if (params["state"] != flow->oauthState) {
            SendLoopbackPage(client, "200 OK", "登录校验失败",
                             "授权回调的 state 不匹配。为防止跨站请求伪造，启动器已拒绝本次登录，请重新开始。", false);
            closesocket(client);
            cleanup();
            FinishFlow(flow, "error", "微软登录回调校验失败（state 不匹配）");
            return;
        }
        SendLoopbackPage(client, "200 OK", "授权完成，正在验证账户",
                         "浏览器授权已完成。启动器正在验证 Xbox 与 Minecraft 正版档案，完成后会自动登录。现在可以关闭此页面。", true);
        closesocket(client);
        std::string form = "client_id=" + UrlEncode(flow->clientId) + "&scope=" + UrlEncode(scopes) +
                           "&code=" + UrlEncode(params["code"]) + "&redirect_uri=" + UrlEncode(flow->redirectUri) +
                           "&grant_type=authorization_code&code_verifier=" + UrlEncode(flow->codeVerifier);
        auto res = HttpPostForm(tokenEndpoint, form);
        auto parsed = TryParseJson(res.body);
        std::string msAccessToken = parsed ? JsonString(*parsed, "access_token") : "";
        if (!res.ok() || !parsed || msAccessToken.empty()) {
            std::string error = parsed ? ExtractOidcError(*parsed, &res)
                                       : (res.error.empty() ? "HTTP " + std::to_string(res.status) : res.error);
            cleanup();
            FinishFlow(flow, "error", "微软授权码兑换令牌失败：" + error);
            return;
        }
        try {
            auto account = CompleteMicrosoft(msAccessToken, JsonString(*parsed, "refresh_token"), flow->clientId);
            {
                std::lock_guard<std::mutex> lock(flow->mutex);
                flow->account = account;
            }
            cleanup();
            FinishFlow(flow, "success", "");
        } catch (const std::exception& e) {
            cleanup();
            FinishFlow(flow, "error", e.what());
        }
        return;
    }
}

Json Accounts::CompleteMicrosoft(const std::string& msAccessToken, const std::string& msRefreshToken,
                                 const std::string& clientId, const std::string& existingId) {
    // 1. Xbox Live user authentication.
    Json xblBody{{"Properties", {{"AuthMethod", "RPS"}, {"SiteName", "user.auth.xboxlive.com"}, {"RpsTicket", "d=" + msAccessToken}}},
                 {"RelyingParty", "http://auth.xboxlive.com"}, {"TokenType", "JWT"}};
    auto xblRes = HttpPostJson("https://user.auth.xboxlive.com/user/authenticate", xblBody.dump());
    auto xbl = TryParseJson(xblRes.body);
    std::string xblToken = xbl ? JsonString(*xbl, "Token") : "";
    if (!xblRes.ok() || !xbl || xblToken.empty())
        throw AppError("XBOX_AUTH_FAILED", "Xbox Live 用户认证失败：" + (xbl ? ExtractOidcError(*xbl, &xblRes) : xblRes.error));
    std::string uhs = XblDisplayClaimUhs(*xbl);

    // 2. XSTS authorization.
    Json xstsBody{{"Properties", {{"SandboxId", "RETAIL"}, {"UserTokens", Json::array({xblToken})}}},
                  {"RelyingParty", "rp://api.minecraftservices.com/"}, {"TokenType", "JWT"}};
    auto xstsRes = HttpPostJson("https://xsts.auth.xboxlive.com/xsts/authorize", xstsBody.dump());
    auto xsts = TryParseJson(xstsRes.body);
    std::string xstsToken = xsts ? JsonString(*xsts, "Token") : "";
    if (!xstsRes.ok() || !xsts || xstsToken.empty()) {
        long long xerr = 0;
        if (xsts && xsts->contains("XErr") && (*xsts)["XErr"].is_number()) xerr = (*xsts)["XErr"].get<long long>();
        std::string message;
        if (xerr == 2148916233LL) message = "该微软账户尚未创建 Xbox 档案，请先登录 xbox.com 完成设置";
        else if (xerr == 2148916238LL) message = "该账户是未成年人账户，需要由家庭管理员添加到家庭组后才能登录";
        else if (xerr == 2148916235LL) message = "Xbox Live 在您所在地区不可用";
        else if (xerr == 2148916236LL || xerr == 2148916237LL) message = "该账户需要完成 Xbox 成人验证";
        else message = "Xbox XSTS 认证失败：" + (xsts ? ExtractOidcError(*xsts, &xstsRes) : xstsRes.error);
        throw AppError("XSTS_AUTH_FAILED", message, {{"xerr", xerr}});
    }
    auto xstsUhs = XblDisplayClaimUhs(*xsts);
    if (!xstsUhs.empty()) uhs = xstsUhs;

    // 3. Minecraft services login.
    Json mcBody{{"identityToken", "XBL3.0 x=" + uhs + ";" + xstsToken}};
    auto mcRes = HttpPostJson("https://api.minecraftservices.com/authentication/login_with_xbox", mcBody.dump());
    auto mc = TryParseJson(mcRes.body);
    std::string mcAccess = mc ? JsonString(*mc, "access_token") : "";
    if (!mcRes.ok() || !mc || mcAccess.empty())
        throw AppError("MINECRAFT_AUTH_FAILED", "Minecraft 服务认证失败：" + (mc ? ExtractOidcError(*mc, &mcRes) : mcRes.error));
    int64_t expiresIn = JsonInt(*mc, "expires_in", (int64_t)86400);
    std::string mcUser = JsonString(*mc, "username");

    // 4. Entitlements: a Microsoft account must own Java Edition.
    auto ent = HttpGet("https://api.minecraftservices.com/entitlements/mcstore", {{"Authorization", "Bearer " + mcAccess}});
    auto entJson = TryParseJson(ent.body);
    if (!ent.ok() || !entJson)
        throw AppError("ENTITLEMENT_CHECK_FAILED", "无法验证 Minecraft Java Edition 所有权：" + (ent.error.empty() ? "HTTP " + std::to_string(ent.status) : ent.error));
    if (!entJson->contains("items") || !(*entJson)["items"].is_array() || (*entJson)["items"].empty())
        throw AppError("NO_MINECRAFT_OWNERSHIP", "该微软账户没有购买 Minecraft Java Edition，或尚未完成账户迁移。");

    // 5. Profile.
    auto profileRes = HttpGet("https://api.minecraftservices.com/minecraft/profile", {{"Authorization", "Bearer " + mcAccess}});
    auto profile = TryParseJson(profileRes.body);
    std::string profileId = profile ? JsonString(*profile, "id") : "";
    if (!profileRes.ok() || !profile || profileId.empty())
        throw AppError("PROFILE_FETCH_FAILED", "无法获取 Minecraft 档案：" + (profile ? ExtractOidcError(*profile, &profileRes) : profileRes.error));
    std::string name = JsonString(*profile, "name", mcUser);
    std::string uuid = NormalizeUuid(profileId);
    std::string skinUrl;
    if (profile->contains("skins") && (*profile)["skins"].is_array() && !(*profile)["skins"].empty())
        skinUrl = JsonString((*profile)["skins"][0], "url");

    Json existing;
    if (!existingId.empty()) existing = store_->FindAccount(existingId).value_or(Json());
    Json account{{"id", existingId.empty() ? Store::NewAccountId() : existingId},
                 {"type", "microsoft"}, {"name", name}, {"uuid", uuid}, {"skinUrl", skinUrl},
                 {"email", JsonString(existing, "email")}, {"expiresAt", NowMs() + expiresIn * 1000},
                 {"xuid", JsonString(existing, "xuid", "0")}, {"msClientId", clientId},
                 {"createdAt", existing.contains("createdAt") ? existing["createdAt"] : Json(NowIso())},
                 {"lastUsed", NowIso()}, {"status", "ok"}, {"hasToken", true},
                 {"accessTokenEnc", DpapiProtect(mcAccess)}, {"refreshTokenEnc", DpapiProtect(msRefreshToken)}};
    store_->AddAccount(account, true);
    return account;
}

Json Accounts::PrepareForLaunch(const std::string& accountId) {
    auto rawOpt = store_->FindAccount(accountId);
    if (!rawOpt) throw AppError("ACCOUNT_NOT_FOUND", "账户不存在或已被删除");
    Json raw = *rawOpt;
    std::string type = JsonString(raw, "type", "offline");
    if (type == "offline") {
        if (JsonString(raw, "name").empty()) throw AppError("ACCOUNT_NOT_READY", "离线账户缺少用户名");
        Json out = raw;
        out["accessToken"] = "0";
        return out;
    }
    if (type == "microsoft") {
        int64_t expiresAt = JsonInt(raw, "expiresAt", (int64_t)0);
        if (expiresAt <= NowMs() + 300000) {
            std::string refresh = DpapiUnprotect(JsonString(raw, "refreshTokenEnc"));
            std::string clientId = JsonString(raw, "msClientId", store_->Settings().value("microsoftClientId", ""));
            if (clientId.empty()) clientId = BuiltInMsClientId();
            bool refreshed = false;
            std::string refreshError;
            if (!refresh.empty() && !clientId.empty()) {
                std::string form = "grant_type=refresh_token&client_id=" + UrlEncode(clientId) + "&refresh_token=" +
                                   UrlEncode(refresh) + "&scope=" + UrlEncode("XboxLive.signin offline_access");
                auto res = HttpPostForm("https://login.microsoftonline.com/consumers/oauth2/v2.0/token", form);
                auto parsed = TryParseJson(res.body);
                std::string accessToken = parsed ? JsonString(*parsed, "access_token") : "";
                if (res.ok() && parsed && !accessToken.empty()) {
                    std::string newRefresh = JsonString(*parsed, "refresh_token");
                    if (newRefresh.empty()) newRefresh = refresh;
                    auto updated = CompleteMicrosoft(accessToken, newRefresh, clientId, JsonString(raw, "id"));
                    raw = updated;
                    refreshed = true;
                } else {
                    refreshError = res.error.empty() ? (parsed ? ExtractOidcError(*parsed, &res) : "令牌刷新失败") : res.error;
                }
            }
            if (!refreshed) {
                raw["status"] = "needsLogin";
                store_->AddAccount(raw, false);
                throw AppError("ACCOUNT_EXPIRED", "微软登录已过期或失效，请前往账户页重新登录。" +
                                                      (refreshError.empty() ? "" : "（" + refreshError + "）"));
            }
        }
        std::string access = DpapiUnprotect(JsonString(raw, "accessTokenEnc"));
        if (access.empty()) {
            raw["status"] = "needsLogin";
            store_->AddAccount(raw, false);
            throw AppError("ACCOUNT_EXPIRED", "无法读取已保存的微软令牌，请前往账户页重新登录。");
        }
        Json out = raw;
        out["accessToken"] = access;
        out["xuid"] = JsonString(raw, "xuid", "0");
        out["clientId"] = JsonString(raw, "msClientId", store_->Settings().value("microsoftClientId", ""));
        if (out["clientId"].get<std::string>().empty()) out["clientId"] = BuiltInMsClientId();
        return out;
    }
    if (type == "yggdrasil") {
        std::string access = DpapiUnprotect(raw.value("accessTokenEnc", ""));
        std::string clientToken = DpapiUnprotect(raw.value("clientTokenEnc", ""));
        if (access.empty()) throw AppError("ACCOUNT_EXPIRED", "外置登录令牌不可用，请重新登录该账户。");
        std::string server = raw.value("server", "");
        std::string selectedId = raw.value("selectedProfileId", "");
        // Refresh to validate the session, keeping compatibility with servers that omit some optional fields.
        Json body{{"accessToken", access}, {"clientToken", clientToken}, {"requestUser", true}};
        auto res = HttpPostJson(server + "/authserver/refresh", body.dump());
        auto parsed = TryParseJson(res.body);
        if (res.ok() && parsed && parsed->contains("accessToken")) {
            access = (*parsed).value("accessToken", access);
            clientToken = parsed->contains("clientToken") ? (*parsed).value("clientToken", clientToken) : clientToken;
            raw["accessTokenEnc"] = DpapiProtect(access);
            raw["clientTokenEnc"] = DpapiProtect(clientToken);
            if (parsed->contains("selectedProfile") && (*parsed)["selectedProfile"].is_object()) {
                selectedId = (*parsed)["selectedProfile"].value("id", selectedId);
                raw["selectedProfileId"] = selectedId;
                raw["name"] = (*parsed)["selectedProfile"].value("name", raw.value("name", ""));
                raw["uuid"] = NormalizeUuid(selectedId);
            }
            if (parsed->contains("availableProfiles") && (*parsed)["availableProfiles"].is_array()) {
                Json profiles = Json::array();
                for (const auto& p : (*parsed)["availableProfiles"])
                    if (p.is_object()) profiles.push_back(Json{{"id", p.value("id", "")}, {"name", p.value("name", "")}});
                if (!profiles.empty()) raw["profiles"] = profiles;
            }
            raw["status"] = "ok";
            raw["lastUsed"] = NowIso();
            store_->AddAccount(raw, false);
        } else {
            // Some third-party servers return non-standard refresh responses; treat an auth error as expired.
            std::string message = parsed ? (*parsed).value("errorMessage", (*parsed).value("message", "")) : "";
            raw["status"] = "needsLogin";
            store_->AddAccount(raw, false);
            throw AppError("ACCOUNT_EXPIRED", "外置登录会话已过期，请重新登录该账户。" + (message.empty() ? "" : "（" + message + "）"));
        }
        Json out = raw;
        out["accessToken"] = access;
        out["clientToken"] = clientToken;
        return out;
    }
    if (type == "yggdrasil_connect") {
        std::string access = DpapiUnprotect(raw.value("accessTokenEnc", ""));
        int64_t expiresAt = raw.value("expiresAt", (int64_t)0);
        if (expiresAt > 0 && expiresAt <= NowMs() + 300000) {
            std::string refresh = DpapiUnprotect(raw.value("refreshTokenEnc", ""));
            std::string tokenEndpoint = raw.value("tokenEndpoint", "");
            std::string clientId = raw.value("clientId", "");
            bool ok = false;
            if (!refresh.empty() && !tokenEndpoint.empty() && !clientId.empty()) {
                std::string form = "grant_type=refresh_token&client_id=" + UrlEncode(clientId) + "&refresh_token=" +
                                   UrlEncode(refresh);
                auto res = HttpPostForm(tokenEndpoint, form);
                auto parsed = TryParseJson(res.body);
                if (res.ok() && parsed && parsed->contains("access_token")) {
                    access = (*parsed).value("access_token", "");
                    raw["accessTokenEnc"] = DpapiProtect(access);
                    if (parsed->contains("refresh_token")) raw["refreshTokenEnc"] = DpapiProtect((*parsed).value("refresh_token", ""));
                    raw["expiresAt"] = NowMs() + (*parsed).value("expires_in", (int64_t)86400) * 1000;
                    if (parsed->contains("id_token")) {
                        auto payload = TryParseJson(DecodeJwtPayload((*parsed).value("id_token", "")));
                        if (payload && payload->contains("selectedProfile") && (*payload)["selectedProfile"].is_object()) {
                            auto& sp = (*payload)["selectedProfile"];
                            raw["selectedProfileId"] = sp.value("id", raw.value("selectedProfileId", ""));
                            raw["name"] = sp.value("name", raw.value("name", ""));
                            raw["uuid"] = NormalizeUuid(raw.value("selectedProfileId", ""));
                        }
                    }
                    raw["status"] = "ok";
                    raw["lastUsed"] = NowIso();
                    store_->AddAccount(raw, false);
                    ok = true;
                }
            }
            if (!ok) {
                raw["status"] = "needsLogin";
                store_->AddAccount(raw, false);
                throw AppError("ACCOUNT_EXPIRED", "Yggdrasil Connect 登录已过期，请前往账户页重新授权。");
            }
        }
        if (access.empty()) {
            raw["status"] = "needsLogin";
            store_->AddAccount(raw, false);
            throw AppError("ACCOUNT_EXPIRED", "无法读取 Yggdrasil Connect 令牌，请重新授权。");
        }
        Json out = raw;
        out["accessToken"] = access;
        return out;
    }
    throw AppError("UNSUPPORTED_ACCOUNT", "不支持的账户类型：" + type);
}

bool Accounts::EnsureAuthlibInjector() {
    auto path = store_->AuthlibInjectorPath();
    if (FileExists(path) && FileSize(path) > 10000) return true;
    std::lock_guard<std::mutex> lock(injectorMutex_);
    if (FileExists(path) && FileSize(path) > 10000) return true;
    auto res = HttpGet("https://bmclapi2.bangbang93.com/mirrors/authlib-injector/artifact/latest.json",
                       {{"Accept", "application/json"}}, 20000);
    auto parsed = TryParseJson(res.body);
    if (!res.ok() || !parsed) return false;
    std::string downloadUrl = (*parsed).value("download_url", (*parsed).value("downloadUrl", ""));
    if (downloadUrl.empty()) return false;
    EnsureDir(path.parent_path());
    auto out = DownloadFile({downloadUrl}, path, "", nullptr, nullptr);
    if (out.ok) store_->Log("INFO", "accounts", "authlib-injector 已下载：" + (*parsed).value("version", "?"));
    return out.ok;
}

Json Accounts::LoadAuthlibMetadata(const std::string& server, const std::string& clientIdOverride, Json& oidcMeta,
                                   Json& apiMeta, std::string& serverName) {
    auto apiRes = HttpGet(server, {{"Accept", "application/json"}, {"User-Agent", "HiteBirthCraft/1.5.1"}}, 25000);
    auto parsedApi = TryParseJson(apiRes.body);
    if (!apiRes.ok() || !parsedApi || !parsedApi->is_object())
        throw AppError("YGG_SERVER_UNREACHABLE", "无法访问验证服务器或它不是有效的 authlib-injector API：" + server);
    apiMeta = *parsedApi;
    Json meta = apiMeta.contains("meta") && apiMeta["meta"].is_object() ? apiMeta["meta"] : Json::object();
    serverName = meta.value("serverName", QueryHost(server));
    std::string configUrl = meta.value("feature.openid_configuration_url", "");
    if (configUrl.empty() && apiMeta.contains("feature") && apiMeta["feature"].is_object())
        configUrl = apiMeta["feature"].value("openid_configuration_url", "");
    if (configUrl.empty())
        throw AppError("YGG_CONNECT_UNSUPPORTED",
                       serverName + " 未公布 Yggdrasil Connect（OpenID Connect）配置。请改用「传统外置登录」标签页输入账号密码登录。");
    auto oidcRes = HttpGet(configUrl, {{"Accept", "application/json"}}, 25000);
    auto parsedOidc = TryParseJson(oidcRes.body);
    if (!oidcRes.ok() || !parsedOidc || !parsedOidc->is_object())
        throw AppError("YGG_CONNECT_UNSUPPORTED", "无法读取 " + serverName + " 的 OpenID Connect 配置");
    oidcMeta = *parsedOidc;
    std::string deviceEndpoint = oidcMeta.value("device_authorization_endpoint", "");
    std::string tokenEndpoint = oidcMeta.value("token_endpoint", "");
    if (deviceEndpoint.empty() || tokenEndpoint.empty())
        throw AppError("YGG_CONNECT_UNSUPPORTED", serverName + " 的验证服务器未提供设备授权端点，无法使用 Yggdrasil Connect");
    // Validate advertised Yggdrasil Connect scopes.
    bool select = false, join = false, openid = false, offline = false;
    for (const auto& s : oidcMeta.value("scopes_supported", Json::array())) {
        if (!s.is_string()) continue;
        if (s == "Yggdrasil.PlayerProfiles.Select") select = true;
        else if (s == "Yggdrasil.Server.Join") join = true;
        else if (s == "openid") openid = true;
        else if (s == "offline_access") offline = true;
    }
    if (!openid || !select || !join)
        throw AppError("YGG_CONNECT_UNSUPPORTED", serverName + " 公布的 OIDC 能力不包含完整的 Yggdrasil Connect 权限范围");
    std::string clientId = Trim(clientIdOverride.empty() ? oidcMeta.value("shared_client_id", "") : clientIdOverride);
    if (clientId.empty()) clientId = BuiltInYggClientId(QueryHost(server));
    if (clientId.empty())
        throw AppError("YGG_CLIENT_ID_REQUIRED",
                       serverName + " 没有公布 shared_client_id，也不在启动器内置的 PCL CE 同款客户端列表（LittleSkin 已内置）中。请展开高级选项填写该服务器注册的 OAuth Client ID，或改用「传统外置登录」标签页。",
                       {{"serverName", serverName}, {"supportsConnect", true}});
    return Json{{"deviceEndpoint", deviceEndpoint}, {"tokenEndpoint", tokenEndpoint}, {"clientId", clientId},
                {"issuer", oidcMeta.value("issuer", "")}, {"hasOfflineAccess", offline}, {"serverName", serverName}};
}

Json Accounts::YggConnectStart(const std::string& rawServer, const std::string& clientIdOverride) {
    std::string server = NormalizeServerUrl(rawServer);
    if (server.empty()) throw AppError("INVALID_PARAMS", "请填写验证服务器地址");
    Json oidcMeta, apiMeta;
    std::string serverName;
    auto info = LoadAuthlibMetadata(server, Trim(clientIdOverride), oidcMeta, apiMeta, serverName);
    std::string scopes = "openid Yggdrasil.PlayerProfiles.Select Yggdrasil.Server.Join";
    if (info.value("hasOfflineAccess", false)) scopes += " offline_access";
    std::string form = "client_id=" + UrlEncode(info.value("clientId", "")) + "&scope=" + UrlEncode(scopes);
    auto res = HttpPostForm(info.value("deviceEndpoint", ""), form);
    auto parsed = TryParseJson(res.body);
    if (!res.ok() || !parsed || !parsed->contains("device_code")) {
        std::string err = parsed ? ExtractOidcError(*parsed, &res) : (res.error.empty() ? "HTTP " + std::to_string(res.status) : res.error);
        throw AppError("YGG_CONNECT_START_FAILED", "无法启动 Yggdrasil Connect 设备授权：" + err);
    }
    auto flow = std::make_shared<Flow>();
    flow->id = "flow-" + NewId(6);
    flow->provider = "ygg_connect";
    flow->server = server;
    flow->serverName = serverName;
    flow->clientId = info.value("clientId", "");
    flow->tokenEndpoint = info.value("tokenEndpoint", "");
    flow->issuer = info.value("issuer", "");
    flow->deviceCode = parsed->value("device_code", "");
    flow->userCode = parsed->value("user_code", "");
    flow->verificationUri = parsed->value("verification_uri_complete", parsed->value("verification_uri", ""));
    flow->intervalSec = std::max(2, parsed->value("interval", 5));
    flow->expiresIn = parsed->value("expires_in", 600);
    flow->createdAtMs = NowMs();
    {
        std::lock_guard<std::mutex> lock(flowsMutex_);
        flows_[flow->id] = flow;
    }
    flow->worker = std::thread([this, flow] { PollYggConnect(flow); });
    return Json{{"flowId", flow->id}, {"userCode", flow->userCode}, {"verificationUri", flow->verificationUri},
                {"verificationUriComplete", flow->verificationUri}, {"expiresIn", flow->expiresIn},
                {"interval", flow->intervalSec}, {"serverName", serverName},
                {"message", parsed->value("message", "")}};
}

void Accounts::PollYggConnect(std::shared_ptr<Flow> flow) {
    int interval = flow->intervalSec;
    auto deadline = NowMs() + (int64_t)flow->expiresIn * 1000;
    while (true) {
        if (SleepInterruptible(flow, interval)) {
            bool cancelled;
            {
                std::lock_guard<std::mutex> lock(flow->mutex);
                cancelled = flow->cancelRequested;
            }
            FinishFlow(flow, cancelled ? "cancelled" : "error", cancelled ? "" : "登录已取消");
            return;
        }
        std::string form = "grant_type=" + UrlEncode("urn:ietf:params:oauth:grant-type:device_code") +
                           "&device_code=" + UrlEncode(flow->deviceCode) + "&client_id=" + UrlEncode(flow->clientId);
        auto res = HttpPostForm(flow->tokenEndpoint, form);
        auto parsed = TryParseJson(res.body);
        if (parsed && parsed->contains("access_token")) {
            try {
                auto account = CompleteYggConnect(flow, *parsed);
                {
                    std::lock_guard<std::mutex> lock(flow->mutex);
                    flow->account = account;
                }
                EnsureAuthlibInjector();
                FinishFlow(flow, "success", "");
            } catch (const std::exception& e) {
                FinishFlow(flow, "error", e.what());
            }
            return;
        }
        std::string error = parsed ? (*parsed).value("error", "") : "";
        std::string desc = parsed ? ExtractOidcError(*parsed, &res) : (res.error.empty() ? "HTTP " + std::to_string(res.status) : res.error);
        if (error == "authorization_pending") {
            if (NowMs() > deadline) {
                FinishFlow(flow, "expired", "设备授权已过期，请重新发起登录");
                return;
            }
            continue;
        }
        if (error == "slow_down") {
            interval += 5;
            continue;
        }
        if (error == "expired_token") {
            FinishFlow(flow, "expired", "设备授权已过期，请重新发起登录");
            return;
        }
        if (error == "access_denied") {
            FinishFlow(flow, "error", "用户拒绝了授权");
            return;
        }
        FinishFlow(flow, "error", "Yggdrasil Connect 授权失败：" + desc);
        return;
    }
}

Json Accounts::CompleteYggConnect(const std::shared_ptr<Flow>& flow, const Json& tokenData) {
    std::string access = tokenData.value("access_token", "");
    std::string refresh = tokenData.value("refresh_token", "");
    std::string idToken = tokenData.value("id_token", "");
    if (access.empty()) throw AppError("YGG_TOKEN_FAILED", "验证服务器没有返回访问令牌");
    auto payloadText = DecodeJwtPayload(idToken);
    auto payloadOpt = TryParseJson(payloadText);
    if (!payloadOpt) throw AppError("YGG_TOKEN_FAILED", "无法解析 Yggdrasil Connect 返回的 ID 令牌");
    const Json& payload = *payloadOpt;
    // Validate the OIDC claims we can verify without a JOSE library. TLS protects transport;
    // signature verification is intentionally left to the authlib-injector server on join.
    if (payload.contains("iss") && payload["iss"].is_string() && !flow->issuer.empty() &&
        payload.value("iss", "") != flow->issuer)
        throw AppError("YGG_TOKEN_FAILED", "ID 令牌的签发者与 OIDC 元数据不一致，已拒绝登录");
    if (payload.contains("aud")) {
        bool audOk = false;
        if (payload["aud"].is_string()) audOk = payload["aud"].get<std::string>() == flow->clientId;
        else if (payload["aud"].is_array())
            for (const auto& a : payload["aud"])
                if (a.is_string() && a.get<std::string>() == flow->clientId) audOk = true;
        if (!audOk) throw AppError("YGG_TOKEN_FAILED", "ID 令牌的受众与客户端 ID 不一致，已拒绝登录");
    }
    if (payload.contains("exp") && payload["exp"].is_number() && payload["exp"].get<int64_t>() < UnixSeconds())
        throw AppError("YGG_TOKEN_FAILED", "ID 令牌已过期，请重新授权");
    if (!payload.contains("selectedProfile") || !payload["selectedProfile"].is_object())
        throw AppError("YGG_TOKEN_FAILED", "验证服务器未在 ID 令牌中返回选定角色（selectedProfile）");
    const auto& sp = payload["selectedProfile"];
    std::string profileId = sp.value("id", "");
    std::string profileName = sp.value("name", "");
    if (profileId.empty() || profileName.empty())
        throw AppError("YGG_TOKEN_FAILED", "验证服务器返回的角色信息不完整");
    std::string existingId;
    for (const auto& a : store_->Accounts()) {
        if (a.value("type", "") == "yggdrasil_connect" && a.value("server", "") == flow->server &&
            a.value("selectedProfileId", "") == profileId) {
            existingId = a.value("id", "");
            break;
        }
    }
    Json existing = existingId.empty() ? Json() : store_->FindAccount(existingId).value_or(Json());
    int64_t expiresIn = tokenData.value("expires_in", (int64_t)86400);
    Json account{{"id", existingId.empty() ? Store::NewAccountId() : existingId},
                 {"type", "yggdrasil_connect"}, {"name", profileName}, {"uuid", NormalizeUuid(profileId)},
                 {"server", flow->server}, {"serverName", flow->serverName}, {"issuer", flow->issuer},
                 {"tokenEndpoint", flow->tokenEndpoint}, {"clientId", flow->clientId},
                 {"selectedProfileId", profileId},
                 {"profiles", Json::array({Json{{"id", profileId}, {"name", profileName}}})},
                 {"email", existing.value("email", "")},
                 {"createdAt", existing.contains("createdAt") ? existing["createdAt"] : Json(NowIso())},
                 {"lastUsed", NowIso()}, {"status", "ok"}, {"hasToken", true},
                 {"expiresAt", NowMs() + expiresIn * 1000},
                 {"accessTokenEnc", DpapiProtect(access)}, {"refreshTokenEnc", DpapiProtect(refresh)}};
    store_->AddAccount(account, true);
    return account;
}

Json Accounts::AddOrUpdateYggAccount(const Json& profile, const Json& authResponse, const std::string& server,
                                      const std::string& serverName, const std::string& email,
                                      const std::string& clientToken, const std::string& existingId) {
    std::string profileId = profile.value("id", "");
    std::string profileName = profile.value("name", "");
    if (profileId.empty() || profileName.empty()) throw AppError("YGG_LOGIN_FAILED", "所选角色信息不完整");
    std::string id = existingId;
    Json existing;
    if (id.empty()) {
        for (const auto& a : store_->Accounts()) {
            if (a.value("type", "") == "yggdrasil" && a.value("server", "") == server &&
                a.value("selectedProfileId", "") == profileId) {
                id = a.value("id", "");
                existing = a;
                break;
            }
        }
    } else {
        existing = store_->FindAccount(id).value_or(Json());
    }
    Json profiles = Json::array();
    if (authResponse.contains("availableProfiles") && authResponse["availableProfiles"].is_array()) {
        for (const auto& p : authResponse["availableProfiles"])
            if (p.is_object()) profiles.push_back(Json{{"id", p.value("id", "")}, {"name", p.value("name", "")}});
    }
    if (profiles.empty()) profiles.push_back(Json{{"id", profileId}, {"name", profileName}});
    std::string access = authResponse.value("accessToken", "");
    std::string token = authResponse.value("clientToken", clientToken);
    Json account{{"id", id.empty() ? Store::NewAccountId() : id},
                 {"type", "yggdrasil"}, {"name", profileName}, {"uuid", NormalizeUuid(profileId)},
                 {"server", server}, {"serverName", serverName}, {"email", email},
                 {"selectedProfileId", profileId}, {"profiles", profiles},
                 {"createdAt", existing.contains("createdAt") ? existing["createdAt"] : Json(NowIso())},
                 {"lastUsed", NowIso()}, {"status", "ok"}, {"hasToken", true},
                 {"accessTokenEnc", DpapiProtect(access)}, {"clientTokenEnc", DpapiProtect(token)}};
    store_->AddAccount(account, true);
    EnsureAuthlibInjector();
    return account;
}

Json Accounts::YggLogin(const Json& params) {
    std::string server = NormalizeServerUrl(params.value("server", ""));
    std::string email = Trim(params.value("email", ""));
    std::string password = params.value("password", "");
    std::string requestedProfile = params.value("profileId", "");
    if (server.empty() || email.empty() || password.empty())
        throw AppError("INVALID_PARAMS", "请填写验证服务器、邮箱/用户名和密码");
    // Fetch API metadata for a friendly server name. Failure here shouldn't block a valid auth server.
    std::string serverName = QueryHost(server);
    auto metaRes = HttpGet(server, {{"Accept", "application/json"}}, 15000);
    auto metaJson = TryParseJson(metaRes.body);
    if (metaRes.ok() && metaJson && metaJson->is_object() && metaJson->contains("meta"))
        serverName = (*metaJson)["meta"].value("serverName", serverName);
    std::string clientToken = GuidString(false);
    Json body{{"agent", {{"name", "Minecraft"}, {"version", 1}}}, {"username", email}, {"password", password},
              {"requestUser", true}, {"clientToken", clientToken}};
    auto res = HttpPostJson(server + "/authserver/authenticate", body.dump());
    auto parsed = TryParseJson(res.body);
    if (!res.ok() || !parsed || !parsed->contains("accessToken")) {
        std::string message = parsed ? (*parsed).value("errorMessage", (*parsed).value("message", (*parsed).value("error", ""))) : "";
        if (message.empty()) message = res.error.empty() ? "HTTP " + std::to_string(res.status) : res.error;
        throw AppError("YGG_LOGIN_FAILED", "外置登录失败：" + message);
    }
    Json auth = *parsed;
    Json profiles = Json::array();
    for (const auto& p : auth.value("availableProfiles", Json::array()))
        if (p.is_object()) profiles.push_back(Json{{"id", p.value("id", "")}, {"name", p.value("name", "")}});
    if (profiles.empty() && auth.contains("selectedProfile") && auth["selectedProfile"].is_object()) {
        const auto& p = auth["selectedProfile"];
        profiles.push_back(Json{{"id", p.value("id", "")}, {"name", p.value("name", "")}});
    }
    if (profiles.empty()) throw AppError("YGG_LOGIN_FAILED", "该账户下没有可用的 Minecraft 角色");
    auto chooseProfile = [&](const std::string& wanted) -> Json {
        for (const auto& p : profiles)
            if (p.value("id", "") == wanted) return p;
        return Json();
    };
    Json chosen = chooseProfile(requestedProfile);
    if (chosen.is_null() && auth.contains("selectedProfile") && auth["selectedProfile"].is_object()) {
        chosen = chooseProfile(auth["selectedProfile"].value("id", ""));
    }
    if (chosen.is_null() && profiles.size() == 1) chosen = profiles[0];
    if (chosen.is_null()) {
        // Multi-profile account: let the user choose via accounts.yggSelect.
        auto flow = std::make_shared<Flow>();
        flow->id = "flow-" + NewId(6);
        flow->provider = "ygg_login";
        flow->server = server;
        flow->serverName = serverName;
        flow->email = email;
        flow->clientToken = auth.value("clientToken", clientToken);
        flow->pendingResponse = auth;
        flow->status = "pending";
        {
            std::lock_guard<std::mutex> lock(flowsMutex_);
            flows_[flow->id] = flow;
        }
        return Json{{"needsProfile", true}, {"flowId", flow->id}, {"profiles", profiles}, {"serverName", serverName}};
    }
    auto account = AddOrUpdateYggAccount(chosen, auth, server, serverName, email, clientToken);
    return Json{{"account", PublicAccount(account)}, {"accounts", PublicAccounts(store_)},
                {"activeAccountId", store_->ActiveAccountId()}, {"serverName", serverName}};
}

Json Accounts::YggSelect(const std::string& flowId, const std::string& profileId) {
    auto flow = GetFlow(flowId);
    if (!flow || flow->provider != "ygg_login") throw AppError("FLOW_NOT_FOUND", "角色选择会话不存在或已过期");
    if (flow->status != "pending") throw AppError("FLOW_FINISHED", "该登录会话已结束，请重新登录");
    Json profiles = Json::array();
    for (const auto& p : flow->pendingResponse.value("availableProfiles", Json::array()))
        if (p.is_object()) profiles.push_back(Json{{"id", p.value("id", "")}, {"name", p.value("name", "")}});
    Json chosen;
    for (const auto& p : profiles)
        if (p.value("id", "") == profileId) chosen = p;
    if (chosen.is_null()) throw AppError("PROFILE_NOT_FOUND", "所选角色不存在");
    auto account = AddOrUpdateYggAccount(chosen, flow->pendingResponse, flow->server, flow->serverName, flow->email, flow->clientToken);
    {
        std::lock_guard<std::mutex> lock(flow->mutex);
        flow->status = "success";
        flow->account = account;
        flow->finished = true;
    }
    return Json{{"account", PublicAccount(account)}, {"accounts", PublicAccounts(store_)},
                {"activeAccountId", store_->ActiveAccountId()}, {"serverName", flow->serverName}};
}

void Accounts::CancelFlow(const std::string& flowId) {
    auto flow = GetFlow(flowId);
    if (!flow) return;
    {
        std::lock_guard<std::mutex> lock(flow->mutex);
        flow->cancelRequested = true;
        flow->cv.notify_all();
    }
}

} // namespace hbc

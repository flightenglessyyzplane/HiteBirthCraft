#include "friends.hpp"
#include "http.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <set>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

namespace hbc {

namespace {

struct WsaGuard {
    WsaGuard() {
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
    }
    ~WsaGuard() { WSACleanup(); }
};

void EnsureWsa() {
    static WsaGuard guard;
    (void)guard;
}

} // namespace

Friends::Friends(std::shared_ptr<Store> store) : store_(std::move(store)) {}

std::vector<std::pair<std::string, std::string>> Friends::LocalInterfaces() const {
    std::vector<std::pair<std::string, std::string>> result;
    ULONG size = 15000;
    std::vector<uint8_t> buffer(size);
    auto* addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    ULONG ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                     nullptr, addresses, &size);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                   nullptr, addresses, &size);
    }
    if (ret == NO_ERROR) {
        for (auto* a = addresses; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp) continue;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
                auto* sin = reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr);
                char ip[INET_ADDRSTRLEN]{};
                inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip));
                std::string s(ip);
                if (s.rfind("169.254.", 0) == 0) continue;
                auto name = Utf8(a->FriendlyName);
                bool exists = false;
                for (const auto& [n, addr] : result)
                    if (addr == s) exists = true;
                if (!exists) result.push_back({name, s});
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        bool aPriv = a.second.rfind("192.168.", 0) == 0 || a.second.rfind("10.", 0) == 0 || a.second.rfind("172.", 0) == 0;
        bool bPriv = b.second.rfind("192.168.", 0) == 0 || b.second.rfind("10.", 0) == 0 || b.second.rfind("172.", 0) == 0;
        return aPriv > bPriv;
    });
    return result;
}

Json Friends::Scan(int timeoutMs) {
    EnsureWsa();
    timeoutMs = std::clamp(timeoutMs, 500, 8000);
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) throw AppError("NETWORK_ERROR", "无法创建局域网扫描套接字");
    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(4445);
    Json rooms = Json::array();
    if (bind(sock, (sockaddr*)&addr, sizeof(addr)) == 0) {
        u_long nonblocking = 1;
        ioctlsocket(sock, FIONBIO, &nonblocking);
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        std::set<std::string> seen;
        while (std::chrono::steady_clock::now() < deadline) {
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(sock, &readSet);
            timeval tv{0, 100000};
            int ready = select(0, &readSet, nullptr, nullptr, &tv);
            if (ready <= 0) continue;
            char buffer[4096];
            sockaddr_in from{};
            int fromLen = sizeof(from);
            int got = recvfrom(sock, buffer, sizeof(buffer) - 1, 0, (sockaddr*)&from, &fromLen);
            if (got <= 0) continue;
            buffer[got] = '\0';
            std::string message(buffer);
            std::string motd, ad;
            auto m1 = message.find("[MOTD]");
            auto m2 = message.find("[/MOTD]");
            if (m1 != std::string::npos && m2 != std::string::npos && m2 > m1) motd = message.substr(m1 + 6, m2 - m1 - 6);
            auto a1 = message.find("[AD]");
            auto a2 = message.find("[/AD]");
            if (a1 == std::string::npos || a2 == std::string::npos || a2 <= a1) continue;
            ad = message.substr(a1 + 4, a2 - a1 - 4);
            int port = 0;
            try {
                port = std::stoi(ad);
            } catch (...) {
                continue;
            }
            if (port <= 0 || port > 65535) continue;
            char ip[INET_ADDRSTRLEN]{};
            inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
            std::string host(ip);
            std::string address = host + ":" + std::to_string(port);
            if (!seen.insert(address).second) continue;
            rooms.push_back(Json{{"motd", motd}, {"port", port}, {"address", address}, {"host", host},
                                 {"version", ""}, {"playerCount", 0}});
        }
    }
    closesocket(sock);
    Json interfaces = Json::array();
    for (const auto& [name, ip] : LocalInterfaces())
        interfaces.push_back(Json{{"name", name}, {"address", ip}});
    return Json{{"rooms", rooms}, {"interfaces", interfaces}};
}

std::string Friends::EncodeRoomCode(const std::string& host, int port) {
    Json payload{{"v", 1}, {"host", host}, {"port", port}, {"ts", UnixSeconds()}};
    return "HBC1-" + Base64UrlEncode(payload.dump());
}

std::pair<std::string, int> Friends::DecodeRoomCode(const std::string& rawCode) {
    std::string code = Trim(rawCode);
    // Users sometimes paste codes with spaces/newlines inserted by chat apps.
    code.erase(std::remove_if(code.begin(), code.end(), [](unsigned char c) { return std::isspace(c); }), code.end());
    if (!StartsWith(ToUpper(code), "HBC1-")) throw AppError("INVALID_ROOM_CODE", "房间码格式不正确，应以 HBC1- 开头");
    auto decoded = Base64UrlDecode(code.substr(5));
    if (!decoded) throw AppError("INVALID_ROOM_CODE", "房间码已损坏，无法解码");
    try {
        Json payload = Json::parse(*decoded);
        std::string host = Trim(payload.value("host", ""));
        int port = payload.value("port", 0);
        if (host.empty() || host.find_first_of(" \r\n/\\") != std::string::npos || port <= 0 || port > 65535)
            throw AppError("INVALID_ROOM_CODE", "房间码中的地址或端口无效");
        return {host, port};
    } catch (const AppError&) {
        throw;
    } catch (...) {
        throw AppError("INVALID_ROOM_CODE", "房间码内容无效");
    }
}

Json Friends::CreateRoom(int port, const std::string& hostOverride) {
    if (port <= 0 || port > 65535) throw AppError("INVALID_PORT", "端口必须在 1–65535 之间");
    auto interfaces = LocalInterfaces();
    std::string host = Trim(hostOverride);
    if (host.empty()) {
        for (const auto& [name, ip] : interfaces) {
            if (ip.rfind("127.", 0) != 0) {
                host = ip;
                break;
            }
        }
        if (host.empty()) host = "127.0.0.1";
    }
    if (host.find_first_of(" \r\n/\\") != std::string::npos) throw AppError("INVALID_PARAMS", "主机地址格式无效");
    std::string code = EncodeRoomCode(host, port);
    std::string message = "房间码已生成。同一局域网的朋友可以直接加入；跨网络联机需要把 host 填为公网 IP/端口映射地址，或使用 FRP 等内网穿透工具。游戏内请先打开「对局域网开放」并填写相同端口。";
    return Json{{"code", code}, {"address", host + ":" + std::to_string(port)}, {"port", port}, {"localAddress", host},
                {"message", message}, {"room", Json{{"code", code}, {"address", host}, {"port", port}, {"createdAt", NowIso()}}}};
}

Json Friends::JoinRoom(const std::string& code, const std::string& instanceId) {
    auto [host, port] = DecodeRoomCode(code);
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "请先选择一个目标实例");
    std::string address = host + ":" + std::to_string(port);
    inst["quickJoin"] = address;
    auto saved = store_->SaveInstance(inst);
    return Json{{"address", address}, {"port", port}, {"instanceId", instanceId}, {"instance", saved}};
}

Json Friends::Add(const std::string& rawName, const std::string& rawAddress, const std::string& note) {
    auto name = Trim(rawName);
    auto address = Trim(rawAddress);
    if (name.empty()) throw AppError("INVALID_PARAMS", "请填写好友名称");
    if (address.empty()) throw AppError("INVALID_PARAMS", "请填写好友地址（主机:端口）");
    auto friends = store_->Friends();
    Json entry{{"id", "friend-" + NewId(5)}, {"name", name}, {"address", address}, {"note", note}, {"createdAt", NowIso()}};
    friends.push_back(entry);
    store_->SetFriends(friends);
    return Json{{"friends", friends}};
}

Json Friends::Remove(const std::string& id) {
    auto current = store_->Friends();
    Json kept = Json::array();
    for (const auto& f : current)
        if (f.value("id", "") != id) kept.push_back(f);
    store_->SetFriends(kept);
    return Json{{"friends", kept}};
}

std::pair<std::string, int> Friends::ParseAddress(const std::string& raw, int defaultPort) {
    std::string address = Trim(raw);
    std::string host = address;
    int port = defaultPort;
    // IPv6 literals are not needed for Minecraft's common LAN use; support host:port.
    auto colon = address.rfind(':');
    if (colon != std::string::npos && colon > 0 && address.find(':') == colon) {
        host = address.substr(0, colon);
        try {
            port = std::stoi(address.substr(colon + 1));
        } catch (...) {
            port = 0;
        }
    }
    if (host.empty() || port <= 0 || port > 65535) throw AppError("INVALID_ADDRESS", "地址格式应为 主机:端口，例如 192.168.1.5:25565");
    return {host, port};
}

Json Friends::Ping(const std::string& rawAddress) {
    EnsureWsa();
    auto [host, port] = ParseAddress(rawAddress);
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    auto portText = std::to_string(port);
    if (getaddrinfo(host.c_str(), portText.c_str(), &hints, &result) != 0 || !result)
        return Json{{"online", false}, {"latencyMs", 0}, {"error", "无法解析主机名"}};
    SOCKET sock = socket(result->ai_family, result->ai_socktype, result->ai_protocol);
    if (sock == INVALID_SOCKET) {
        freeaddrinfo(result);
        return Json{{"online", false}, {"latencyMs", 0}, {"error", "无法创建套接字"}};
    }
    u_long nonblocking = 1;
    ioctlsocket(sock, FIONBIO, &nonblocking);
    auto start = std::chrono::steady_clock::now();
    int rc = connect(sock, result->ai_addr, (int)result->ai_addrlen);
    freeaddrinfo(result);
    bool online = false;
    int err = 0;
    if (rc == 0) {
        online = true;
    } else {
        err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK) {
            fd_set writeSet, exceptSet;
            FD_ZERO(&writeSet);
            FD_ZERO(&exceptSet);
            FD_SET(sock, &writeSet);
            FD_SET(sock, &exceptSet);
            timeval tv{1, 500000};
            int ready = select(0, nullptr, &writeSet, &exceptSet, &tv);
            if (ready > 0 && FD_ISSET(sock, &writeSet)) {
                int soError = 0;
                int len = sizeof(soError);
                getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&soError, &len);
                online = soError == 0;
                err = soError;
            } else if (ready == 0) {
                err = WSAETIMEDOUT;
            }
        }
    }
    closesocket(sock);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    if (!online) {
        std::string error = err == WSAETIMEDOUT ? "连接超时" : (err == WSAECONNREFUSED ? "连接被拒绝（主机在线但端口未开放）" : "无法连接");
        return Json{{"online", false}, {"latencyMs", (int)ms}, {"error", error}};
    }
    return Json{{"online", true}, {"latencyMs", (int)ms}};
}

} // namespace hbc

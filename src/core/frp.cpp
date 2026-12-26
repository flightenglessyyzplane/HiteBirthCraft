#include "frp.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <algorithm>

namespace hbc {
namespace {

const std::string& Text(const Json& p, const char* key) {
    auto it = p.find(key);
    if (it == p.end() || !it->is_string()) throw AppError("FRP_INPUT", "请填写完整的 FRP 配置");
    return it->get_ref<const std::string&>();
}

int Port(const Json& p, const char* key) {
    auto it = p.find(key);
    if (it == p.end() || !it->is_number_integer() || *it < 1 || *it > 65535)
        throw AppError("FRP_PORT", "端口须为 1 至 65535 的整数");
    return it->get<int>();
}

bool ValidHost(const std::string& host) {
    if (host.empty() || host.size() > 253 || host.front() == '.' || host.back() == '.') return false;
    if (host.find_first_not_of("0123456789.") == std::string::npos) {
        IN_ADDR ip{};
        return InetPtonA(AF_INET, host.c_str(), &ip) == 1;
    }
    for (auto& label : Split(host, '.', false)) {
        if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-' ||
            label.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-") != std::string::npos)
            return false;
    }
    return true;
}

fs::path Client(const std::string& path) {
    auto exe = U8Path(path);
    std::error_code ec;
    if (path.find_first_of("\"\r\n") != std::string::npos || path.find('\0') != std::string::npos ||
        !exe.is_absolute() || exe.root_name().native().size() != 2 ||
        !IEquals(PathUtf8(exe.filename()), "frpc.exe") || !fs::is_regular_file(exe, ec) ||
        GetDriveTypeW(exe.root_path().c_str()) == DRIVE_REMOTE ||
        (GetFileAttributesW(exe.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
        throw AppError("FRP_CLIENT", "请选择本机安装的官方 frpc.exe");
    return exe;
}

// Check the actual listener, not just the configured port. Java also uses dual-stack sockets.
bool OwnsListener(DWORD pid, int port) {
    if (!pid || port < 1 || port > 65535) return false;
    std::vector<BYTE> buf(16384);
    for (ULONG family : {AF_INET, AF_INET6}) {
        DWORD size = static_cast<DWORD>(buf.size());
        auto query = [&] { return GetExtendedTcpTable(buf.data(), &size, FALSE, family, TCP_TABLE_OWNER_PID_LISTENER, 0); };
        auto result = query();
        if (result == ERROR_INSUFFICIENT_BUFFER) {
            buf.resize(size);
            result = query();
        }
        if (result != NO_ERROR) return false;
        bool found = false;
        if (family == AF_INET) {
            auto table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buf.data());
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& row = table->table[i];
                if (ntohs(static_cast<u_short>(row.dwLocalPort)) != port ||
                    (row.dwLocalAddr != 0 && row.dwLocalAddr != htonl(INADDR_LOOPBACK))) continue;
                if (row.dwOwningPid != pid) return false;
                found = true;
            }
        } else {
            auto table = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(buf.data());
            constexpr BYTE mappedLoopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 255, 127, 0, 0, 1};
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& row = table->table[i];
                if (ntohs(static_cast<u_short>(row.dwLocalPort)) != port) continue;
                auto addr = row.ucLocalAddr;
                if (!std::all_of(addr, addr + 16, [](BYTE b) { return b == 0; }) &&
                    !std::equal(addr, addr + 16, mappedLoopback)) continue;
                if (row.dwOwningPid != pid) return false;
                found = true;
            }
        }
        if (found) return true;
    }
    return false;
}

std::wstring Environment(const std::string& token) {
    // FRP renders before parsing TOML. Keep the substitution inside one literal string.
    if (token.empty() || token.size() > 512 || std::any_of(token.begin(), token.end(), [](unsigned char c) {
            return c < 33 || c > 126 || c == '\'';
        })) throw AppError("FRP_TOKEN", "Token 须为 1–512 个可见 ASCII 字符，不能含空格或单引号");
    wchar_t windows[MAX_PATH]{};
    auto len = GetWindowsDirectoryW(windows, MAX_PATH);
    if (!len || len >= MAX_PATH) throw AppError("FRP_ENV", "无法创建 frpc 运行环境");
    std::wstring env;
    env.reserve(40 + token.size() + len);
    env.append(L"HBC_FRP_TOKEN=").append(token.begin(), token.end());
    env.push_back(0);
    env.append(L"SystemRoot=").append(windows);
    env.push_back(0); // basic_string supplies the second terminator.
    return env;
}

} // namespace

struct FrpManager::Tunnel {
    HANDLE process = nullptr, job = nullptr, file = INVALID_HANDLE_VALUE;
    fs::path config;
    std::string address;
    std::optional<DWORD> exitCode;

    void Close() noexcept {
        if (job) { CloseHandle(job); job = nullptr; }
        if (process) {
            WaitForSingleObject(process, 2000);
            CloseHandle(process);
            process = nullptr;
        }
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
            file = INVALID_HANDLE_VALUE;
            DeleteFileW(config.c_str());
        }
    }
    ~Tunnel() { Close(); }

    bool Running() {
        if (!process) return false;
        if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT) return true;
        DWORD code = 0;
        if (GetExitCodeProcess(process, &code)) exitCode = code;
        Close();
        return false;
    }

    void Launch(const fs::path& exe, const std::string& content, const std::string& token) {
        file = CreateFileW(config.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        DWORD written = 0;
        if (file == INVALID_HANDLE_VALUE || !WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) || written != content.size())
            throw AppError("FRP_CONFIG", "无法创建临时 FRP 配置");
        job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            throw AppError("FRP_JOB", "无法创建可自动清理的 frpc 进程组");
        auto cmd = Wide(JoinWindowsArgs({PathUtf8(exe), "-c", PathUtf8(config)}));
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES; // no inherited console or log handles
        PROCESS_INFORMATION pi{};
        auto dir = exe.parent_path();
        auto env = Environment(token);
        BOOL created = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, env.data(), dir.c_str(), &si, &pi);
        SecureZeroMemory(env.data(), env.size() * sizeof(wchar_t));
        if (!created) throw AppError("FRP_START", "无法启动 frpc，请检查可执行文件和权限");
        process = pi.hProcess;
        bool ready = AssignProcessToJobObject(job, process) && ResumeThread(pi.hThread) != DWORD(-1);
        CloseHandle(pi.hThread);
        if (!ready) {
            TerminateProcess(process, 1);
            throw AppError("FRP_JOB", "无法监管 frpc，已取消启动");
        }
    }
};

FrpManager::FrpManager(fs::path dataDir) : root_(fs::absolute(dataDir / "frp")) {}
FrpManager::~FrpManager() = default;

void FrpManager::Stop(const std::string& id) {
    std::lock_guard lock(mutex_);
    tunnels_.erase(id);
}

Json FrpManager::Call(const std::string& id, int port, const Json& p, DWORD serverPid) {
    std::lock_guard lock(mutex_);
    const auto& action = Text(p, "action");
    if (action == "stop") tunnels_.erase(id);
    else if (action == "start") {
        for (const auto& [key, value] : p.items()) {
            if (key != "action" && key != "id" && key != "frpcPath" && key != "host" &&
                key != "serverPort" && key != "remotePort" && key != "token")
                throw AppError("FRP_INPUT", "不支持自定义 FRP 参数");
        }
        auto old = tunnels_.find(id);
        if (old != tunnels_.end() && old->second->Running()) throw AppError("FRP_BUSY", "请先停止现有映射");
        const auto& host = Text(p, "host");
        if (!ValidHost(host)) throw AppError("FRP_HOST", "请填写 frps 域名或 IPv4 地址，不含协议或端口");
        auto control = std::to_string(Port(p, "serverPort"));
        auto remote = std::to_string(Port(p, "remotePort"));
        auto exe = Client(Text(p, "frpcPath"));
        if (!OwnsListener(serverPid, port)) throw AppError("FRP_LISTENER", "无法确认本服正在监听本地游戏端口，请等待开服完成");
        if (!EnsureDir(root_)) throw AppError("FRP_CONFIG", "无法创建 FRP 目录");
        auto tunnel = std::make_unique<Tunnel>();
        auto name = "hbc-mc-" + RandomHex(12);
        tunnel->address = host + ":" + remote;
        tunnel->config = root_ / (name + ".toml");
        tunnel->Launch(exe, "serverAddr = \"" + host + "\"\nserverPort = " + control +
            "\nloginFailExit = true\ntransport.tls.enable = true\nauth.method = \"token\"\n"
            "auth.token = '{{ .Envs.HBC_FRP_TOKEN }}'\nlog.to = \"console\"\n"
            "[[proxies]]\nname = \"" + name + "\"\ntype = \"tcp\"\nlocalIP = \"127.0.0.1\"\nlocalPort = " +
            std::to_string(port) + "\nremotePort = " + remote + "\n", Text(p, "token"));
        tunnels_[id] = std::move(tunnel);
    } else if (action != "status") throw AppError("FRP_ACTION", "未知 FRP 操作");
    Json result = {{"running", false}, {"address", ""}};
    if (auto it = tunnels_.find(id); it != tunnels_.end()) {
        auto& tunnel = *it->second;
        if (tunnel.Running()) result = {{"running", true}, {"address", tunnel.address}};
        else if (tunnel.exitCode) result["exitCode"] = *tunnel.exitCode;
    }
    return result;
}

} // namespace hbc

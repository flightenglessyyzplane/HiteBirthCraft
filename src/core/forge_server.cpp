#include "forge_server.hpp"
#include "crypto.hpp"
#include "tasks.hpp"

#include <winhttp.h>
#include <algorithm>
#include <chrono>
#include <memory>

namespace hbc {
namespace {

using Clock = std::chrono::steady_clock;
using Internet = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
constexpr auto forgeRepo = L"maven.minecraftforge.net";
constexpr auto neoRepo = L"maven.neoforged.net";
constexpr auto forgePath = "/net/minecraftforge/forge/";
constexpr auto neoPath = "/releases/net/neoforged/neoforge/";

[[noreturn]] void WindowsFailure(const char* what, DWORD error = GetLastError()) {
    throw AppError("FORGE_INSTALL_FAILED", std::string(what) + ": " + Utf8(Win32ErrorText(error)));
}

// Installer bytes and the digest authorizing execution must both come directly
// from official HTTPS endpoints. The general downloader also follows redirects.
std::string Fetch(const wchar_t* host, const std::string& path, size_t limit, TaskContext& ctx) {
    ctx.ThrowIfCancelled();
    const auto deadline = Clock::now() + std::chrono::minutes(3);
    Internet session(WinHttpOpen(L"HiteBirthCraft/1.3", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                 nullptr, nullptr, 0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 10000, 10000, 15000, 15000))
        WindowsFailure("无法初始化官方仓库连接");
    Internet connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
    if (!connection) WindowsFailure("无法连接官方仓库");
    Internet req(WinHttpOpenRequest(connection.get(), L"GET", Wide(path).c_str(), nullptr, nullptr,
                                    nullptr, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!req || !WinHttpSetOption(req.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
        !WinHttpSendRequest(req.get(), nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.get(), nullptr))
        WindowsFailure("无法访问官方仓库");
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &size, nullptr)) WindowsFailure("无法读取仓库响应");
    if (status != 200)
        throw AppError("FORGE_DOWNLOAD_FAILED", "官方仓库返回 HTTP " + std::to_string(status) + "：" + path);
    std::string data;
    char buffer[32768];
    for (;;) {
        ctx.ThrowIfCancelled();
        if (Clock::now() >= deadline) throw AppError("FORGE_TIMEOUT", "官方仓库下载超时");
        DWORD got = 0;
        if (!WinHttpReadData(req.get(), buffer, sizeof(buffer), &got)) WindowsFailure("读取仓库数据失败");
        if (!got) return data;
        if (data.size() + got > limit) throw AppError("FORGE_DOWNLOAD_FAILED", "官方仓库响应过大");
        data.append(buffer, got);
    }
}

bool Number(const std::string& s) {
    return !s.empty() && s.size() <= 6 && (s.size() == 1 || s.front() != '0') &&
           s.find_first_not_of("0123456789") == std::string::npos;
}

bool NumericVersion(const std::string& s, size_t count) {
    if (s.size() > 32) return false;
    const auto parts = Split(s, '.', false);
    return parts.size() == count && std::all_of(parts.begin(), parts.end(), Number);
}

bool ModernMinecraft(const std::string& version) {
    if (!NumericVersion(version, 2) && !NumericVersion(version, 3)) return false;
    auto parts = Split(version, '.');
    return (parts[0] == "1" && std::stoi(parts[1]) >= 18 && std::stoi(parts[1]) < 26) ||
           std::stoi(parts[0]) >= 26;
}

bool ValidBuild(const std::string& engine, const std::string& build) {
    if (build.size() > 48) return false;
    if (engine == "forge") {
        auto dash = build.find('-');
        return dash != std::string::npos && ModernMinecraft(build.substr(0, dash)) &&
               NumericVersion(build.substr(dash + 1), 3);
    }
    if (engine != "neoforge") return false;
    if (NumericVersion(build, 4)) return std::stoi(build) >= 26;
    if (!NumericVersion(build, 3)) return false;
    auto parts = Split(build, '.');
    int major = std::stoi(parts[0]);
    return (major == 20 && std::stoi(parts[1]) >= 2) || (major > 20 && major < 26);
}

std::string SelectBuild(const std::string& engine, const std::string& version, TaskContext& ctx) {
    if (!ModernMinecraft(version) || (engine != "forge" && engine != "neoforge"))
        throw AppError("FORGE_UNSUPPORTED", "仅支持 Minecraft 1.18 及以上正式版的 Forge / NeoForge 服务端");
    if (engine == "forge") {
        auto json = Json::parse(Fetch(L"files.minecraftforge.net", std::string(forgePath) + "promotions_slim.json",
                                      512 * 1024, ctx), nullptr, false);
        if (!json.contains("promos") || !json["promos"].is_object())
            throw AppError("FORGE_METADATA_INVALID", "Forge 官方版本列表格式错误");
        const auto& promos = json["promos"];
        for (auto suffix : {"-recommended", "-latest"}) {
            auto it = promos.find(version + suffix);
            if (it != promos.end() && it->is_string() && NumericVersion(it->get<std::string>(), 3))
                return version + "-" + it->get<std::string>();
        }
    } else {
        // 1.21 -> 21.0.N; 26.2 -> 26.2.0.N. Only accept an exact numeric
        // release counter, never beta/RC versions or a different MC patch.
        auto prefix = StartsWith(version, "1.") ? version.substr(2) : version;
        if (NumericVersion(version, 2)) prefix += ".0";
        prefix += ".";
        if (!ValidBuild(engine, prefix + "0"))
            throw AppError("FORGE_UNSUPPORTED", "NeoForge 服务端需要 Minecraft 1.20.2 及以上版本");
        auto xml = Fetch(neoRepo, std::string(neoPath) + "maven-metadata.xml", 4 * 1024 * 1024, ctx);
        const auto tag = "<version>" + prefix;
        int best = -1;
        size_t pos = 0;
        while ((pos = xml.find(tag, pos)) != std::string::npos) {
            pos += tag.size();
            auto end = xml.find('<', pos);
            if (end == std::string::npos) break;
            if (end - pos > 6 || xml.compare(end, 10, "</version>") != 0) continue;
            auto counter = xml.substr(pos, end - pos);
            if (Number(counter)) best = std::max(best, std::stoi(counter));
        }
        if (best >= 0) return prefix + std::to_string(best);
    }
    throw AppError("FORGE_UNSUPPORTED", "官方仓库没有适用于 Minecraft " + version + " 的稳定版 " + engine);
}

void RunInstaller(const fs::path& dir, const std::string& java, TaskContext& ctx) {
    Handle job(CreateJobObjectW(nullptr, nullptr), CloseHandle);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        WindowsFailure("无法创建安装进程组");

    auto cmd = Wide(JoinWindowsArgs({java, "-Djava.awt.headless=true", "-jar", "installer.jar", "--installServer"}));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    ctx.ThrowIfCancelled();
    if (!CreateProcessW(Wide(java).c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                        nullptr, dir.c_str(), &si, &pi)) WindowsFailure("无法启动 Java 安装器");
    Handle child(pi.hProcess, CloseHandle), thread(pi.hThread, CloseHandle);
    // Assign before any Java code runs so cancellation also stops processors.
    if (!AssignProcessToJobObject(job.get(), child.get()) || ResumeThread(thread.get()) == DWORD(-1)) {
        auto error = GetLastError();
        TerminateProcess(child.get(), 1);
        WaitForSingleObject(child.get(), 5000);
        WindowsFailure("无法管理安装进程", error);
    }
    const auto deadline = Clock::now() + std::chrono::minutes(20);
    for (;;) {
        DWORD wait = WaitForSingleObject(child.get(), 200);
        if (wait == WAIT_OBJECT_0) break;
        if (wait != WAIT_TIMEOUT) WindowsFailure("无法等待安装器退出");
        if (ctx.Cancelled() || Clock::now() >= deadline) {
            TerminateJobObject(job.get(), 1);
            WaitForSingleObject(child.get(), 5000);
            ctx.ThrowIfCancelled();
            throw AppError("FORGE_TIMEOUT", "服务端安装超时（20 分钟）");
        }
    }
    ctx.ThrowIfCancelled();
    DWORD code = 0;
    if (!GetExitCodeProcess(child.get(), &code)) WindowsFailure("无法读取安装结果");
    if (code != 0) throw AppError("FORGE_INSTALL_FAILED", "官方服务端安装器失败，退出码 " + std::to_string(code));
}

} // namespace

fs::path ForgeServerArgs(const fs::path& dir, const std::string& engine, const std::string& build) {
    if (dir.empty() || !ValidBuild(engine, build)) throw AppError("FORGE_BUILD_INVALID", "无效的服务端构建版本");
    auto root = fs::absolute(dir).lexically_normal();
    auto relative = fs::path("libraries/net") / (engine == "forge" ? "minecraftforge" : "neoforged") /
                    engine / build / "win_args.txt";
    auto check = [](const fs::path& path) {
        DWORD attr = GetFileAttributesW(path.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT))
            throw AppError("FORGE_ARGS_INVALID", "服务端参数路径不能包含链接");
    };
    check(root);
    for (const auto& part : relative) {
        root /= part;
        check(root);
    }
    return root;
}

std::string InstallForgeServer(const std::string& engine, const std::string& version,
                               const fs::path& dir, const std::string& java, TaskContext& ctx) {
    ctx.ThrowIfCancelled();
    auto exe = U8Path(java);
    if (java.find('\0') != std::string::npos || !exe.is_absolute() ||
        !IEquals(PathUtf8(exe.filename()), "java.exe") || !FileExists(exe))
        throw AppError("JAVA_NOT_FOUND", "需要匹配的 java.exe 绝对路径");
    if (dir.empty() || !EnsureDir(dir) || (GetFileAttributesW(dir.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !fs::is_empty(dir)) throw AppError("FORGE_DIR_INVALID", "请使用独立的空目录安装服务端");
    ctx.SetIndeterminate();
    ctx.SetDetail("查询官方服务端版本");
    auto build = SelectBuild(engine, version, ctx);
    auto host = engine == "forge" ? forgeRepo : neoRepo;
    auto path = (engine == "forge" ? forgePath : neoPath) + build + "/" + engine + "-" + build + "-installer.jar";
    ctx.SetDetail("下载并校验官方安装器：" + engine + " " + build);
    auto digest = ToLower(Trim(Fetch(host, path + ".sha256", 256, ctx)));
    if (digest.size() != 64 || digest.find_first_not_of("0123456789abcdef") != std::string::npos)
        throw AppError("FORGE_HASH_INVALID", "官方安装器 SHA-256 格式错误");
    auto jar = fs::absolute(dir) / "installer.jar";
    {
        auto bytes = Fetch(host, path, 64 * 1024 * 1024, ctx);
        if (bytes.empty() || Sha256(bytes) != digest)
            throw AppError("FORGE_HASH_INVALID", "官方安装器 SHA-256 校验失败");
        ctx.ThrowIfCancelled();
        if (!fs::is_empty(dir) || !WriteBytesAtomic(jar, bytes.data(), bytes.size()))
            throw AppError("FORGE_INSTALL_FAILED", "无法写入服务端安装器");
    }
    // Keep the verified file open without write/delete sharing until Java exits.
    Handle lock(CreateFileW(jar.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT, nullptr), CloseHandle);
    if (lock.get() == INVALID_HANDLE_VALUE) {
        lock.release();
        WindowsFailure("无法锁定服务端安装器");
    }
    if ((GetFileAttributesW(jar.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) || Sha256File(jar) != digest)
        throw AppError("FORGE_HASH_INVALID", "磁盘上的安装器校验失败");
    ctx.SetDetail("正在安装 " + engine + " " + build + " 服务端及依赖");
    RunInstaller(jar.parent_path(), java, ctx);
    lock.reset();
    std::error_code ec;
    fs::remove(jar, ec);
    auto args = ForgeServerArgs(dir, engine, build);
    auto size = FileSize(args);
    if (!FileExists(args) || !size || size > 1024 * 1024)
        throw AppError("FORGE_ARGS_INVALID", "未生成有效的服务端 win_args.txt");
    auto text = ReadText(args);
    if (!text || text->find('\0') != std::string::npos || text->find("libraries") == std::string::npos ||
        ToLower(*text).find("server") == std::string::npos)
        throw AppError("FORGE_ARGS_INVALID", "win_args.txt 缺少有效的服务端启动参数");
    ctx.ThrowIfCancelled();
    return build;
}

} // namespace hbc

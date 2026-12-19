#include "java.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <thread>

namespace hbc {

namespace {

std::wstring QuoteArgW(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

bool PathExistsFile(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

fs::path NormalizeJavaExe(const fs::path& path) {
    auto ext = ToLower(PathUtf8(path.extension()));
    auto filename = ToLower(PathUtf8(path.filename()));
    if (filename == "javaw.exe" || filename == "java.exe") return path;
    if (fs::is_directory(path)) {
        auto candidate = path / L"bin" / L"java.exe";
        if (PathExistsFile(candidate)) return candidate;
        candidate = path / L"bin" / L"javaw.exe";
        if (PathExistsFile(candidate)) return candidate;
        return {};
    }
    return {};
}

} // namespace

CapturedProcess RunAndCapture(const std::wstring& applicationName, const std::wstring& commandLine,
                              const fs::path& cwd, int timeoutMs, const std::function<bool()>& isCancelled) {
    CapturedProcess result;
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
        result.error = "无法创建进程输出管道";
        return result;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = commandLine;
    BOOL ok = CreateProcessW(applicationName.empty() ? nullptr : applicationName.c_str(), mutableCmd.data(), nullptr,
                             nullptr, TRUE, CREATE_NO_WINDOW, nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    CloseHandle(writePipe);
    if (!ok) {
        DWORD err = GetLastError();
        CloseHandle(readPipe);
        result.error = Utf8(Win32ErrorText(err));
        return result;
    }
    result.started = true;
    CloseHandle(pi.hThread);
    std::string output;
    auto readAvailable = [&]() {
        for (;;) {
            DWORD available = 0;
            if (!PeekNamedPipe(readPipe, nullptr, 0, nullptr, &available, nullptr) || available == 0) break;
            std::array<char, 8192> buffer{};
            DWORD got = 0;
            if (!ReadFile(readPipe, buffer.data(), std::min<DWORD>(available, (DWORD)buffer.size()), &got, nullptr) ||
                got == 0)
                break;
            output.append(buffer.data(), got);
            if (output.size() > 2 * 1024 * 1024) output.erase(0, 1024 * 1024);
        }
    };
    auto start = std::chrono::steady_clock::now();
    for (;;) {
        readAvailable();
        DWORD wait = WaitForSingleObject(pi.hProcess, 50);
        if (wait == WAIT_OBJECT_0) break;
        if (isCancelled && isCancelled()) {
            TerminateProcess(pi.hProcess, 1);
            result.cancelled = true;
            break;
        }
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
                           .count();
        if (timeoutMs > 0 && elapsed > timeoutMs) {
            TerminateProcess(pi.hProcess, 1);
            result.timedOut = true;
            break;
        }
    }
    WaitForSingleObject(pi.hProcess, 1500);
    // Drain output left in the pipe.
    for (int i = 0; i < 20; ++i) {
        readAvailable();
        DWORD available = 0;
        if (!PeekNamedPipe(readPipe, nullptr, 0, nullptr, &available, nullptr) || available == 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    GetExitCodeProcess(pi.hProcess, &result.exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(readPipe);
    result.output = output;
    return result;
}

int JavaDetector::MajorFromVersionString(const std::string& version) {
    if (version.empty()) return 0;
    if (StartsWith(version, "1.")) {
        auto rest = version.substr(2);
        int value = 0;
        for (char c : rest) {
            if (c < '0' || c > '9') break;
            value = value * 10 + (c - '0');
        }
        return value;
    }
    int value = 0;
    for (char c : version) {
        if (c < '0' || c > '9') break;
        value = value * 10 + (c - '0');
    }
    return value;
}

bool JavaDetector::IsValidJavaExe(const fs::path& path) {
    auto name = ToLower(PathUtf8(path.filename()));
    return (name == "java.exe" || name == "javaw.exe") && PathExistsFile(path);
}

std::optional<JavaInfo> JavaDetector::Probe(const fs::path& path) {
    auto normalized = NormalizeJavaExe(path);
    if (normalized.empty()) return std::nullopt;
    auto probeExe = normalized;
    if (IEquals(PathUtf8(probeExe.filename()), "javaw.exe")) probeExe = probeExe.parent_path() / L"java.exe";
    if (!PathExistsFile(probeExe)) return std::nullopt;
    auto cmd = L"\"" + probeExe.wstring() + L"\" -XshowSettings:properties -version";
    auto cap = RunAndCapture(probeExe.wstring(), cmd, probeExe.parent_path(), 8000);
    if (!cap.started || cap.timedOut) return std::nullopt;
    auto& text = cap.output;
    JavaInfo info;
    info.path = PathUtf8(normalized);
    info.arch = "x64";
    info.vendor = "OpenJDK";
    // Parse `openjdk version "21.0.12" 2026-...`.
    size_t pos = text.find("version \"");
    if (pos != std::string::npos) {
        pos += 9;
        size_t end = text.find('"', pos);
        if (end != std::string::npos) info.version = text.substr(pos, end - pos);
    }
    if (info.version.empty()) {
        pos = text.find("java.version = ");
        if (pos != std::string::npos) {
            pos += 15;
            size_t end = text.find_first_of("\r\n", pos);
            info.version = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        }
    }
    info.major = MajorFromVersionString(info.version);
    if (info.major == 0) return std::nullopt;
    auto lower = ToLower(text);
    if (lower.find("temurin") != std::string::npos || lower.find("adoptium") != std::string::npos)
        info.vendor = "Eclipse Temurin";
    else if (lower.find("microsoft") != std::string::npos)
        info.vendor = "Microsoft OpenJDK";
    else if (lower.find("zulu") != std::string::npos)
        info.vendor = "Azul Zulu";
    else if (lower.find("corretto") != std::string::npos)
        info.vendor = "Amazon Corretto";
    else if (lower.find("graal") != std::string::npos)
        info.vendor = "GraalVM";
    else if (lower.find("oracle") != std::string::npos)
        info.vendor = "Oracle";
    else if (lower.find("openjdk") != std::string::npos)
        info.vendor = "OpenJDK";
    if (lower.find("x86_64") != std::string::npos || lower.find("amd64") != std::string::npos)
        info.arch = "x64";
    else if (lower.find("x86") != std::string::npos)
        info.arch = "x86";
    return info;
}

static void AddCandidate(std::vector<fs::path>& candidates, const fs::path& hint) {
    auto normalized = NormalizeJavaExe(hint);
    if (!normalized.empty()) candidates.push_back(normalized);
}

std::vector<JavaInfo> JavaDetector::Detect(const std::vector<std::string>& extraHints) {
    std::vector<fs::path> candidates;
    for (const auto& hint : extraHints) AddCandidate(candidates, U8Path(hint));
    if (const char* javaHome = std::getenv("JAVA_HOME")) AddCandidate(candidates, U8Path(javaHome) / L"bin" / L"java.exe");
    wchar_t found[MAX_PATH];
    for (const wchar_t* name : {L"java.exe", L"javaw.exe"}) {
        DWORD n = SearchPathW(nullptr, name, nullptr, MAX_PATH, found, nullptr);
        if (n > 0 && n < MAX_PATH) AddCandidate(candidates, fs::path(std::wstring(found, n)));
    }
    std::vector<fs::path> roots = {
        U8Path("C:/Program Files/Java"),        U8Path("C:/Program Files/Eclipse Adoptium"),
        U8Path("C:/Program Files/Microsoft"),   U8Path("C:/Program Files/Zulu"),
        U8Path("C:/Program Files/BellSoft"),    U8Path("C:/Program Files/Amazon Corretto"),
        U8Path("C:/Program Files/OpenJDK"),     U8Path("C:/Program Files/Android/Android Studio/jbr"),
        U8Path("C:/Program Files (x86)/Java"),  U8Path("C:/Program Files (x86)/Eclipse Adoptium"),
    };
    if (const char* local = std::getenv("LOCALAPPDATA")) roots.push_back(U8Path(local) / L"Programs" / L"Eclipse Adoptium");
    if (const char* profile = std::getenv("USERPROFILE")) roots.push_back(U8Path(profile) / L".jdks");
    std::error_code ec;
    for (const auto& root : roots) {
        if (!fs::exists(root, ec)) continue;
        AddCandidate(candidates, root);
        for (auto it = fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::directory_iterator(); it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
            AddCandidate(candidates, it->path());
            AddCandidate(candidates, it->path() / L"bin" / L"java.exe");
            AddCandidate(candidates, it->path() / L"Contents" / L"Home" / L"bin" / L"java.exe");
        }
    }
    // Minecraft launcher runtime layout: %LOCALAPPDATA%\Packages\...\LocalCache\Local\runtime or .minecraft\runtime
    if (const char* local = std::getenv("LOCALAPPDATA")) {
        for (const auto& sub : {fs::path(L"Microsoft") / L"Java", fs::path(L"Packages") / L"Microsoft.4297127D64EC6_8wekyb3d8bbwe" / L"LocalCache" / L"Local" / L"runtime"}) {
            fs::path rt = U8Path(local) / sub;
            if (!fs::exists(rt, ec)) continue;
            for (auto it = fs::recursive_directory_iterator(rt, fs::directory_options::skip_permission_denied, ec);
                 !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (it.depth() > 5) {
                    it.disable_recursion_pending();
                    continue;
                }
                auto filename = ToLower(PathUtf8(it->path().filename()));
                if (filename == "java.exe" || filename == "javaw.exe") AddCandidate(candidates, it->path());
            }
        }
    }
    // Deduplicate candidate paths case-insensitively.
    std::vector<fs::path> unique;
    std::vector<std::string> seen;
    for (const auto& c : candidates) {
        auto key = ToLower(PathUtf8(c));
        if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
            seen.push_back(key);
            unique.push_back(c);
        }
    }
    std::vector<JavaInfo> result;
    std::vector<std::string> seenJavaDirs;
    for (const auto& c : unique) {
        auto dirkey = ToLower(PathUtf8(c.parent_path()));
        if (std::find(seenJavaDirs.begin(), seenJavaDirs.end(), dirkey) != seenJavaDirs.end()) continue;
        auto info = Probe(c);
        if (!info) continue;
        seenJavaDirs.push_back(dirkey);
        info->source = (result.empty() ? "auto" : "detected");
        info->isDefault = result.empty();
        result.push_back(*info);
        if (result.size() >= 24) break;
    }
    return result;
}

std::string JavaDetector::WindowModeExecutable(const std::string& javaExePath, bool javaw) {
    fs::path path = U8Path(javaExePath);
    auto filename = ToLower(PathUtf8(path.filename()));
    fs::path target = path.parent_path() / (javaw ? L"javaw.exe" : L"java.exe");
    if (PathExistsFile(target)) return PathUtf8(target);
    if (filename == "javaw.exe" || filename == "java.exe") return PathUtf8(path);
    return javaExePath;
}

fs::path JavaDetector::ResolveExecutable(const fs::path& configuredOrEmpty, bool preferJavaw,
                                         const std::string& dataDir, JavaInfo* resolvedInfo) {
    std::optional<JavaInfo> info;
    if (!configuredOrEmpty.empty()) {
        info = Probe(configuredOrEmpty);
        if (!info) {
            throw AppError("JAVA_NOT_FOUND", "找不到可用的 Java：" + PathUtf8(configuredOrEmpty) +
                                                 "。请在设置中选择一个有效的 java.exe。");
        }
    } else {
        std::vector<std::string> hints;
        if (!dataDir.empty()) {
            std::error_code ec;
            auto managedRoot = U8Path(dataDir) / L"java";
            if (fs::exists(managedRoot, ec)) {
                for (auto it = fs::directory_iterator(managedRoot, fs::directory_options::skip_permission_denied, ec);
                     !ec && it != fs::directory_iterator(); it.increment(ec)) {
                    if (!it->is_directory(ec)) continue;
                    auto name = ToLower(PathUtf8(it->path().filename()));
                    if (name == "cache") continue;
                    hints.push_back(PathUtf8(it->path()));
                }
            }
        }
        auto detected = Detect(hints);
        if (detected.empty()) {
            throw AppError("JAVA_NOT_FOUND",
                           "未检测到 Java 运行时。请安装 Java 21（或适合所选 Minecraft 版本的 Java），然后在设置中指定 java.exe。");
        }
        info = detected.front();
    }
    if (resolvedInfo) *resolvedInfo = *info;
    fs::path exe = U8Path(info->path);
    fs::path target = exe.parent_path() / (preferJavaw ? L"javaw.exe" : L"java.exe");
    if (!PathExistsFile(target)) target = exe;
    return target;
}

} // namespace hbc

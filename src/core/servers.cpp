#include "servers.hpp"

#include "crypto.hpp"
#include "http.hpp"
#include "java.hpp"
#include "archive.hpp"
#include "server_engines.hpp"
#include "forge_server.hpp"
#include "server_properties.hpp"
#include "frp.hpp"

#include <shellapi.h>

#include <algorithm>
#include <deque>
#include <thread>
#include <vector>

namespace hbc {
namespace {

constexpr auto kManifest = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";
constexpr auto kLocationsFile = L"server-locations.json";
constexpr size_t kLogLimit = 800;
constexpr size_t kLineBytes = 1600;
constexpr int kMaxJarBytes = 512 * 1024 * 1024;

bool ForgeFamily(const std::string& engine) { return engine == "forge" || engine == "neoforge"; }

void CheckEngine(const std::string& engine) {
    static constexpr std::string_view known[] = {"vanilla", "paper", "purpur", "fabric", "forge", "neoforge",
                                                 "arclight", "mohist", "banner"};
    if (std::find(std::begin(known), std::end(known), engine) == std::end(known))
        throw AppError("INVALID_ENGINE", "不支持的服务端核心");
}

struct CloseWinHandle {
    void operator()(HANDLE h) const { CloseHandle(h); }
};
using Handle = std::unique_ptr<void, CloseWinHandle>;

bool IsUuid(const std::string& id) {
    if (id.size() != 36) return false;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (id[i] != '-') return false;
        } else if (std::string_view("0123456789abcdefABCDEF").find(id[i]) == std::string_view::npos) {
            return false;
        }
    }
    return true;
}

bool IsSha1(const std::string& hash) {
    return hash.size() == 40 && hash.find_first_not_of("0123456789abcdef") == std::string::npos;
}

bool PlainPath(const fs::path& path, bool directory) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) &&
           bool(attrs & FILE_ATTRIBUTE_DIRECTORY) == directory;
}

std::string PathKey(const fs::path& path) {
    auto key = ToLower(PathUtf8(path.lexically_normal()));
    std::replace(key.begin(), key.end(), '/', '\\');
    while (key.size() > 1 && key.back() == '\\' && !(key.size() == 3 && key[1] == ':')) key.pop_back();
    return key;
}

bool IsSameOrInside(const fs::path& child, const fs::path& parent) {
    const auto childKey = PathKey(child), parentKey = PathKey(parent);
    return childKey == parentKey ||
           (childKey.size() > parentKey.size() && childKey.starts_with(parentKey) &&
            (parentKey.back() == '\\' || childKey[parentKey.size()] == '\\'));
}

bool HasServerMetadata(const fs::path& dir, const std::string& id) {
    const auto meta = dir / L"server.json";
    if (!PlainPath(dir, true) || !PlainPath(meta, false) || FileSize(meta) == 0 || FileSize(meta) > 128 * 1024) return false;
    auto text = ReadText(meta);
    if (!text) return false;
    auto json = Json::parse(*text, nullptr, false);
    if (!json.is_object()) return false;
    auto it = json.find("id");
    return it != json.end() && it->is_string() && it->get<std::string>() == id;
}

fs::path NormalizeServerFolder(const std::string& raw) {
    if (raw.empty() || raw.size() > 32000 || raw.find('\0') != std::string::npos ||
        raw.find_first_of("\r\n") != std::string::npos)
        throw AppError("INVALID_INSTALL_DIR", "请输入有效的服务器安装文件夹路径");
    auto native = U8Path(raw).native();
    while (native.size() > 3 && (native.back() == L'\\' || native.back() == L'/')) native.pop_back();
    auto input = fs::path(native).lexically_normal();
    if (input.root_name().native().size() != 2 || !input.has_filename() ||
        input.filename() == L"." || input.filename() == L"..")
        throw AppError("INVALID_INSTALL_DIR", "请选择本机磁盘上的完整文件夹，例如 D:\\MinecraftServer");
    std::error_code ec;
    auto parent = fs::weakly_canonical(input.parent_path(), ec);
    if (ec || !PlainPath(parent, true))
        throw AppError("INSTALL_DIR_PARENT", "安装文件夹的上一级目录不存在或不可用");
    return parent / input.filename();
}

void ImportCore(const fs::path& source, const fs::path& target, TaskContext& ctx) {
    if (!source.is_absolute() || source.root_name().native().size() != 2 || !PlainPath(source, false) ||
        !IEquals(PathUtf8(source.extension()), ".jar") || !FileSize(source) || FileSize(source) > kMaxJarBytes)
        throw AppError("INVALID_FILE", "请选择不超过 512 MiB 的本地可执行 JAR");
    ctx.SetDetail("检查本地核心的程序入口");
    if (!CopyFileTo(source, target)) throw AppError("IO_ERROR", "无法复制服务端核心");
    ZipReader zip;
    if (!zip.OpenFile(target)) throw AppError("INVALID_FILE", "无法读取所选 JAR");
    auto manifest = ToLower(zip.ReadText("META-INF/MANIFEST.MF", 1024 * 1024).value_or(""));
    auto pos = ("\n" + manifest).find("\nmain-class: ");
    if (pos == std::string::npos || manifest.substr(pos, manifest.find_first_of("\r\n", pos) - pos).find("installer") != std::string::npos)
        throw AppError("INVALID_FILE", "需要独立可运行的服务端 JAR，不能使用安装器或普通模组");
    ctx.ThrowIfCancelled();
}

std::string TextField(const Json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

int Number(const Json& j, const char* key, int low, int high, int fallback = -1) {
    auto it = j.find(key);
    if (it == j.end() && fallback >= low && fallback <= high) return fallback;
    if (it == j.end() || !it->is_number_integer() || *it < low || *it > high)
        throw AppError("INVALID_PARAMS", std::string(key) + " 必须为 " + std::to_string(low) +
                                         " 到 " + std::to_string(high) + " 之间的整数");
    return it->get<int>();
}

bool JavaPath(const std::string& value) {
    if (value.empty() || value.size() > 32767 || value.find('\0') != std::string::npos) return false;
    auto path = U8Path(value);
    return path.is_absolute() && path.root_name().native().size() == 2 &&
           IEquals(PathUtf8(path.filename()), "java.exe");
}

std::string SelectJava(const fs::path& dataDir, const std::string& preferred, int major) {
    if (!preferred.empty()) {
        if (!JavaPath(preferred)) throw AppError("INVALID_PARAMS", "请选择本地 java.exe");
        auto info = JavaDetector::Probe(U8Path(preferred));
        if (info && info->major == major) return preferred;
    }
    std::vector<std::string> hints;
    std::error_code ec;
    for (fs::directory_iterator it(dataDir / L"java", fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::directory_iterator(); it.increment(ec)) {
        auto exe = it->path() / L"bin" / L"java.exe";
        if (PlainPath(it->path(), true) && FileExists(exe)) hints.push_back(PathUtf8(exe));
    }
    for (const auto& info : JavaDetector::Detect(hints)) {
        if (info.major != major) continue;
        auto exe = JavaDetector::WindowModeExecutable(info.path, false);
        if (JavaPath(exe) && FileExists(U8Path(exe))) return exe;
    }
    throw AppError("JAVA_NOT_FOUND", "未找到匹配的 Java " + std::to_string(major) +
                                     "，请先在 Java 管理中安装对应版本。");
}

struct Release {
    std::string url, sha1;
    int major = 0;
    uint64_t size = 0;
};

Release ResolveRelease(const std::string& version, TaskContext& ctx) {
    ctx.ThrowIfCancelled();
    ctx.SetDetail("读取 Mojang 官方正式版清单");
    ctx.SetIndeterminate();
    auto manifest = HttpGet(kManifest, {}, 25000, 8 * 1024 * 1024);
    ctx.ThrowIfCancelled();
    if (!manifest.ok()) throw AppError("SERVER_DOWNLOAD_FAILED", "无法读取 Mojang 版本清单");
    auto m = Json::parse(manifest.body, nullptr, false);
    if (!m.is_object() || !m.contains("versions") || !m.at("versions").is_array())
        throw AppError("SERVER_MANIFEST_INVALID", "官方版本清单格式无效");

    std::string url, hash;
    for (const auto& v : m.at("versions")) {
        if (TextField(v, "id") != version || TextField(v, "type") != "release") continue;
        url = TextField(v, "url");
        hash = TextField(v, "sha1");
        break;
    }
    if (!IsSha1(hash) || !StartsWith(url, "https://piston-meta.mojang.com/v1/packages/" + hash + "/"))
        throw AppError("INVALID_VERSION", "请选择 Mojang 官方 Java 正式版");

    ctx.SetDetail("校验 " + version + " 官方版本信息");
    auto response = HttpGet(url, {}, 25000, 8 * 1024 * 1024);
    ctx.ThrowIfCancelled();
    if (!response.ok() || Sha1(response.body) != hash)
        throw AppError("SERVER_MANIFEST_INVALID", "无法下载或校验正式版元数据");
    auto data = Json::parse(response.body, nullptr, false);
    if (!data.is_object() || TextField(data, "id") != version || TextField(data, "type") != "release" ||
        !data.contains("downloads") || !data.at("downloads").contains("server"))
        throw AppError("SERVER_MANIFEST_INVALID", "该正式版没有官方服务端文件");

    const auto& server = data.at("downloads").at("server");
    Release release;
    release.url = TextField(server, "url");
    release.sha1 = TextField(server, "sha1");
    if (!IsSha1(release.sha1) || release.url != "https://piston-data.mojang.com/v1/objects/" +
                                               release.sha1 + "/server.jar")
        throw AppError("SERVER_MANIFEST_INVALID", "服务端下载地址或 SHA-1 无效");
    release.size = Number(server, "size", 1, kMaxJarBytes);
    release.major = data.contains("javaVersion") ? Number(data.at("javaVersion"), "majorVersion", 8, 99) : 8;
    return release;
}

void DownloadJar(const fs::path& path, const Release& release, TaskContext& ctx) {
    ctx.ThrowIfCancelled();
    ctx.SetDetail("下载并校验官方服务端（" + FormatBytes(release.size) + "）");
    ctx.SetIndeterminate(false);
    auto result = DownloadFile({release.url}, path, release.sha1,
        [&](uint64_t done, uint64_t total) {
            if (done > release.size || (total && total != release.size))
                throw AppError("SERVER_SIZE_MISMATCH", "服务端下载大小与官方记录不符");
            ctx.SetProgress(done, release.size);
        }, [&] { return ctx.Cancelled(); });
    ctx.ThrowIfCancelled();
    if (!result.ok) throw AppError("SERVER_DOWNLOAD_FAILED", "服务端下载或校验失败：" + result.error);
    if (result.bytes != release.size || FileSize(path) != release.size)
        throw AppError("SERVER_SIZE_MISMATCH", "服务端文件大小与官方记录不符");
}

void MakePipe(Handle& readEnd, Handle& writeEnd, bool childReads) {
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE r = nullptr, w = nullptr;
    if (!CreatePipe(&r, &w, &sa, 0)) throw AppError("SERVER_START_FAILED", "无法创建进程管道");
    readEnd.reset(r);
    writeEnd.reset(w);
    if (!SetHandleInformation(childReads ? w : r, HANDLE_FLAG_INHERIT, 0))
        throw AppError("SERVER_START_FAILED", "无法设置进程管道权限");
}

} // namespace

struct ServerManager::Server {
    explicit Server(FrpManager& tunnels) : frp(tunnels) {}
    FrpManager& frp;
    fs::path dir;
    std::string id, name, version, javaPath, sha1;
    std::string engine = "vanilla", build;
    fs::path EntryPoint() const {
        return ForgeFamily(engine) ? ForgeServerArgs(dir, engine, build) : dir / L"server.jar";
    }
    int javaMajor = 0, maxRamMb = 2048, port = 25565;
    uint64_t jarSize = 0;
    bool lan = false;

    // Only lifecycle operations join the reader and replace its handles. The
    // reader never takes operation or closes a handle another thread may use.
    std::mutex operation, state;
    Handle process, input, output;
    std::string status = "stopped";
    DWORD pid = 0;
    std::deque<std::string> logs;
    size_t logBase = 0;
    std::jthread reader;

    void Configure(const Json& j) {
        engine = j.value("engine", "vanilla");
        CheckEngine(engine);
        name = Trim(TextField(j, "name"));
        version = TextField(j, "version");
        javaPath = TextField(j, "javaPath");
        if (name.empty() || name.size() > 128 || std::any_of(name.begin(), name.end(),
                [](unsigned char c) { return c < 32 || c == 127; }))
            throw AppError("INVALID_NAME", "请输入有效的服务器名称（最多 128 字节）");
        if (version.empty() || version.size() > 64 ||
            version.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ._-+") !=
                std::string::npos)
            throw AppError("INVALID_VERSION", "版本号格式无效");
        if ((j.contains("javaPath") && !j.at("javaPath").is_string()) ||
            (!javaPath.empty() && !JavaPath(javaPath)))
            throw AppError("INVALID_PARAMS", "请指定本地 java.exe 或留空自动匹配");
        if (j.contains("lan") && !j.at("lan").is_boolean())
            throw AppError("INVALID_PARAMS", "局域网选项必须为布尔值");
        lan = j.value("lan", false);
        maxRamMb = Number(j, "maxRamMb", 512, 65536, 2048);
        port = Number(j, "port", 1, 65535, 25565);
    }

    Json Metadata() const {
        return {{"id", id}, {"name", name}, {"version", version}, {"javaPath", javaPath},
                {"engine", engine}, {"build", build},
                {"javaMajor", javaMajor}, {"maxRamMb", maxRamMb}, {"lan", lan}, {"port", port},
                {"sha1", sha1}, {"jarSize", jarSize}};
    }

    void WriteNetworkSettings(bool initial) const {
        const auto path = dir / L"server.properties";
        const auto settings = std::string("server-ip=") + (lan ? "" : "127.0.0.1") +
                              "\nonline-mode=true\nserver-port=" + std::to_string(port) +
                              "\nenable-rcon=false\nenable-query=false\nmanagement-server-enabled=false\nenable-jmx-monitoring=false\n";
        std::string content;
        if (!initial) {
            if (!PlainPath(path, false) || FileSize(path) > 1024 * 1024)
                throw AppError("SERVER_INVALID", "服务端配置文件无效");
            auto existing = ReadText(path);
            if (!existing) throw AppError("IO_ERROR", "无法读取服务端配置");
            if (*existing == settings || EndsWith(*existing, "\n\n" + settings)) return;
            // Java Properties keeps the last value. A blank line also terminates
            // any trailing backslash continuation without changing world settings.
            content = *existing + "\n\n";
        }
        if (!WriteTextAtomic(path, content + settings))
            throw AppError("IO_ERROR", "无法写入服务端网络设置");
    }

    void AppendLine(const std::string& raw) {
        // A Java console can emit a different encoding or a partial UTF-8 codepoint.
        auto line = Utf8(Wide(raw));
        std::lock_guard lock(state);
        if (status == "starting" && line.find("Done (") != std::string::npos &&
            line.find(")!") != std::string::npos) status = "running";
        if (logs.size() == kLogLimit) {
            logs.pop_front();
            ++logBase;
        }
        logs.push_back(std::move(line));
    }

    void Monitor(std::stop_token token) {
        {
            // Spawn holds state until it has published the handles or failed.
            std::lock_guard lock(state);
            if (!process) return;
        }
        std::string pending;
        bool clipped = false;
        char buffer[8192];
        // Never block on EOF: another process might still have an inherited writer.
        while (!token.stop_requested()) {
            DWORD available = 0, got = 0;
            if (!PeekNamedPipe(output.get(), nullptr, 0, nullptr, &available, nullptr) || !available) {
                if (WaitForSingleObject(process.get(), 50) == WAIT_TIMEOUT) continue;
                if (!PeekNamedPipe(output.get(), nullptr, 0, nullptr, &available, nullptr) || !available) break;
            }
            if (!ReadFile(output.get(), buffer, std::min<DWORD>(available, sizeof(buffer)), &got, nullptr))
                continue;
            for (DWORD i = 0; i < got; ++i) {
                const char c = buffer[i];
                if (c == '\n' || c == '\r') {
                    if (!pending.empty()) AppendLine(pending);
                    pending.clear();
                    clipped = false;
                } else if (!clipped) {
                    pending += c;
                    if (pending.size() == kLineBytes) {
                        AppendLine(pending + "…");
                        pending.clear();
                        clipped = true;
                    }
                }
            }
        }
        if (!pending.empty()) AppendLine(pending);
        std::lock_guard lock(state);
        status = status == "stopping" ? "stopped" : "exited";
        pid = 0;
        try { frp.Stop(id); } catch (...) {}
    }

    void Spawn(const std::string& java) {
        Handle childIn, childOut;
        MakePipe(childIn, input, true);
        MakePipe(output, childOut, false);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = childIn.get();
        si.hStdOutput = si.hStdError = childOut.get();
        PROCESS_INFORMATION pi{};
        std::vector<std::string> args{java, "-Xms512M", "-Xmx" + std::to_string(maxRamMb) + "M", "-Dfile.encoding=UTF-8"};
        if (ForgeFamily(engine)) args.push_back("@" + PathUtf8(EntryPoint().lexically_relative(dir)));
        else args.insert(args.end(), {"-jar", "server.jar"});
        args.push_back("nogui");
        auto cmd = Wide(JoinWindowsArgs(args));
        auto exe = Wide(java);
        std::lock_guard lock(state);
        // Allocate the reader before CreateProcess so thread creation failure
        // cannot leave a live unmonitored JVM.
        reader = std::jthread([this](std::stop_token token) { Monitor(token); });
        if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                            nullptr, dir.c_str(), &si, &pi)) {
            auto error = GetLastError();
            throw AppError("SERVER_START_FAILED", "启动失败：" + Utf8(Win32ErrorText(error)));
        }
        CloseHandle(pi.hThread);
        process.reset(pi.hProcess);
        pid = pi.dwProcessId;
        status = "starting";
    }

    void RequestStop() {
        std::lock_guard lock(state);
        if (!pid || status == "stopping") return;
        constexpr char command[] = "stop\r\n";
        DWORD written = 0;
        if (!WriteFile(input.get(), command, sizeof(command) - 1, &written, nullptr) ||
            written != sizeof(command) - 1) {
            if (WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT)
                throw AppError("SERVER_STOP_FAILED", "无法向服务端发送 stop，请稍后再试");
            return;
        }
        status = "stopping";
    }
};

ServerManager::ServerManager(fs::path dataDir)
    : dataDir_(std::move(dataDir)), root_(dataDir_ / L"servers"), frp_(std::make_unique<FrpManager>(dataDir_)) {
    if (EnsureDir(root_) && PlainPath(root_, true)) Load();
}

ServerManager::~ServerManager() {
    // Give all worlds the same grace period rather than waiting per server.
    for (auto& [id, s] : servers_) {
        std::lock_guard lock(s->operation);
        try { frp_->Stop(id); } catch (...) {}
        try { s->RequestStop(); } catch (...) {}
    }
    const auto deadline = GetTickCount64() + 30000;
    for (auto& [id, s] : servers_) {
        std::lock_guard lock(s->operation);
        auto now = GetTickCount64();
        DWORD remaining = now < deadline ? static_cast<DWORD>(deadline - now) : 0;
        if (s->process && WaitForSingleObject(s->process.get(), remaining) == WAIT_TIMEOUT)
            TerminateProcess(s->process.get(), 1);
        if (s->reader.joinable()) {
            s->reader.request_stop();
            s->reader.join();
        }
    }
}

std::shared_ptr<ServerManager::Server> ServerManager::LoadServerAt(const fs::path& dir, const std::string& expectedId) {
    try {
        if (!IsUuid(expectedId) || !PlainPath(dir, true) || !HasServerMetadata(dir, expectedId)) return nullptr;
        auto text = ReadText(dir / L"server.json");
        if (!text) return nullptr;
        auto j = Json::parse(*text, nullptr, false);
        auto s = std::make_shared<Server>(*frp_);
        s->Configure(j);
        s->build = TextField(j, "build");
        s->id = expectedId;
        s->dir = dir;
        s->javaMajor = Number(j, "javaMajor", 8, 99);
        s->jarSize = Number(j, "jarSize", 1, kMaxJarBytes);
        s->sha1 = TextField(j, "sha1");
        if (!IsSha1(s->sha1) || !PlainPath(s->EntryPoint(), false) ||
            !PlainPath(dir / L"eula.txt", false) || !PlainPath(dir / L"server.properties", false)) return nullptr;
        return s;
    } catch (const std::exception&) {
        // One corrupt or inaccessible installation must not prevent startup.
        return nullptr;
    }
}

void ServerManager::Load() {
    std::error_code ec;
    for (fs::directory_iterator it(root_, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const auto filename = PathUtf8(it->path().filename());
        if (!IsUuid(filename)) continue;
        if (auto s = LoadServerAt(it->path(), filename)) servers_.emplace(s->id, s);
    }

    // User-selected folders live outside the default root. Only this explicit
    // registry can register them, and every entry is checked against server.json.
    auto text = ReadText(dataDir_ / kLocationsFile);
    if (!text || text->size() > 4 * 1024 * 1024) return;
    auto index = Json::parse(*text, nullptr, false);
    if (!index.is_object() || !index.contains("locations") || !index.at("locations").is_object()) return;
    for (const auto& [id, value] : index.at("locations").items()) {
        if (!IsUuid(id) || !value.is_string() || servers_.count(id)) continue;
        auto path = U8Path(value.get<std::string>());
        if (!path.is_absolute() || path.root_name().native().size() != 2 || !path.has_filename()) continue;
        if (auto s = LoadServerAt(path, id)) {
            servers_.emplace(id, s);
            customLocations_.emplace(id, path);
        }
    }
}

bool ServerManager::SaveLocations() {
    Json locations = Json::object();
    for (const auto& [id, dir] : customLocations_) locations[id] = PathUtf8(dir);
    return WriteTextAtomic(dataDir_ / kLocationsFile, Json{{"version", 1}, {"locations", locations}}.dump(2));
}

std::shared_ptr<ServerManager::Server> ServerManager::Find(const std::string& id) {
    if (!IsUuid(id)) throw AppError("INVALID_PARAMS", "服务器 ID 无效");
    std::lock_guard lock(mutex_);
    auto it = servers_.find(id);
    if (it == servers_.end()) throw AppError("NOT_FOUND", "找不到该服务器");
    return it->second;
}

Json ServerManager::Describe(const std::shared_ptr<Server>& s) {
    std::lock_guard lock(s->state);
    return {{"id", s->id}, {"name", s->name}, {"version", s->version}, {"status", s->status},
            {"engine", s->engine}, {"build", s->build},
            {"host", s->lan ? "0.0.0.0" : "127.0.0.1"}, {"lan", s->lan}, {"port", s->port},
            {"directory", PathUtf8(s->dir)}, {"logCount", s->logBase + s->logs.size()},
            {"pid", s->pid}, {"javaMajor", s->javaMajor}, {"maxRamMb", s->maxRamMb}, {"autoStart", true}};
}

Json ServerManager::List() {
    Json entries = Json::array();
    std::lock_guard lock(mutex_);
    for (auto& [id, server] : servers_) entries.push_back(Describe(server));
    return {{"servers", std::move(entries)}};
}

Json ServerManager::Create(const Json& input, TaskContext& ctx) {
    auto agreed = [&](const char* key) {
        auto field = input.find(key);
        return field != input.end() && field->is_boolean() && field->get<bool>();
    };
    if (!agreed("eulaAccepted") || !agreed("privacyAccepted"))
        throw AppError("CONSENT_REQUIRED", "下载服务端前必须分别明确同意 Minecraft EULA 与隐私说明");
    if (input.contains("installDir") && !input.at("installDir").is_string())
        throw AppError("INVALID_INSTALL_DIR", "服务器安装文件夹必须是路径文本");
    auto s = std::make_shared<Server>(*frp_);
    s->Configure(input);
    if (s->engine != "vanilla" && !agreed("coreAccepted"))
        throw AppError("CONSENT_REQUIRED", "请确认第三方核心许可并信任该程序后再安装");
    const auto localJar = TextField(input, "jarPath");
    if (!localJar.empty() && (s->engine == "vanilla" || ForgeFamily(s->engine)))
        throw AppError("INVALID_ENGINE", "该核心仅支持官方自动安装");
    if (localJar.empty() && (s->engine == "mohist" || s->engine == "banner"))
        throw AppError("INVALID_FILE", "该核心需要选择可信的本地可运行 JAR");

    // Reserve one destination at a time. Custom folders and the default UUID folder
    // share the same staged installation path so a failed download never leaves a
    // half-installed server in the selected location.
    std::lock_guard createLock(createMutex_);
    const auto customFolder = Trim(TextField(input, "installDir"));
    s->id = GuidString();
    std::error_code ec;
    fs::path finalDir;
    bool restoreEmptyFolder = false;
    if (!customFolder.empty()) {
        finalDir = NormalizeServerFolder(customFolder);
        if (IsSameOrInside(finalDir, root_) || PathKey(finalDir) == PathKey(dataDir_))
            throw AppError("INSTALL_DIR_RESERVED", "请选择启动器默认服务器目录之外的文件夹");
        for (const auto& [existingId, existing] : servers_) {
            if (IsSameOrInside(finalDir, existing->dir) || IsSameOrInside(existing->dir, finalDir))
                throw AppError("INSTALL_DIR_RESERVED", "该文件夹与其他服务器目录重叠，请另选一个空文件夹");
        }
        const DWORD attrs = GetFileAttributesW(finalDir.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES) {
            const bool plainEmptyDirectory = (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
                !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) && fs::is_empty(finalDir, ec) && !ec;
            if (!plainEmptyDirectory)
                throw AppError("INSTALL_DIR_NOT_EMPTY", "所选服务器安装文件夹必须为空，以免覆盖现有文件");
            restoreEmptyFolder = true;
        }
    } else {
        if (!PlainPath(root_, true)) throw AppError("IO_ERROR", "无法访问启动器服务器目录");
        finalDir = root_ / Wide(s->id);
    }
    if (!IsUuid(s->id) || !PlainPath(finalDir.parent_path(), true))
        throw AppError("IO_ERROR", "无法访问服务器安装位置");
    auto stagingDir = finalDir.parent_path() / (L".hbc-server-install-" + Wide(GuidString()));
    if (!fs::create_directory(stagingDir, ec) || ec)
        throw AppError("IO_ERROR", "无法在所选位置创建服务端安装目录");
    s->dir = stagingDir;
    bool moved = false;
    try {
        auto release = ResolveRelease(s->version, ctx);
        ctx.SetDetail("匹配 Java " + std::to_string(release.major));
        s->javaMajor = release.major;
        s->sha1 = release.sha1;
        s->jarSize = release.size;
        s->javaPath = SelectJava(root_.parent_path(), s->javaPath, s->javaMajor);
        ctx.ThrowIfCancelled();
        auto jar = s->dir / L"server.jar";
        if (s->engine == "vanilla") {
            DownloadJar(jar, release, ctx);
        } else {
            if (!localJar.empty()) {
                ImportCore(U8Path(localJar), jar, ctx);
                auto expected = TextField(input, "selectedSha256");
                if (expected.size() != 64 || Sha256File(jar) != expected)
                    throw AppError("INVALID_FILE", "本地 JAR 已变更，请重新选择");
                s->build = "local";
            } else if (ForgeFamily(s->engine)) {
                s->build = InstallForgeServer(s->engine, s->version, s->dir, s->javaPath, ctx);
            } else {
                auto installed = InstallServerEngine(s->engine, s->version, jar, ctx);
                s->build = installed.build;
                if (installed.sha1 != Sha1File(jar)) throw AppError("SERVER_INVALID", "服务端文件校验失败");
            }
            auto entry = s->EntryPoint();
            if (!PlainPath(entry, false) || !FileSize(entry) || FileSize(entry) > kMaxJarBytes)
                throw AppError("SERVER_INVALID", "无效的服务端启动文件");
            s->jarSize = FileSize(entry);
            s->sha1 = Sha1File(entry);
            if (!IsSha1(s->sha1)) throw AppError("SERVER_INVALID", "无法校验启动文件");
        }
        ctx.ThrowIfCancelled();
        s->WriteNetworkSettings(true);
        if (!WriteTextAtomic(s->dir / L"eula.txt", "eula=true\n") ||
            !WriteTextAtomic(s->dir / L"server.json", s->Metadata().dump(2)))
            throw AppError("IO_ERROR", "无法写入服务端设置");
        ctx.ThrowIfCancelled();
        if (restoreEmptyFolder && !RemoveDirectoryW(finalDir.c_str()))
            throw AppError("INSTALL_DIR_NOT_EMPTY", "所选安装文件夹不再为空，请检查后重试");
        if (!MoveFileExW(stagingDir.c_str(), finalDir.c_str(), 0)) {
            if (restoreEmptyFolder) CreateDirectoryW(finalDir.c_str(), nullptr);
            throw AppError("IO_ERROR", "无法把服务端移动到所选安装文件夹，请检查权限或磁盘空间");
        }
        moved = true;
        s->dir = finalDir;
        if (!PlainPath(s->EntryPoint(), false)) throw AppError("SERVER_INVALID", "安装后的服务端文件不可用");
        if (!customFolder.empty()) {
            customLocations_[s->id] = finalDir;
            try {
                if (!SaveLocations()) throw AppError("IO_ERROR", "无法保存服务器安装位置");
            } catch (...) {
                customLocations_.erase(s->id);
                throw;
            }
        }
        std::lock_guard lock(mutex_);
        servers_.emplace(s->id, s);
    } catch (...) {
        if (!moved) {
            if (PlainPath(stagingDir, true)) RemoveTreeQuiet(stagingDir);
        } else {
            if (!customFolder.empty()) customLocations_.erase(s->id);
            if (PlainPath(finalDir, true)) RemoveTreeQuiet(finalDir);
            if (restoreEmptyFolder) fs::create_directory(finalDir, ec);
        }
        throw;
    }
    ctx.SetDetail("启动服务端 · " + s->engine);
    return StartServer(s, &ctx);
}

Json ServerManager::Start(const std::string& id) {
    return StartServer(Find(id), nullptr);
}

Json ServerManager::StartServer(const std::shared_ptr<Server>& s, TaskContext* ctx) {
    std::lock_guard operation(s->operation);
    if (s->process && WaitForSingleObject(s->process.get(), 0) == WAIT_TIMEOUT) return Describe(s);
    if (s->reader.joinable()) s->reader.join();
    s->process.reset();
    frp_->Stop(s->id);
    auto jar = s->EntryPoint();
    if (!HasServerMetadata(s->dir, s->id) || !PlainPath(jar, false) || !PlainPath(s->dir / L"eula.txt", false) ||
        !PlainPath(s->dir / L"server.properties", false) || FileSize(jar) != s->jarSize || Sha1File(jar) != s->sha1)
        throw AppError("SERVER_INVALID", "服务端目录、配置或官方文件校验失败");
    // Creation has already selected and probed the runtime in this task.
    auto java = ctx ? s->javaPath : SelectJava(root_.parent_path(), s->javaPath, s->javaMajor);
    s->WriteNetworkSettings(false);
    if (ctx) ctx->ThrowIfCancelled();
    s->Spawn(java);
    return Describe(s);
}

Json ServerManager::Stop(const std::string& id) {
    auto s = Find(id);
    std::lock_guard operation(s->operation);
    frp_->Stop(id);
    s->RequestStop(); // Asynchronous: keep draining logs while the world is saved.
    return Describe(s);
}

Json ServerManager::Properties(const Json& input) {
    auto s = Find(TextField(input, "id"));
    std::lock_guard operation(s->operation);
    if (!HasServerMetadata(s->dir, s->id) || !PlainPath(s->dir / L"server.properties", false))
        throw AppError("INVALID_PATH", "配置文件路径无效");
    if (input.contains("changes") && s->process && WaitForSingleObject(s->process.get(), 0) != WAIT_OBJECT_0)
        throw AppError("SERVER_RUNNING", "请先停止服务器并等待保存完成，再修改配置");
    Json params = input;
    params["port"] = s->port;
    params["lan"] = s->lan;
    return ServerProperties(s->dir, params);
}

Json ServerManager::Tunnel(const Json& input) {
    auto s = Find(TextField(input, "id"));
    std::lock_guard operation(s->operation);
    std::lock_guard lock(s->state);
    if (TextField(input, "action") == "start" &&
        (s->status != "running" || !s->pid || WaitForSingleObject(s->process.get(), 0) != WAIT_TIMEOUT))
        throw AppError("SERVER_NOT_READY", "服务器尚未就绪，不能开启公网映射");
    return frp_->Call(s->id, s->port, input, s->pid);
}

Json ServerManager::Logs(const std::string& id, size_t after) {
    auto s = Find(id);
    std::lock_guard lock(s->state);
    const size_t next = s->logBase + s->logs.size();
    const bool truncated = after < s->logBase || after > next;
    Json lines = Json::array();
    for (size_t i = truncated ? s->logBase : after; i < next; ++i)
        lines.push_back({{"index", i}, {"text", s->logs[i - s->logBase]}});
    return {{"lines", std::move(lines)}, {"next", next}, {"truncated", truncated}};
}

Json ServerManager::OpenFolder(const std::string& id) {
    auto s = Find(id);
    if (!HasServerMetadata(s->dir, s->id)) throw AppError("INVALID_PATH", "服务端路径无效");
    auto opened = ShellExecuteW(nullptr, L"open", s->dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(opened) <= 32) throw AppError("OPEN_FOLDER_FAILED", "无法打开服务端目录");
    return {{"ok", true}, {"id", id}};
}

} // namespace hbc

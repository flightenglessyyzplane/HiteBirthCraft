#include "diagnostics.hpp"
#include "archive.hpp"
#include "crypto.hpp"
#include "http.hpp"
#include "java.hpp"

#include <algorithm>
#include <regex>
#include <set>
#include <sstream>

namespace hbc {

namespace {

int64_t FileMtimeMsD(const fs::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    ULARGE_INTEGER value{};
    value.LowPart = data.ftLastWriteTime.dwLowDateTime;
    value.HighPart = data.ftLastWriteTime.dwHighDateTime;
    return (int64_t)(value.QuadPart / 10000ULL) - 11644473600000LL;
}

std::string ReadTail(const fs::path& path, size_t maxBytes) {
    auto bytes = ReadBytes(path);
    if (!bytes) return "";
    if (bytes->size() > maxBytes) bytes->erase(bytes->begin(), bytes->end() - (std::ptrdiff_t)maxBytes);
    std::string text(bytes->begin(), bytes->end());
    while (!text.empty() && text.front() == '\0') text.erase(text.begin());
    return text;
}

bool ContainsAny(const std::string& lower, std::initializer_list<const char*> needles) {
    for (auto* n : needles)
        if (lower.find(ToLower(n)) != std::string::npos) return true;
    return false;
}

std::vector<std::string> SplitLines(const std::string& text) {
    std::vector<std::string> lines;
    for (auto line : Split(text, '\n', false)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > 500) line = line.substr(0, 500) + "…";
        lines.push_back(line);
    }
    return lines;
}

std::string FirstMatchingLine(const std::string& text, std::initializer_list<const char*> needles) {
    for (const auto& line : SplitLines(text)) {
        auto lower = ToLower(line);
        for (auto* n : needles)
            if (lower.find(ToLower(n)) != std::string::npos) return Trim(line);
    }
    return "";
}

std::string TruncateText(std::string s, size_t n) {
    if (s.size() > n) s = s.substr(0, n) + "…";
    return s;
}

} // namespace

Diagnostics::Diagnostics(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, std::shared_ptr<Mods> mods)
    : store_(std::move(store)), versions_(std::move(versions)), mods_(std::move(mods)) {}

Json Diagnostics::MakeReport(const std::string& instanceId, const std::string& instanceName, const std::string& sourceFile,
                             const std::string& severity, const std::string& category, const std::string& title,
                             const std::string& summary, const std::vector<std::string>& evidence,
                             const std::vector<std::string>& solutions, const std::vector<std::string>& relatedMods,
                             int exitCode) const {
    std::string idSource = instanceId + "|" + sourceFile + "|" + category + "|" + title + "|" + summary +
                           (evidence.empty() ? "" : evidence[0]);
    Json report{{"id", "diag-" + Sha1(idSource).substr(0, 12)}, {"instanceId", instanceId},
                {"instanceName", instanceName}, {"createdAt", NowIso()}, {"sourceFile", sourceFile},
                {"severity", severity}, {"category", category}, {"title", title}, {"summary", summary},
                {"evidence", evidence}, {"solutions", solutions}, {"relatedMods", relatedMods}};
    if (exitCode != 0) report["exitCode"] = exitCode;
    return report;
}

std::vector<std::string> Diagnostics::CollectRelatedMods(const std::string& text, const std::vector<Json>& mods) const {
    std::vector<std::string> related;
    std::string lower = ToLower(text);
    for (const auto& m : mods) {
        std::vector<std::string> candidates = {m.value("primaryId", ""), m.value("name", ""), m.value("filename", "")};
        bool found = false;
        for (const auto& c : candidates) {
            if (c.size() < 3) continue;
            if (lower.find(ToLower(c)) != std::string::npos) {
                found = true;
                break;
            }
        }
        if (found) {
            std::string label = m.value("name", m.value("primaryId", ""));
            if (std::find(related.begin(), related.end(), label) == related.end()) related.push_back(label);
        }
        if (related.size() >= 6) break;
    }
    return related;
}

std::vector<std::string> Diagnostics::ExtractEvidence(const std::string& text, const std::vector<std::string>& patterns,
                                                      int maxLines) const {
    std::vector<std::string> out;
    for (const auto& line : SplitLines(text)) {
        auto lower = ToLower(line);
        bool match = false;
        for (const auto& p : patterns) {
            if (lower.find(ToLower(p)) != std::string::npos) {
                match = true;
                break;
            }
        }
        if (match) {
            std::string clean = Trim(line);
            if (clean.size() > 320) clean = clean.substr(0, 320) + "…";
            if (std::find(out.begin(), out.end(), clean) == out.end()) out.push_back(clean);
            if ((int)out.size() >= maxLines) break;
        }
    }
    return out;
}

std::vector<Json> Diagnostics::AnalyzeText(const std::string& text, const std::string& instanceId,
                                           const std::string& instanceName, const std::string& sourceFile,
                                           bool crashFile, int exitCode, const std::vector<Json>& mods) {
    std::vector<Json> reports;
    auto lower = ToLower(text);
    Diagnostics helper(nullptr, nullptr, nullptr);
    auto related = helper.CollectRelatedMods(text, mods);
    auto make = [&](const std::string& severity, const std::string& category, const std::string& title,
                    const std::string& summary, const std::vector<std::string>& patterns,
                    const std::vector<std::string>& solutions) {
        auto evidence = helper.ExtractEvidence(text, patterns, 5);
        reports.push_back(helper.MakeReport(instanceId, instanceName, sourceFile, severity, category, title, summary,
                                            evidence, solutions, related, exitCode));
    };

    bool memory = ContainsAny(lower, {"OutOfMemoryError", "Java heap space", "Metaspace", "Direct buffer memory",
                                      "GC overhead limit exceeded", "insufficient memory for the Java Runtime"});
    if (memory) {
        make("critical", "memory", "内存不足（Java 堆或直接内存耗尽）",
             "游戏运行期间 Java 内存不足，常见于大型整合包、高分辨率光影或分配的最大内存过小。",
             {"OutOfMemoryError", "Java heap space", "Metaspace", "Direct buffer memory", "GC overhead limit exceeded", "insufficient memory"},
             {"在实例设置中提高最大内存（-Xmx），例如大型整合包分配 6144–8192 MB；同时保留至少 1 GB 给系统。",
              "关闭浏览器、视频播放器、其他游戏等占用内存的程序后重试。",
              "确认使用的是 64 位 Java；32 位 Java 无法使用超过约 1.5 GB 的堆内存。",
              "若为 Direct buffer memory / Metaspace 不足，检查光影与模组数量，必要时在 JVM 参数中增加 -XX:MaxDirectMemorySize=1G 或 -XX:MaxMetaspaceSize=512M。",
              "降低渲染距离、关闭光影或减少大型内容模组后再测试。"});
    }

    if (ContainsAny(lower, {"UnsupportedClassVersionError", "compiled by a more recent version of the Java Runtime",
                            "class file version", "Unsupported major.minor version"})) {
        std::string specific = FirstMatchingLine(text, {"UnsupportedClassVersionError", "class file version", "compiled by a more recent version"});
        make("critical", "java", "Java 版本不匹配",
             "游戏或模组使用了比当前 Java 更新的字节码，当前 Java 版本过旧。" +
                 (specific.empty() ? "" : " 错误特征：" + TruncateText(specific, 180)) +
                 " 提示：class file version 52=Java 8、55=Java 11、61=Java 17、65=Java 21、69=Java 25。",
             {"UnsupportedClassVersionError", "compiled by a more recent version", "class file version", "Unsupported major.minor version"},
             {"在「设置 → Java 运行时」中查看该版本所需的 Java 主版本，并选择对应的 java.exe。",
              "Minecraft 1.20.5 及以上通常需要 Java 21；1.18–1.20.4 通常需要 Java 17；1.17 需要 Java 16+；1.16.5 及更早版本建议 Java 8。",
              "安装正确版本的 64 位 Java 后，在实例设置的「Java 版本」中选择它。",
              "也可以参考诊断维护页的「实例体检」Java 项，确认所需版本与当前版本。"});
    }

    bool mixin = ContainsAny(lower, {"Mixin apply failed", "MixinApplyError", "InjectionError", "MixinTransformerError",
                                     "mixin.injection", "Mixin config", "ModLoadingException", "Mod loading has failed",
                                     "Missing or unsupported mandatory dependencies", "Duplicate mods", "ModResolutionException",
                                     "fml.modloading", "InvalidModFileException"});
    if (mixin) {
        std::string title = "模组冲突或 Mixin 注入失败";
        if (lower.find("duplicate mods") != std::string::npos) title = "检测到重复模组";
        else if (lower.find("missing or unsupported mandatory dependencies") != std::string::npos) title = "缺少模组依赖或依赖版本不兼容";
        else if (lower.find("optifine") != std::string::npos) title = "OptiFine 与其他模组冲突";
        make("error", "mod-conflict", title,
             "日志中包含模组加载、依赖解析或 Mixin 注入失败信息。通常是两个模组修改了同一个游戏类，或缺少必需的前置模组。" +
                 (related.empty() ? "" : " 可能涉及：" + Join(related, "、") + "。"),
             {"Mixin apply failed", "MixinApplyError", "InjectionError", "ModLoadingException", "Mod loading has failed",
              "Missing or unsupported mandatory dependencies", "Duplicate mods", "ModResolutionException", "InvalidModFileException", "fml.modloading"},
             {"打开本页的「模组关系」视图，检查缺失依赖、重复模组和冲突提示，优先安装/启用缺失的前置模组。",
              "如果最近新增了模组，请逐个禁用新增项，用二分法定位导致崩溃的模组。",
              "安装与当前 Minecraft 版本、加载器（Fabric/Forge/NeoForge/Quilt）完全匹配的模组版本。",
              "遇到 OptiFine + Fabric 组合时，尝试改用 Sodium + Iris，或移除与 OptiFine 冲突的优化模组。",
              "删除模组目录中同名的旧版本 JAR，避免重复模组。"});
    }

    // Normal launch logs always contain lines such as "OpenGL Vendor: NVIDIA Corporation".
    // Match only real failure signatures here so a healthy launch is not reported as a crash.
    if (ContainsAny(lower, {"GLFW error", "Pixel format not accelerated", "GL_INVALID_",
                            "EXCEPTION_ACCESS_VIOLATION", "Failed to create window", "Couldn't create window",
                            "CreateWindow failed", "wglCreateContext", "wglMakeCurrent failed", "OpenGL error",
                            "Unable to initialize OpenGL", "does not appear to support OpenGL", "Failed to initialize GLFW"})) {
        make("error", "graphics", "显卡驱动或 OpenGL 异常",
             "游戏在创建窗口或初始化渲染时失败，可能与显卡驱动、OpenGL 支持或光影模组有关。",
             {"GLFW error", "Pixel format not accelerated", "GL_INVALID_", "EXCEPTION_ACCESS_VIOLATION",
              "Failed to create window", "Couldn't create window", "CreateWindow failed", "wglCreateContext",
              "wglMakeCurrent failed", "OpenGL error", "Unable to initialize OpenGL", "does not appear to support OpenGL",
              "Failed to initialize GLFW"},
             {"更新 NVIDIA / AMD / Intel 显卡驱动，并重启电脑。",
              "在显卡控制面板中确保 javaw.exe 使用独立显卡运行。",
              "打开启动器日志或显卡驱动设置，检查显卡是否支持该 Minecraft 版本所需的 OpenGL 版本。",
              "暂时移除光影或渲染优化模组（如 Iris、Sodium、OptiFine）后重试。",
              "远程桌面或虚拟机环境可能缺少硬件 OpenGL 支持，请尝试在本机显示环境启动。"});
    }

    if (ContainsAny(lower, {"UnsatisfiedLinkError", "Can't load library", "org.lwjgl.system.Library",
                            "Failed to load native library", "no lwjgl", "GLFW: Failed to load library"})) {
        make("error", "natives", "本地库 (Natives) 或依赖库加载失败",
             "游戏无法加载 LWJGL/OpenGL 本地动态库，常见原因是 Natives 文件缺失损坏、Java 架构不匹配或压缩包损坏。",
             {"UnsatisfiedLinkError", "Can't load library", "org.lwjgl.system.Library", "Failed to load native library", "GLFW: Failed to load library"},
             {"在诊断维护页点击「一键修复」，重新下载并解压该类实例的 Natives。",
              "确认使用的是 64 位 Java（大多数现代 Minecraft 版本需要 64 位运行时）。",
              "删除临时目录中旧的 lwjgl 文件或重新安装对应版本/加载器组件。",
              "若仅特定版本出现，请在实例组件中更换加载器版本后重试。"});
    }

    if (ContainsAny(lower, {"ClassNotFoundException: net.minecraft.client.main.Main",
                            "Could not find or load main class", "NoClassDefFoundError: cpw/mods",
                            "NoClassDefFoundError: net/fabricmc", "NoClassDefFoundError: org/quiltmc",
                            "java.lang.NoClassDefFoundError: net/minecraft", "Failed to download", "FileNotFoundException"})) {
        make("error", "missing-files", "核心文件或加载器组件缺失",
             "游戏主类或启动所需运行库不存在，可能是安装未完成、库文件被删除，或加载器组件不完整。",
             {"ClassNotFoundException", "Could not find or load main class", "NoClassDefFoundError", "Failed to download", "FileNotFoundException"},
             {"在诊断维护页点击「一键修复」，自动重新下载缺失的客户端、运行库、OptiFine/Forge 等关键文件。",
              "如果修复后仍失败，请打开实例详情 → 组件，移除并重新安装对应的加载器组件。",
              "检查安全软件是否隔离了 libraries 或 versions 目录中的文件。",
              "确认实例组件与 Minecraft 版本匹配（例如 Forge 必须对应正确的游戏版本）。"});
    }

    if (ContainsAny(lower, {"ZipException", "invalid LOC header", "zip END header not found", "Error reading zip file",
                            "Invalid or corrupt jarfile", "java.util.zip.ZipFile"})) {
        make("error", "corrupt", "模组或资源文件损坏",
             "JAR / ZIP 压缩包无法读取，通常是下载中断、磁盘写入错误或文件版本冲突造成的。",
             {"ZipException", "invalid LOC header", "zip END header not found", "Error reading zip file", "Invalid or corrupt jarfile"},
             {"在模组页找到最近新增或更新的文件，删除后重新下载。",
              "在诊断维护页执行「一键修复」修复核心文件；模组文件可重新从资源页安装。",
              "检查磁盘空间与安全软件，确认下载的 JAR 没有被截断。"});
    }

    if (ContainsAny(lower, {"Failed to login: Invalid token", "Invalid session", "AuthenticationException",
                            "Failed to verify username", "Invalid credentials", "会话已过期", "登录已过期"})) {
        make("warning", "auth", "登录会话失效",
             "游戏无法验证当前账户会话，可能是访问令牌过期、系统时间不准确，或离线/正版验证方式与服务器要求不一致。",
             {"Failed to login: Invalid token", "Invalid session", "AuthenticationException", "Failed to verify username", "Invalid credentials", "登录已过期"},
             {"在账户页重新登录或刷新对应账户（微软 / Yggdrasil / Yggdrasil Connect）。",
              "校准 Windows 系统时间与网络时间。",
              "确认实例的验证方式设置：正版服务器需使用正版账户；离线服务器请切换为离线账户模式，必要时解除/调整验证锁定。"});
    }

    if (crashFile && lower.find("hs_err_pid") != std::string::npos) {
        make("critical", "jvm", "Java 虚拟机发生本地崩溃（hs_err）",
             "Java 虚拟机本身崩溃，通常与显卡驱动、本地库或 JVM 参数有关，而非普通的游戏异常。",
             {"SIGSEGV", "EXCEPTION_ACCESS_VIOLATION", "Problematic frame", "Current thread", "Native frames", "A fatal error has been detected"},
             {"更新显卡驱动，并确认没有混用不同版本的 LWJGL/Natives。",
              "移除最近安装的模组或光影后重试。",
              "检查自定义 JVM 参数；如使用了不稳定的 -XX 参数，请先恢复默认。",
              "尝试安装与 Minecraft 版本匹配的官方 OpenJDK/Temurin。"});
    }

    if (reports.empty() && (crashFile || exitCode != 0)) {
        std::string firstError = FirstMatchingLine(text, {"exception", "error", "fatal", "crash", "Caused by"});
        make(crashFile ? "error" : "warning", "crash", crashFile ? "游戏发生未分类的崩溃" : "游戏异常退出",
             firstError.empty() ? ("游戏进程异常退出（退出码 " + std::to_string(exitCode) + "），但日志中没有匹配到常见错误模式。")
                                : ("游戏异常退出，首个异常线索：" + TruncateText(firstError, 220)),
             {"exception", "error", "fatal", "Caused by", "crash"},
             {"查看「诊断维护 → 日志查看器」中的完整日志，重点检查最先出现的 Caused by / Exception 行。",
              "在模组页暂时禁用最近新增的模组，或在实例组件中切换到原版后测试，以确定问题来源。",
              "检查 Java 版本与实例要求是否一致，并在诊断维护页执行实例体检和一键修复。",
              "如果问题持续出现，可将本页导出的诊断报告反馈给整合包作者或模组作者。"});
    }
    return reports;
}

void Diagnostics::AddReportsToHistory(const Json& reports) {
    if (!reports.is_array()) return;
    std::set<std::string> existing;
    for (const auto& r : store_->Histories())
        if (r.is_object() && r.contains("id")) existing.insert(r.value("id", ""));
    // Add oldest first so the newest report ends up at the top of the history list.
    std::vector<Json> fresh;
    for (const auto& r : reports) {
        if (!r.is_object()) continue;
        auto id = r.value("id", "");
        if (existing.insert(id).second) fresh.push_back(r);
    }
    for (auto it = fresh.rbegin(); it != fresh.rend(); ++it) store_->AddHistory(*it);
}

Json Diagnostics::AnalyzeSingleInstance(const std::string& instanceId) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    const auto gameDir = store_->GameDir(instanceId);
    const std::string name = inst.value("name", instanceId);
    Json modListing = mods_->List(instanceId);
    std::vector<Json> mods;
    for (const auto& m : modListing["mods"]) mods.push_back(m);
    struct ScanFile { fs::path path; std::string label; bool crash; };
    std::vector<ScanFile> scan;
    std::error_code ec;
    auto logsDir = gameDir / L"logs";
    if (fs::exists(logsDir, ec)) {
        for (auto& entry : fs::directory_iterator(logsDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            auto nameLower = ToLower(PathUtf8(entry.path().filename()));
            if (nameLower == "hbc-game.log" || nameLower == "latest.log" || nameLower == "debug.log" ||
                nameLower == "fml-client-latest.log" || StartsWith(nameLower, "forge") && EndsWith(nameLower, ".log") ||
                StartsWith(nameLower, "fabric") && EndsWith(nameLower, ".log")) {
                scan.push_back({entry.path(), "logs/" + PathUtf8(entry.path().filename()), nameLower != "hbc-game.log" && nameLower != "latest.log"});
            }
        }
    }
    auto crashDir = gameDir / L"crash-reports";
    if (fs::exists(crashDir, ec)) {
        std::vector<fs::directory_entry> crashFiles;
        for (auto& entry : fs::directory_iterator(crashDir, ec))
            if (entry.is_regular_file(ec)) crashFiles.push_back(entry);
        std::sort(crashFiles.begin(), crashFiles.end(), [](const auto& a, const auto& b) {
            return FileMtimeMsD(a.path()) > FileMtimeMsD(b.path());
        });
        for (size_t i = 0; i < crashFiles.size() && i < 10; ++i)
            scan.push_back({crashFiles[i].path(), "crash-reports/" + PathUtf8(crashFiles[i].path().filename()), true});
    }
    for (auto& entry : fs::directory_iterator(gameDir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        auto lowerName = ToLower(PathUtf8(entry.path().filename()));
        if (StartsWith(lowerName, "hs_err_pid") && EndsWith(lowerName, ".log"))
            scan.push_back({entry.path(), PathUtf8(entry.path().filename()), true});
    }
    std::sort(scan.begin(), scan.end(), [](const ScanFile& a, const ScanFile& b) {
        return FileMtimeMsD(a.path) > FileMtimeMsD(b.path);
    });
    Json reports = Json::array();
    int scanned = 0;
    for (const auto& file : scan) {
        auto text = ReadTail(file.path, 2 * 1024 * 1024);
        if (text.empty()) {
            // Empty latest.log from a freshly launched game is normal; skip.
            ++scanned;
            continue;
        }
        ++scanned;
        bool hsErr = ToLower(PathUtf8(file.path.filename())).find("hs_err_pid") != std::string::npos;
        auto found = AnalyzeText(text, instanceId, name, hsErr ? file.label : file.label, file.crash || hsErr, 0, mods);
        for (auto& r : found) reports.push_back(std::move(r));
    }
    Json out{{"reports", reports}, {"scannedFiles", scanned}, {"generatedAt", NowIso()}};
    AddReportsToHistory(reports);
    return out;
}

Json Diagnostics::Analyze(const std::string& instanceId) {
    if (!instanceId.empty()) return AnalyzeSingleInstance(instanceId);
    Json all = Json::array();
    int scanned = 0;
    for (const auto& inst : store_->ListInstances()) {
        auto r = AnalyzeSingleInstance(inst.value("id", ""));
        scanned += r.value("scannedFiles", 0);
        for (auto& item : r["reports"]) all.push_back(item);
    }
    return Json{{"reports", all}, {"scannedFiles", scanned}, {"generatedAt", NowIso()}};
}

Json Diagnostics::History(const std::string& instanceId) {
    Json out = Json::array();
    for (const auto& r : store_->Histories()) {
        if (!instanceId.empty() && r.value("instanceId", "") != instanceId) continue;
        out.push_back(r);
    }
    return Json{{"reports", out}};
}

Json Diagnostics::Health(const std::string& instanceId) {
    Json check = versions_->CheckFiles(instanceId);
    Json inst = store_->GetInstance(instanceId);
    Json items = check.value("items", Json::array());
    int required = check.value("javaMajor", 0);
    auto settings = store_->Settings();
    std::string configured = inst.is_null() ? "" : inst.value("javaPath", "");
    if (configured.empty()) configured = settings.value("javaPath", "");
    std::vector<JavaInfo> detected = JavaDetector::Detect(configured.empty() ? std::vector<std::string>{} : std::vector<std::string>{configured});
    Json javaInfo = Json();
    if (detected.empty()) {
        items.push_back(Json{{"id", "java"}, {"label", "Java 运行时"}, {"status", "missing"},
                             {"detail", "未检测到可用的 Java。请安装 Java 并在设置中指定。"}, {"repairable", false}});
        javaInfo = Json{{"path", ""}, {"major", 0}, {"required", required}, {"compatible", false},
                        {"note", "未检测到 Java"}};
    } else {
        JavaInfo chosen = detected.front();
        if (required > 0) {
            bool exact = false;
            for (const auto& info : detected)
                if (info.major == required) {
                    chosen = info;
                    exact = true;
                    break;
                }
            (void)exact;
        }
        bool configuredFound = configured.empty();
        if (!configured.empty()) {
            for (const auto& info : detected)
                if (IEquals(PathUtf8(U8Path(info.path).parent_path()), PathUtf8(U8Path(configured).parent_path()))) {
                    chosen = info;
                    configuredFound = true;
                }
        }
        bool compatible = required == 0 || chosen.major == required;
        std::string note = compatible ? ("Java " + chosen.version + " 符合该版本要求（" + (chosen.vendor.empty() ? "OpenJDK" : chosen.vendor) + "）")
                                      : ("该实例需要 Java " + std::to_string(required) + "，当前选择的是 Java " + chosen.version +
                                         "。请在设置或实例设置中更换 Java。");
        if (!configuredFound && !configured.empty()) note += "（设置中的 Java 路径不可用，已回退到自动检测结果）";
        items.push_back(Json{{"id", "java"}, {"label", "Java 运行时"}, {"status", compatible ? "ok" : "missing"},
                             {"detail", note}, {"repairable", false}});
        javaInfo = Json{{"path", chosen.path}, {"major", chosen.major}, {"required", required},
                        {"compatible", compatible}, {"note", note}};
    }
    int total = 0, good = 0;
    for (const auto& item : items) {
        auto status = item.value("status", "");
        if (status == "ok") {
            ++total;
            ++good;
        } else if (status == "warn") {
            ++total;
            ++good;
        } else {
            ++total;
        }
    }
    int score = total > 0 ? (int)(100.0 * good / total) : 100;
    Json out{{"score", score}, {"items", items}, {"java", javaInfo}, {"instanceId", instanceId}};
    if (check.contains("brokenFiles")) out["brokenFiles"] = check["brokenFiles"];
    return out;
}

Json Diagnostics::Logs(const std::string& instanceId, const std::string& requestedFile, int requestedLines) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    auto gameDir = store_->GameDir(instanceId);
    struct LogFile { fs::path path; std::string name, kind; };
    std::vector<LogFile> files;
    std::error_code ec;
    auto addDir = [&](const fs::path& dir, const std::string& kind, bool allFiles) {
        if (!fs::exists(dir, ec)) return;
        for (auto& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            auto lower = ToLower(PathUtf8(entry.path().filename()));
            if (!allFiles && !(EndsWith(lower, ".log") || EndsWith(lower, ".txt"))) continue;
            files.push_back({entry.path(), PathUtf8(entry.path().filename()), kind});
        }
    };
    addDir(gameDir / L"logs", "game", false);
    addDir(gameDir / L"crash-reports", "crash", true);
    if (fs::exists(gameDir, ec)) {
        for (auto& entry : fs::directory_iterator(gameDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            auto lower = ToLower(PathUtf8(entry.path().filename()));
            if (StartsWith(lower, "hs_err_pid") && EndsWith(lower, ".log"))
                files.push_back({entry.path(), PathUtf8(entry.path().filename()), "jvm"});
        }
    }
    files.push_back({store_->LogsDir() / L"launcher.log", "launcher.log", "launcher"});
    std::sort(files.begin(), files.end(), [](const LogFile& a, const LogFile& b) {
        int pa = a.kind == "crash" ? 0 : a.kind == "jvm" ? 1 : a.kind == "game" ? 2 : 3;
        int pb = b.kind == "crash" ? 0 : b.kind == "jvm" ? 1 : b.kind == "game" ? 2 : 3;
        if (pa != pb) return pa < pb;
        return FileMtimeMsD(a.path) > FileMtimeMsD(b.path);
    });
    Json fileList = Json::array();
    for (const auto& f : files) {
        if (!FileExists(f.path)) continue;
        fileList.push_back(Json{{"name", f.name}, {"path", PathUtf8(f.path)}, {"kind", f.kind},
                                {"size", FileSize(f.path)}, {"mtime", FileMtimeMsD(f.path)}});
    }
    const LogFile* chosen = nullptr;
    if (!requestedFile.empty()) {
        for (const auto& f : files) {
            if (!FileExists(f.path)) continue;
            if (f.name == requestedFile || PathUtf8(f.path) == requestedFile) {
                chosen = &f;
                break;
            }
        }
        if (!chosen) throw AppError("LOG_NOT_FOUND", "找不到指定的日志文件（仅允许读取该实例的游戏日志、崩溃报告与启动器日志）");
    } else {
        // Prefer the actual gameplay log over an older crash report when opening the viewer.
        for (const auto& f : files)
            if (FileExists(f.path) && (f.name == "hbc-game.log" || f.name == "latest.log")) {
                chosen = &f;
                break;
            }
        if (!chosen)
            for (const auto& f : files)
                if (FileExists(f.path)) {
                    chosen = &f;
                    break;
                }
    }
    std::string content;
    if (chosen) {
        content = ReadTail(chosen->path, 1024 * 1024);
        int limit = std::clamp(requestedLines, 50, 2000);
        auto lines = SplitLines(content);
        if ((int)lines.size() > limit) lines.erase(lines.begin(), lines.end() - limit);
        content = Join(lines, "\n");
    }
    return Json{{"files", fileList}, {"current", chosen ? chosen->name : ""}, {"content", content}};
}

Json Diagnostics::ExportReport(const std::string& instanceId, const std::string& path) {
    Json inst;
    std::string id = instanceId;
    if (id.empty()) {
        auto instances = store_->ListInstances();
        if (!instances.empty()) {
            inst = instances[0];
            id = inst.value("id", "");
        }
    } else {
        inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    }
    Json reports = Json::array();
    for (const auto& h : store_->Histories())
        if (id.empty() || h.value("instanceId", "") == id) reports.push_back(h);
    if (reports.empty() && !id.empty()) reports = AnalyzeSingleInstance(id)["reports"];
    Json health = id.empty() ? Json() : Health(id);
    Json listing = id.empty() ? Json{{"mods", Json::array()}} : mods_->List(id);
    int embeddedCount = 0;
    std::ostringstream md;
    md << "# Hite Birth Craft 诊断报告\n\n";
    md << "- 生成时间：" << NowIso() << "\n";
    md << "- 实例：" << (inst.is_null() ? "（无）" : inst.value("name", "") + "（" + id + "）") << "\n";
    if (!inst.is_null())
        md << "- 版本：" << inst.value("versionId", "") << " / 加载器：" << inst["loader"].value("type", "vanilla") << " "
           << inst["loader"].value("version", "") << "\n";
    if (!health.is_null()) md << "- 实例体检评分：" << health.value("score", 0) << " / 100\n";
    md << "- 诊断条目数：" << reports.size() << "\n\n";
    md << "## 一、问题诊断\n\n";
    if (reports.empty()) md << "未发现问题。\n\n";
    int idx = 0;
    for (const auto& r : reports) {
        md << "### " << ++idx << ". " << r.value("title", "") << "\n\n";
        md << "- 严重程度：" << r.value("severity", "") << "，类别：" << r.value("category", "") << "\n";
        md << "- 来源文件：" << r.value("sourceFile", "") << "\n\n";
        md << r.value("summary", "") << "\n\n";
        if (r.contains("evidence") && r["evidence"].is_array() && !r["evidence"].empty()) {
            md << "**证据**\n\n```text\n";
            for (const auto& e : r["evidence"]) md << e.get<std::string>() << "\n";
            md << "```\n\n";
        }
        if (r.contains("solutions") && r["solutions"].is_array()) {
            md << "**解决建议**\n\n";
            for (const auto& s : r["solutions"]) md << "- " << s.get<std::string>() << "\n";
            md << "\n";
        }
        if (r.contains("relatedMods") && r["relatedMods"].is_array() && !r["relatedMods"].empty())
            md << "**可能相关的模组**：" << Join(r["relatedMods"].get<std::vector<std::string>>(), "、") << "\n\n";
    }
    if (!health.is_null()) {
        md << "## 二、实例体检\n\n";
        md << "| 项目 | 状态 | 说明 | 可自动修复 |\n|---|---|---|---|\n";
        for (const auto& item : health.value("items", Json::array())) {
            md << "| " << item.value("label", "") << " | " << item.value("status", "") << " | "
               << ReplaceAll(item.value("detail", ""), "|", "\\|") << " | " << (item.value("repairable", false) ? "是" : "否") << " |\n";
        }
        md << "\n";
    }
    md << "## 三、模组与内嵌依赖（Jar-in-Jar）\n\n";
    md << "| 文件 | 模组 ID | 名称 | 版本 | 状态 | 内嵌依赖 |\n|---|---|---|---|---|---|\n";
    for (const auto& m : listing["mods"]) {
        std::vector<std::string> nested;
        for (const auto& n : m.value("nested", Json::array())) {
            nested.push_back(n.value("id", "") + "@" + n.value("version", ""));
            ++embeddedCount;
        }
        md << "| " << m.value("filename", "") << " | " << m.value("primaryId", "") << " | " << m.value("name", "") << " | "
           << m.value("version", "") << " | " << (m.value("enabled", true) ? "启用" : "禁用") << " | "
           << ReplaceAll(Join(nested, ", "), "|", "\\|") << " |\n";
    }
    if (listing["mods"].empty()) md << "| （无模组） | | | | | |\n";
    md << "\n## 四、日志片段（最近的启动器游戏日志尾部）\n\n";
    if (!id.empty()) {
        fs::path logPath = store_->GameDir(id) / L"logs" / L"hbc-game.log";
        auto tail = ReadTail(logPath, 200 * 1024);
        if (tail.empty()) tail = "(没有 hbc-game.log)";
        md << "```text\n" << tail << "\n```\n";
    }
    md << "\n---\n由 Hite Birth Craft Launcher 自动生成。\n";
    fs::path target;
    if (path.empty()) {
        std::string baseName = id.empty() ? "diagnostics" : SanitizeFilename(id + "-" + inst.value("name", "instance"));
        target = store_->ExportsDir() / (U8Path("diagnostics-" + baseName + "-" + RandomHex(3)) .wstring() + L".md");
    } else {
        target = U8Path(path);
    }
    EnsureDir(target.parent_path());
    if (!WriteTextAtomic(target, md.str())) throw AppError("IO_ERROR", "无法写入诊断报告：" + PathUtf8(target));
    return Json{{"path", PathUtf8(target)}, {"cancelled", false}, {"reportCount", reports.size()},
                {"embeddedModCount", embeddedCount}};
}

} // namespace hbc

#include "launcher.hpp"
#include "crypto.hpp"
#include "http.hpp"
#include "java.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <set>
#include <sstream>

namespace hbc {

namespace {

std::string ExpandPlaceholders(std::string value, const std::map<std::string, std::string>& vars) {
    for (const auto& [key, replacement] : vars) {
        value = ReplaceAll(value, "${" + key + "}", replacement);
    }
    return value;
}

std::vector<std::string> CollectArguments(const Json& argList, const Json& features,
                                          const std::map<std::string, std::string>& vars,
                                          const std::map<std::string, std::string>& replacements) {
    std::vector<std::string> out;
    if (!argList.is_array()) return out;
    for (const auto& entry : argList) {
        if (entry.is_string()) {
            out.push_back(entry.get<std::string>());
        } else if (entry.is_object() && entry.contains("value")) {
            if (entry.contains("rules") && !Versions::RulesAllow(entry["rules"], features)) continue;
            if (entry["value"].is_string()) {
                out.push_back(entry["value"].get<std::string>());
            } else if (entry["value"].is_array()) {
                for (const auto& v : entry["value"])
                    if (v.is_string()) out.push_back(v.get<std::string>());
            }
        }
    }
    for (auto& arg : out) {
        arg = ExpandPlaceholders(arg, vars);
        for (const auto& [key, value] : replacements) {
            arg = ReplaceAll(arg, "${" + key + "}", value);
            arg = ReplaceAll(arg, "%" + key + "%", value);
        }
    }
    return out;
}

std::string JavaVersionError(const JavaInfo& java, int required) {
    return "该实例需要 Java " + std::to_string(required) + "，但当前选择的是 Java " +
           (java.version.empty() ? std::to_string(java.major) : java.version) + "（" + java.path +
           "）。请在设置或实例设置中选择匹配的 Java。";
}

std::string FirstMissingDetail(const std::vector<std::string>& missing) {
    std::string out;
    int n = 0;
    for (const auto& m : missing) {
        if (n++ >= 5) break;
        if (!out.empty()) out += "、";
        out += m;
    }
    if (missing.size() > 5) out += " 等 " + std::to_string(missing.size()) + " 个文件";
    return out;
}

} // namespace

Launcher::Launcher(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, EventEmitter emitter,
                   AccountPreparer prepareAccount, ExitAnalyzer analyzeOnExit)
    : store_(std::move(store)), versions_(std::move(versions)), emitter_(std::move(emitter)),
      prepareAccount_(std::move(prepareAccount)), analyzeOnExit_(std::move(analyzeOnExit)) {}

Launcher::~Launcher() { Shutdown(); }

void Launcher::SetEmitter(EventEmitter emitter) {
    std::lock_guard<std::mutex> lock(emitMutex_);
    emitter_ = std::move(emitter);
}

void Launcher::SetCallbacks(AccountPreparer prepareAccount, ExitAnalyzer analyzeOnExit) {
    std::lock_guard<std::mutex> lock(mutex_);
    prepareAccount_ = std::move(prepareAccount);
    analyzeOnExit_ = std::move(analyzeOnExit);
}

void Launcher::Emit(const std::string& event, const Json& data) {
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(emitMutex_);
        emitter = emitter_;
    }
    if (!emitter) emitter = [](const std::string&, const Json&) {};
    if (emitter) emitter(event, data);
}

void Launcher::Shutdown() {
    if (shuttingDown_.exchange(true)) return;
    // Do not kill running games when the launcher exits; monitor threads are detached
    // and hold their own shared ownership of all data they need.
    std::vector<std::shared_ptr<RunningGame>> games;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [id, state] : running_) games.push_back(state);
        running_.clear();
    }
    for (auto& state : games) {
        // Closing the read end makes the blocking ReadFile return so the detached reader
        // can finish; it still waits on the game process without blocking shutdown.
        if (state->readPipe) {
            CloseHandle(state->readPipe);
            state->readPipe = nullptr;
        }
    }
}

Json Launcher::BuildLaunchSpec(const std::string& instanceId) {
    auto settings = store_->Settings();
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    const std::string baseId = inst.value("versionId", "");
    std::string loaderVid = inst.value("loaderVersionId", "");
    const std::string launchVersionId = loaderVid.empty() ? baseId : loaderVid;
    const std::string loaderType = inst["loader"].value("type", "vanilla");
    Json chain = versions_->ResolveChain(launchVersionId);
    const auto shared = store_->SharedDir();
    const auto gameDir = store_->GameDir(instanceId);

    // Account selection: an instance can pin a profile and optionally lock it.
    std::string accountId = inst.value("authProfileId", "");
    if (accountId.empty()) accountId = store_->ActiveAccountId();
    if (accountId.empty()) throw AppError("ACCOUNT_NOT_FOUND", "请先添加并选择一个账户");
    auto rawAccount = store_->FindAccount(accountId);
    if (!rawAccount) throw AppError("ACCOUNT_NOT_FOUND", "实例指定的账户不存在，请在账户页重新选择");
    Json account = rawAccount.value();
    if (prepareAccount_) account = prepareAccount_(accountId);
    if (account.is_null() || account.value("accessToken", "").empty())
        throw AppError("ACCOUNT_NOT_READY", "账户凭据不可用，请重新登录该账户");

    // Java resolution and version check.
    std::string configuredJava = inst.value("javaPath", "");
    if (configuredJava.empty()) configuredJava = settings.value("javaPath", "");
    auto detected = JavaDetector::Detect(configuredJava.empty() ? std::vector<std::string>{} : std::vector<std::string>{configuredJava});
    if (detected.empty()) {
        throw AppError("JAVA_NOT_FOUND",
                       "未检测到 Java 运行时。请安装 Java 后，在设置或实例设置中指定 java.exe。");
    }
    int requiredJava = 8;
    if (chain.contains("javaVersion") && chain["javaVersion"].is_object())
        requiredJava = chain["javaVersion"].value("majorVersion", 8);
    JavaInfo chosen;
    bool foundConfigured = false;
    if (!configuredJava.empty()) {
        for (const auto& info : detected) {
            if (IEquals(PathUtf8(U8Path(info.path).parent_path()), PathUtf8(U8Path(configuredJava).parent_path()))) {
                chosen = info;
                foundConfigured = true;
                break;
            }
        }
        if (!foundConfigured) {
            auto probe = JavaDetector::Probe(U8Path(configuredJava));
            if (!probe) throw AppError("JAVA_NOT_FOUND", "无法执行指定的 Java：" + configuredJava);
            chosen = *probe;
        }
    } else {
        bool exact = false;
        for (const auto& info : detected) {
            if (info.major == requiredJava) {
                chosen = info;
                exact = true;
                break;
            }
        }
        if (!exact) chosen = detected.front();
    }
    if (chosen.major != requiredJava) {
        throw AppError("JAVA_VERSION_MISMATCH", JavaVersionError(chosen, requiredJava),
                       {{"required", requiredJava}, {"actual", chosen.major}, {"javaPath", chosen.path}});
    }
    std::string windowMode = inst.value("javaWindow", "");
    if (windowMode.empty()) windowMode = settings.value("javaWindow", "javaw");
    std::string javaExe = JavaDetector::WindowModeExecutable(chosen.path, windowMode != "java");
    if (!FileExists(U8Path(javaExe))) javaExe = chosen.path;

    // Check client, libraries and assets.
    std::vector<std::string> missing;
    auto clientJar = shared / L"versions" / Wide(baseId) / (Wide(baseId) + L".jar");
    bool needsClient = chain.contains("downloads") && chain["downloads"].is_object() &&
                       chain["downloads"].contains("client") && chain["downloads"]["client"].is_object();
    if (needsClient && !FileExists(clientJar)) missing.push_back("versions/" + baseId + "/" + baseId + ".jar");
    auto libs = versions_->ResolveLibraries(chain);
    std::vector<std::string> classpath;
    std::set<std::string> cpSeen;
    for (const auto& lib : libs) {
        auto file = shared / U8Path(lib.relPath);
        if (!FileExists(file)) {
            missing.push_back(lib.relPath);
            continue;
        }
        if (!lib.native) {
            auto key = ToLower(PathUtf8(file));
            if (cpSeen.insert(key).second) classpath.push_back(PathUtf8(file));
        }
    }
    if (needsClient) {
        auto key = ToLower(PathUtf8(clientJar));
        if (cpSeen.insert(key).second) classpath.push_back(PathUtf8(clientJar));
    }
    std::string assetIndexId = chain.value("assets", "legacy");
    if (chain.contains("assetIndex") && chain["assetIndex"].is_object())
        assetIndexId = chain["assetIndex"].value("id", assetIndexId);
    auto assetIndexFile = shared / L"assets" / L"indexes" / (Wide(assetIndexId) + L".json");
    if (chain.contains("assetIndex") && chain["assetIndex"].is_object() && !FileExists(assetIndexFile))
        missing.push_back("assets/indexes/" + assetIndexId + ".json");
    if (!missing.empty()) {
        throw AppError("MISSING_FILES", "实例缺少关键文件：" + FirstMissingDetail(missing) + "。请执行诊断修复或重新安装。",
                       {{"missing", missing}, {"instanceId", instanceId}});
    }

    const std::string nativesKey = (loaderType == "labymod" && !loaderVid.empty()) ? loaderVid : baseId;
    const auto nativesDir = shared / L"natives" / Wide(nativesKey);
    std::error_code ec;
    fs::create_directories(nativesDir, ec);
    const auto assetsDir = shared / L"assets";
    int minMb = settings.value("memoryMinMb", 512);
    int maxMb = settings.value("memoryMaxMb", 4096);
    const bool hasInstanceMemory = inst["memoryMinMb"].is_number() || inst["memoryMaxMb"].is_number();
    if (settings.value("autoMemory", true) && !hasInstanceMemory) {
        MEMORYSTATUSEX mem{};
        mem.dwLength = sizeof(mem);
        if (GlobalMemoryStatusEx(&mem) && mem.ullTotalPhys > 0) {
            const int totalMb = static_cast<int>(mem.ullTotalPhys / (1024 * 1024));
            maxMb = std::clamp((totalMb / 2 / 512) * 512, 1024, 16384);
            minMb = std::min(512, maxMb);
        }
    }
    if (inst["memoryMinMb"].is_number()) minMb = inst["memoryMinMb"].get<int>();
    if (inst["memoryMaxMb"].is_number()) maxMb = inst["memoryMaxMb"].get<int>();
    if (maxMb < minMb) maxMb = minMb;
    if (settings.value("lockMemory", false)) minMb = maxMb;
    const std::string versionName = launchVersionId;
    std::string accountType = account.value("type", "offline");
    std::string userType = accountType == "microsoft" ? "msa" : accountType == "offline" ? "legacy" : "mojang";
    std::string accessToken = account.value("accessToken", "");
    if (accountType == "offline") accessToken = "0";
    std::map<std::string, std::string> vars{
        {"auth_player_name", account.value("name", "Player")},
        {"version_name", versionName},
        {"game_directory", PathUtf8(gameDir)},
        {"assets_root", PathUtf8(assetsDir)},
        {"game_assets", PathUtf8(assetsDir / L"virtual" / Wide(assetIndexId))},
        {"assets_index_name", assetIndexId},
        {"auth_uuid", ReplaceAll(account.value("uuid", ""), "-", "")},
        {"auth_access_token", accessToken},
        {"clientid", account.value("clientId", settings.value("microsoftClientId", ""))},
        {"auth_xuid", account.value("xuid", "0")},
        {"user_type", userType},
        {"version_type", inst.value("versionType", chain.value("type", "release"))},
        {"user_properties", "{}"},
        {"natives_directory", PathUtf8(nativesDir)},
        {"launcher_name", "HiteBirthCraft"},
        {"launcher_version", "1.5.1"},
        {"library_directory", PathUtf8(shared / L"libraries")},
        {"classpath_separator", ";"},
        {"classpath", Join(classpath, ";")},
        {"resolution_width", "854"},
        {"resolution_height", "480"},
        {"quickPlayPath", PathUtf8(store_->Root() / L"quickplay")},
        {"quickPlaySingleplayer", ""},
        {"quickPlayMultiplayer", inst.value("quickJoin", "")},
        {"quickPlayRealms", ""},
    };
    std::map<std::string, std::string> replacements;
    if (inst.contains("replacements") && inst["replacements"].is_object()) {
        for (auto it = inst["replacements"].begin(); it != inst["replacements"].end(); ++it) {
            if (it.value().is_string()) replacements[it.key()] = it.value().get<std::string>();
        }
    }
    Json features{{"is_demo_user", false}, {"has_custom_resolution", false},
                  {"is_quick_play_multiplayer", !inst.value("quickJoin", "").empty()}};
    std::vector<std::string> jvmArgs;
    std::vector<std::string> gameArgs;
    if (chain.contains("arguments") && chain["arguments"].is_object()) {
        const auto& args = chain["arguments"];
        if (args.contains("jvm")) {
            auto raw = CollectArguments(args["jvm"], features, vars, replacements);
            for (size_t i = 0; i < raw.size(); ++i) {
                const auto& a = raw[i];
                if (a == "-cp" || a == "-classpath") {
                    if (i + 1 < raw.size() && !StartsWith(raw[i + 1], "-")) ++i;
                    continue;
                }
                if (StartsWith(a, "-Djava.library.path=") || StartsWith(a, "-Dminecraft.launcher.brand=") ||
                    StartsWith(a, "-Dminecraft.launcher.version="))
                    continue;
                if (a.empty()) continue;
                jvmArgs.push_back(a);
            }
        }
        if (args.contains("game")) gameArgs = CollectArguments(args["game"], features, vars, replacements);
    }
    if (gameArgs.empty() && chain.contains("minecraftArguments") && chain["minecraftArguments"].is_string()) {
        auto raw = SplitCommandLine(chain["minecraftArguments"].get<std::string>());
        for (auto arg : raw) {
            arg = ExpandPlaceholders(arg, vars);
            for (const auto& [key, value] : replacements) arg = ReplaceAll(arg, "${" + key + "}", value);
            gameArgs.push_back(arg);
        }
    }
    // User JVM args and memory limits come after template args so they can override defaults.
    std::string combinedJvm = inst.value("jvmArgs", "").empty() ? settings.value("jvmArgs", "") : inst.value("jvmArgs", "");
    if (!Trim(combinedJvm).empty()) {
        for (auto arg : SplitCommandLine(combinedJvm)) {
            arg = ExpandPlaceholders(arg, vars);
            for (const auto& [key, value] : replacements) arg = ReplaceAll(arg, "${" + key + "}", value);
            jvmArgs.push_back(arg);
        }
    }
    // Keep the user's explicit -Xmx if supplied? No: the memory controls are authoritative.
    std::vector<std::string> finalJvm;
    for (const auto& a : jvmArgs) {
        if (StartsWith(a, "-Xms") || StartsWith(a, "-Xmx")) continue;
        finalJvm.push_back(a);
    }
    finalJvm.push_back("-Xms" + std::to_string(minMb) + "m");
    finalJvm.push_back("-Xmx" + std::to_string(maxMb) + "m");
    // PCL CE-style memory optimisation: tuned G1GC defaults. Users can disable this
    // switch from the home/settings panel; explicit JVM args are kept and still run
    // after these flags when they appear later in the argument list.
    if (settings.value("memoryOptimize", true)) {
        static const char* tunedG1[] = {
            "-XX:+UseG1GC", "-XX:+ParallelRefProcEnabled", "-XX:MaxGCPauseMillis=200",
            "-XX:+UnlockExperimentalVMOptions", "-XX:+DisableExplicitGC", "-XX:+AlwaysPreTouch",
            "-XX:G1NewSizePercent=30", "-XX:G1MaxNewSizePercent=40", "-XX:G1HeapRegionSize=8M",
            "-XX:G1ReservePercent=20", "-XX:G1HeapWastePercent=5", "-XX:G1MixedGCCountTarget=4",
            "-XX:InitiatingHeapOccupancyPercent=15", "-XX:G1MixedGCLiveThresholdPercent=90",
            "-XX:G1RSetUpdatingPauseTimePercent=5", "-XX:SurvivorRatio=32", "-XX:+PerfDisableSharedMem",
            "-XX:MaxTenuringThreshold=1"
        };
        for (const char* flag : tunedG1) finalJvm.push_back(flag);
    }
    finalJvm.push_back("-Djava.library.path=" + PathUtf8(nativesDir));
    finalJvm.push_back("-Dminecraft.launcher.brand=HiteBirthCraft");
    finalJvm.push_back("-Dminecraft.launcher.version=1.5.1");

    // Yggdrasil / Yggdrasil Connect need authlib-injector as a Java agent.
    if (accountType == "yggdrasil" || accountType == "yggdrasil_connect") {
        auto injector = store_->AuthlibInjectorPath();
        if (!FileExists(injector)) {
            throw AppError("AUTHLIB_MISSING",
                           "未找到 authlib-injector.jar，无法使用外置登录启动。请联网后重试，或重新保存账户以自动下载。");
        }
        finalJvm.push_back("-javaagent:" + PathUtf8(injector) + "=" + account.value("server", ""));
    }
    for (const auto& r : classpath) finalJvm.push_back(QuoteWindowsArg(r));
    // Build the final unquoted argument vector. Classpath is inserted as a single argument.
    std::vector<std::string> args;
    args.push_back(PathUtf8(U8Path(javaExe)));
    for (const auto& a : finalJvm) {
        if (a.size() > 1 && a.front() == '"' && a.back() == '"') {
            // Undo the temporary quoting applied to classpath elements above.
            std::string unquoted = a.substr(1, a.size() - 2);
            args.push_back(unquoted);
        } else {
            args.push_back(a);
        }
    }
    // The loop above inserted classpath entries, but we still need the -cp switch before them.
    // Rebuild the tail cleanly: template/user JVM args minus classpath, then -cp, classpath, main, game.
    args.clear();
    args.push_back(PathUtf8(U8Path(javaExe)));
    args.insert(args.end(), finalJvm.begin(), finalJvm.end() - (std::ptrdiff_t)classpath.size());
    args.push_back("-cp");
    args.push_back(Join(classpath, ";"));
    args.push_back(chain.value("mainClass", ""));
    if (chain.value("mainClass", "").empty()) throw AppError("LAUNCH_FAILED", "版本配置缺少 mainClass，无法启动");
    args.insert(args.end(), gameArgs.begin(), gameArgs.end());
    if (!inst.value("quickJoin", "").empty() && std::find(gameArgs.begin(), gameArgs.end(), "--quickPlayMultiplayer") == gameArgs.end()) {
        auto pos = args.end();
        args.insert(pos, {"--quickPlayMultiplayer", inst.value("quickJoin", "")});
    }
    std::string combinedGame = inst.value("gameArgs", "").empty() ? settings.value("gameArgs", "") : inst.value("gameArgs", "");
    if (!Trim(combinedGame).empty()) {
        for (auto arg : SplitCommandLine(combinedGame)) {
            arg = ExpandPlaceholders(arg, vars);
            for (const auto& [key, value] : replacements) arg = ReplaceAll(arg, "${" + key + "}", value);
            args.push_back(arg);
        }
    }
    return Json{{"instanceId", instanceId},
                {"versionId", launchVersionId},
                {"baseVersionId", baseId},
                {"javaPath", javaExe},
                {"javaMajor", chosen.major},
                {"requiredJava", requiredJava},
                {"accountId", accountId},
                {"accountType", accountType},
                {"args", args},
                {"gameDir", PathUtf8(gameDir)},
                {"classpath", classpath},
                {"nativesDir", PathUtf8(nativesDir)},
                {"assetsDir", PathUtf8(assetsDir)},
                {"assetIndex", assetIndexId},
                {"mainClass", chain.value("mainClass", "")},
                {"minMb", minMb},
                {"maxMb", maxMb}};
}

Json Launcher::Launch(const std::string& instanceId) {
    if (shuttingDown_) throw AppError("SHUTTING_DOWN", "应用正在退出");
    if (IsRunning(instanceId)) throw AppError("INSTANCE_RUNNING", "该实例已经在运行中");
    Json spec = BuildLaunchSpec(instanceId);
    Json inst = store_->GetInstance(instanceId);
    const auto& args = spec["args"].get_ref<const Json::array_t&>();
    std::vector<std::string> argList;
    argList.reserve(args.size());
    for (const auto& a : args)
        if (a.is_string()) argList.push_back(a.get<std::string>());
    if (argList.empty()) throw AppError("LAUNCH_FAILED", "启动命令为空");
    const fs::path gameDir = U8Path(spec.value("gameDir", ""));
    EnsureDir(gameDir / L"logs");
    auto logPath = gameDir / L"logs" / L"hbc-game.log";
    std::string commandLine = JoinWindowsArgs(argList);
    // Java 9+ supports @argfiles. Use one if the classpath would exceed the Windows command line limit.
    if (commandLine.size() > 30000) {
        if (spec.value("javaMajor", 0) < 9)
            throw AppError("COMMAND_TOO_LONG", "该实例的类路径过长，而 Java 8 不支持参数文件。请减少模组数量或改用 Java 9+。");
        auto argFile = store_->InstanceDir(instanceId) / L"hbc-java-args.txt";
        std::string content;
        for (size_t i = 1; i < argList.size(); ++i) content += QuoteWindowsArg(argList[i]) + "\n";
        WriteTextAtomic(argFile, content);
        commandLine = QuoteWindowsArg(argList[0]) + " @" + QuoteWindowsArg(PathUtf8(argFile));
    }

    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) throw AppError("LAUNCH_FAILED", "无法创建游戏日志管道");
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = Wide(commandLine);
    std::wstring appName = Wide(spec.value("javaPath", ""));
    BOOL ok = CreateProcessW(appName.c_str(), mutableCmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                             gameDir.c_str(), &si, &pi);
    DWORD createError = GetLastError();
    CloseHandle(writePipe);
    if (!ok) {
        CloseHandle(readPipe);
        throw AppError("LAUNCH_FAILED", "无法启动游戏进程：" + Utf8(Win32ErrorText(createError)));
    }
    CloseHandle(pi.hThread);

    auto state = std::make_shared<RunningGame>();
    state->instanceId = instanceId;
    state->pid = pi.dwProcessId;
    state->process = pi.hProcess;
    state->readPipe = readPipe;
    state->logPath = logPath;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        running_[instanceId] = state;
        lastInfo_[instanceId] = Json{{"pid", state->pid}, {"startedAt", NowIso()}, {"logPath", PathUtf8(logPath)}};
    }
    inst["playing"] = true;
    inst["lastPlayed"] = NowIso();
    auto savedInst = store_->SaveInstance(inst);
    store_->SetActiveInstance(instanceId);
    Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
    Emit("game.started", Json{{"instanceId", instanceId}, {"pid", state->pid}, {"startedAt", NowIso()},
                              {"logPath", PathUtf8(logPath)}});
    store_->Log("INFO", "launch", "启动实例 " + savedInst.value("name", instanceId) + "，PID=" +
                                          std::to_string(state->pid));

    // Monitor stdout/stderr, write a durable launcher-game log, emit events and analyze on exit.
    auto store = store_;
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(emitMutex_);
        emitter = emitter_;
    }
    std::thread monitor([state, store, logPath, instanceId, emitter, analyzeOnExit = analyzeOnExit_]() mutable {
        std::ofstream log(logPath, std::ios::binary | std::ios::trunc);
        auto writeLine = [&](const std::string& line) {
            if (log) {
                log << line << "\n";
                log.flush();
            }
        };
        writeLine("[HBC] 游戏进程已启动，PID=" + std::to_string(state->pid));
        std::string pending;
        std::array<char, 8192> buffer{};
        auto lastEmit = std::chrono::steady_clock::now();
        auto emitLine = [&](const std::string& line, bool force) {
            if (line.empty()) return;
            auto now = std::chrono::steady_clock::now();
            auto lower = ToLower(line);
            bool important = lower.find("error") != std::string::npos || lower.find("exception") != std::string::npos ||
                             lower.find("fatal") != std::string::npos || lower.find("crash") != std::string::npos ||
                             lower.find("warn") != std::string::npos;
            if (force || important ||
                std::chrono::duration_cast<std::chrono::milliseconds>(now - lastEmit).count() > 110) {
                lastEmit = now;
                emitter("game.log", Json{{"instanceId", instanceId}, {"line", line}});
            }
        };
        // Track read failures caused by Shutdown closing the pipe from another thread.
        for (;;) {
            DWORD got = 0;
            HANDLE pipe = state->readPipe;
            if (!pipe) break;
            BOOL ok = ReadFile(pipe, buffer.data(), (DWORD)buffer.size(), &got, nullptr);
            if (!ok || got == 0) break;
            pending.append(buffer.data(), got);
            for (;;) {
                auto nl = pending.find('\n');
                if (nl == std::string::npos) break;
                std::string line = pending.substr(0, nl);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                pending.erase(0, nl + 1);
                writeLine(line);
                emitLine(line, false);
            }
            if (pending.size() > 32768) {
                writeLine(pending);
                emitLine(pending, false);
                pending.clear();
            }
        }
        if (!pending.empty()) {
            writeLine(pending);
            emitLine(pending, true);
        }
        DWORD exitCode = 0;
        WaitForSingleObject(state->process, INFINITE);
        GetExitCodeProcess(state->process, &exitCode);
        state->exited = true;
        writeLine("[HBC] 游戏进程退出，退出码 " + std::to_string(exitCode));
        // Update instance state.
        try {
            auto inst = store->GetInstance(instanceId);
            if (!inst.is_null()) {
                inst["playing"] = false;
                store->SaveInstance(inst);
            }
        } catch (...) {}
        Json diagnosis = Json::array();
        if (analyzeOnExit) {
            try {
                diagnosis = analyzeOnExit(instanceId, (int)exitCode);
            } catch (...) {}
        }
        bool abnormal = exitCode != 0;
        if (!abnormal) {
            // A zero exit code can still follow a Java crash handler; any generated crash report is abnormal.
            if (diagnosis.is_array() && !diagnosis.empty()) {
                for (const auto& d : diagnosis)
                    if (d.value("severity", "") == "critical" || d.value("severity", "") == "error") abnormal = true;
            }
        }
        emitter("instances.changed", Json{{"instances", store->ListInstances()}});
        emitter("game.exit", Json{{"instanceId", instanceId}, {"code", exitCode}, {"abnormal", abnormal},
                                  {"diagnosis", diagnosis}});
        if (state->process) CloseHandle(state->process);
        if (state->readPipe) CloseHandle(state->readPipe);
        state->process = nullptr;
        state->readPipe = nullptr;
    });
    // Owned by shared state; never joined to avoid blocking app shutdown.
    monitor.detach();
    return Json{{"started", true}, {"instanceId", instanceId}, {"pid", state->pid},
                {"message", "游戏进程已启动"}, {"logPath", PathUtf8(logPath)}};
}

bool Launcher::Kill(const std::string& instanceId) {
    std::shared_ptr<RunningGame> state;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = running_.find(instanceId);
        if (it != running_.end()) state = it->second;
    }
    if (!state || state->exited) return false;
    return TerminateProcessTree(state->pid);
}

bool Launcher::IsRunning(const std::string& instanceId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = running_.find(instanceId);
    if (it == running_.end()) return false;
    return !it->second->exited && IsProcessAlive(it->second->pid);
}

std::vector<std::string> Launcher::RunningInstances() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> ids;
    for (auto& [id, state] : running_) {
        if (!state->exited && IsProcessAlive(state->pid)) ids.push_back(id);
    }
    return ids;
}

Json Launcher::LastLaunchInfo(const std::string& instanceId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = lastInfo_.find(instanceId);
    return it == lastInfo_.end() ? Json() : it->second;
}

} // namespace hbc

#include "core/accounts.hpp"
#include "core/archive.hpp"
#include "core/crypto.hpp"
#include "core/diagnostics.hpp"
#include "core/friends.hpp"
#include "core/http.hpp"
#include "core/java.hpp"
#include "core/launcher.hpp"
#include "core/modpacks.hpp"
#include "core/mods.hpp"
#include "core/music_bridge.hpp"
#include "core/servers.hpp"
#include "core/server_properties.hpp"
#include "core/forge_server.hpp"
#include "core/summary_translate.hpp"
#include "world_import.hpp"
#include "core/resources.hpp"
#include "core/store.hpp"
#include "core/tasks.hpp"
#include "core/util.hpp"
#include "core/versions.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <objbase.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

using namespace hbc;

namespace {

int gPassed = 0;
int gFailed = 0;

void Check(bool condition, const std::string& name, const std::string& detail = "") {
    if (condition) {
        ++gPassed;
        std::cout << "[PASS] " << name << "\n";
    } else {
        ++gFailed;
        std::cout << "[FAIL] " << name << (detail.empty() ? "" : " :: " + detail) << "\n";
    }
}

std::vector<uint8_t> MakeZip(const std::vector<std::pair<std::string, std::string>>& entries) {
    fs::path tmp = fs::temp_directory_path() / ("hbc-zip-" + RandomHex(5) + ".zip");
    ZipWriter writer;
    writer.Open(tmp);
    for (const auto& [name, data] : entries) writer.AddText(name, data);
    writer.Close();
    auto bytes = ReadBytes(tmp).value_or(std::vector<uint8_t>{});
    std::error_code ec;
    fs::remove(tmp, ec);
    return bytes;
}

class ResumeServer {
public:
    std::string payload;
    int port = 0;
    std::atomic<int> rangeRequests{0};
    std::atomic<int> okRequests{0};

    ResumeServer() {
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
        listenSocket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        bind(listenSocket_, (sockaddr*)&addr, sizeof(addr));
        int len = sizeof(addr);
        getsockname(listenSocket_, (sockaddr*)&addr, &len);
        port = ntohs(addr.sin_port);
        listen(listenSocket_, 8);
        thread_ = std::thread([this] { Loop(); });
    }
    ~ResumeServer() {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        closesocket(listenSocket_);
    }
    std::string Url() const { return "http://127.0.0.1:" + std::to_string(port) + "/resume.bin"; }

private:
    SOCKET listenSocket_ = INVALID_SOCKET;
    std::thread thread_;
    std::atomic<bool> stop_{false};

    void Loop() {
        while (!stop_) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(listenSocket_, &set);
            timeval tv{0, 100000};
            if (select(0, &set, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET client = accept(listenSocket_, nullptr, nullptr);
            if (client == INVALID_SOCKET) continue;
            std::string request;
            char buf[2048];
            while (request.find("\r\n\r\n") == std::string::npos) {
                int got = recv(client, buf, sizeof(buf), 0);
                if (got <= 0) break;
                request.append(buf, got);
            }
            long long start = 0;
            auto pos = request.find("Range: bytes=");
            if (pos != std::string::npos) {
                start = std::atoll(request.substr(pos + 13).c_str());
                ++rangeRequests;
            }
            bool partial = start > 0 && start < (long long)payload.size();
            std::string header = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
            header += "Content-Type: application/octet-stream\r\n";
            header += "Content-Length: " + std::to_string(payload.size() - (size_t)start) + "\r\n";
            if (partial) header += "Content-Range: bytes " + std::to_string(start) + "-" + std::to_string(payload.size() - 1) + "/" + std::to_string(payload.size()) + "\r\n";
            header += "Connection: close\r\n\r\n";
            send(client, header.data(), (int)header.size(), 0);
            size_t offset = (size_t)start;
            while (offset < payload.size()) {
                int chunk = (int)std::min<size_t>(16384, payload.size() - offset);
                int sent = send(client, payload.data() + offset, chunk, 0);
                if (sent <= 0) break;
                offset += sent;
            }
            ++okRequests;
            closesocket(client);
        }
    }
};

} // namespace

int main() {
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    fs::path root = fs::temp_directory_path() / ("hbc-selftest-" + RandomHex(5));
    fs::create_directories(root);
    auto store = std::make_shared<Store>(root / L"data");
    store->Load();
    EventEmitter sink = [](const std::string&, const Json&) {};

    // --- Crypto & utilities ---
    Check(Sha1("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d", "SHA-1(abc)");
    Check(Sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256(abc)");
    Check(Md5Hex("abc") == "900150983cd24fb0d6963f7d28e17f72", "MD5(abc)");
    Check(OfflineUuid("Steve") == "5627dd98e6be3c21b8a8e92344183641", "Offline UUID matches Minecraft's name-based UUID");
    std::string secret = "hbc-secret-token";
    Check(DpapiUnprotect(DpapiProtect(secret)) == secret, "DPAPI round-trip");
    auto decodedUnicode = Base64Decode(Base64Encode("Hello, 世界"));
    Check(decodedUnicode && std::string(decodedUnicode->begin(), decodedUnicode->end()) == "Hello, 世界", "Base64 Unicode round-trip");
    auto split = SplitCommandLine("\"C:\\Program Files\\Java\\bin\\javaw.exe\" -Xmx2G \"--name=Hello World\"");
    Check(split.size() == 3 && split[2] == "--name=Hello World", "Command-line quote parsing");
    Check(SplitCommandLine(JoinWindowsArgs({"a b", "c\"d", "plain"})).size() == 3, "Windows argument quoting round-trip");

    // --- Version range logic & loader helpers ---
    Check(VersionSatisfies("1.21.1", ">=1.20 <1.22"), "Version constraint: AND range");
    Check(!VersionSatisfies("2.0.0", "^1.2"), "Version constraint: caret major mismatch");
    Check(VersionSatisfies("1.2.9", "~1.2.3") && !VersionSatisfies("1.3.0", "~1.2.3"), "Version constraint: tilde range");
    Check(VersionSatisfies("1.20.1", "[1.20,1.21)") && !VersionSatisfies("1.21", "[1.20,1.21)"), "Version constraint: Maven interval");
    Check(Versions::MavenToPath("net.fabricmc:fabric-loader:0.16.0") == "net/fabricmc/fabric-loader/0.16.0/fabric-loader-0.16.0.jar", "Maven coordinate to path");
    Json rules = Json::array({
        Json{{"action", "allow"}, {"os", {{"name", "windows"}}}},
        Json{{"action", "disallow"}, {"os", {{"name", "osx"}}}},
        Json{{"action", "disallow"}, {"features", {{"is_demo_user", true}}}},
    });
    Check(Versions::RulesAllow(rules) && !Versions::RulesAllow(rules, Json{{"is_demo_user", true}}), "Library/argument rules evaluation");
    Json lib1{{"name", "com.example:demo:1.0"}};
    lib1["downloads"] = Json{{"artifact", Json{{"path", "com/example/demo/1.0/demo-1.0.jar"},
                                               {"url", "https://libraries.minecraft.net/com/example/demo/1.0/demo-1.0.jar"},
                                               {"sha1", ""}, {"size", 10}}}};
    Json lib2{{"name", "com.example:demo-natives:1.0"}};
    lib2["natives"] = Json{{"windows", "natives-windows"}};
    Json nativeArtifact{{"path", "com/example/demo-natives/1.0/demo-natives-1.0-natives-windows.jar"},
                        {"url", "https://libraries.minecraft.net/x.jar"}, {"size", 20}};
    lib2["downloads"] = Json{{"classifiers", Json{{"natives-windows", nativeArtifact}}}};
    Json lib3{{"name", "com.example:other-os:1.0"}};
    lib3["rules"] = Json::array({Json{{"action", "allow"}, {"os", Json{{"name", "osx"}}}}});
    lib3["downloads"] = Json{{"artifact", Json{{"path", "other.jar"}, {"url", "https://libraries.minecraft.net/other.jar"}}}};
    Json libMeta{{"libraries", Json::array({lib1, lib2, lib3})}};
    Versions versions(*store, sink);
    auto libs = versions.ResolveLibraries(libMeta);
    Check(libs.size() == 2 && libs[1].native && libs[0].relPath == "libraries/com/example/demo/1.0/demo-1.0.jar", "ResolveLibraries filters rules and keeps native classifiers");
    auto manifestList = versions.List(Json{{"limit", 8}, {"type", "release"}});
    Check(!manifestList["versions"].empty() && manifestList["latest"].contains("release"), "Version manifest is seeded and listed");

    // --- Archive ---
    hbc::TestWorldImport(Check);
    Check(TranslateSummary(Json{{"text","简体中文"},{"target","zh-TW"}}).at("text") == "簡體中文", "Convert a local summary without network");
    bool badLanguage = false;
    try { TranslateSummary(Json{{"text","Test"},{"target","invalid"}}); }
    catch (const AppError& e) { badLanguage = e.code == "INVALID_PARAMS"; }
    Check(badLanguage, "Reject unknown summary translation target");
    auto zipBytes = MakeZip({{"folder/hello.txt", "hello world"}, {"data.json", "{\"ok\":true}"}});
    ZipReader zipReader;
    Check(zipReader.OpenBytes(zipBytes) && zipReader.ReadText("folder/hello.txt").value_or("") == "hello world", "ZIP reader reads entries from memory");
    fs::path extractDir = root / L"extract";
    fs::path zipFile = root / L"sample.zip";
    WriteBytesAtomic(zipFile, zipBytes.data(), zipBytes.size());
    Check(ZipExtractTo(zipFile, extractDir) && ReadText(extractDir / L"folder" / L"hello.txt").value_or("") == "hello world", "ZIP extraction writes files");
    Check(!IsSafeArchivePath("../evil.txt") && !IsSafeArchivePath("C:\\evil.txt") && IsSafeArchivePath("mods/ok.jar"), "ZIP path traversal guard");

    // --- Store, settings, instances, accounts ---
    auto defaults = store->Settings();
    Check(defaults.value("theme", "") == "dark" && defaults.value("downloadMirror", "") == "bmclapi", "Default settings loaded");
    auto updated = store->UpdateSettings(Json{{"theme", "light"}, {"memoryMaxMb", 8192}, {"glassBlur", 999}, {"unknownKey", 1}});
    Check(updated.value("theme", "") == "light" && updated.value("memoryMaxMb", 0) == 8192 && updated.value("glassBlur", 0.0) <= 44.0 && !updated.contains("unknownKey"), "Settings update persists, clamps and filters unknown keys");
    for (const std::string theme : {"fresh", "cyberpunk", "blossom", "system"}) {
        store->UpdateSettings(Json{{"theme", theme}, {"backgroundPreset", "voxel-night"}});
        Store reopened(store->Root());
        reopened.Load();
        Check(reopened.Settings()["theme"] == theme && reopened.Settings()["backgroundPreset"] == "voxel-night",
              "Restore theme and wallpaper: " + theme);
    }
    Check(store->UpdateSettings(Json{{"theme", "unknown"}})["theme"] == "dark", "Reject unknown theme");
    auto protocols = MusicBridge(Json{{"action", "status"}});
    Check(protocols["lx"].is_boolean() && protocols["ceru"].is_boolean(), "Read local music protocol status");
    for (auto request : {Json{{"player", "lx"}, {"action", "search"}, {"query", " "}},
                         Json{{"player", "ceru"}, {"action", "search"}},
                         Json{{"player", "lx"}, {"action", "install"}}}) {
        bool denied = false;
        try { MusicBridge(request); } catch (const AppError& e) { denied = e.code == "INVALID_PARAMS"; }
        Check(denied, "Reject unsupported music operation without opening a player");
    }
    {
        ServerManager servers(root);
        TaskContext context;
        for (int flags = 0; flags < 3; ++flags) {
            bool denied = false;
            try { servers.Create(Json{{"eulaAccepted", bool(flags & 1)}, {"privacyAccepted", bool(flags & 2)}}, context); }
            catch (const AppError& e) { denied = e.code == "CONSENT_REQUIRED"; }
            Check(denied && servers.List()["servers"].empty(), "Require both confirmations before provisioning");
        }
        for (const std::string engine : {"paper", "purpur", "fabric", "forge", "neoforge", "arclight", "mohist", "banner"}) {
            bool rejected = false;
            try { servers.Create(Json{{"name","test"},{"version","1.21.1"},{"engine",engine},
                                      {"eulaAccepted",true},{"privacyAccepted",true}}, context); }
            catch (const AppError& e) { rejected = e.code == "CONSENT_REQUIRED"; }
            Check(rejected, "Explicit third-party permission: " + engine);
        }
        bool invalidBuild = false;
        try { ForgeServerArgs(root, "forge", "../build"); }
        catch (const AppError& e) { invalidBuild = e.code == "FORGE_BUILD_INVALID"; }
        Check(invalidBuild && ForgeServerArgs(root, "neoforge", "21.1.268").filename() == L"win_args.txt",
              "Validate Forge and NeoForge launch coordinates");
    }
    {
        auto id = GuidString();
        auto dir = root / "servers" / id;
        EnsureDir(dir);
        WriteTextAtomic(dir / "server.jar", "offline-fixture");
        WriteTextAtomic(dir / "eula.txt", "# no server software");
        WriteTextAtomic(dir / "server.properties", "# preserve\r\ncustom=keep\r\nrcon.password=not-visible\r\nmotd=old\r\n");
        Json meta{{"id",id},{"name","fixture"},{"version","1.21.1"},{"port",25572},{"javaMajor",21},
                  {"jarSize",15},{"sha1",Sha1("offline-fixture")}};
        WriteTextAtomic(dir / "server.json", meta.dump());
        ServerManager servers(root);
        Check(servers.List()["servers"][0]["engine"] == "vanilla", "Migrate v1.3 vanilla metadata");
        Json request{{"id",id}};
        auto initial = servers.Properties(request);
        Check(initial["fields"].size() >= 26 && initial.dump().find("not-visible") == std::string::npos,
              "Property descriptions without leaking hidden fields");
        request["revision"] = initial.at("revision");
        for (auto key : {"online-mode", "server-port", "enable-rcon", "view-distance"}) {
            request["changes"] = Json{{key,"99999"}};
            bool denied = false;
            try { servers.Properties(request); } catch (const AppError& e) { denied = e.code == "INVALID_ARGUMENT"; }
            Check(denied, std::string("Reject invalid setting: ") + key);
        }
        request["changes"] = Json{{"motd", "欢迎\n🌿"}, {"view-distance", "7"}};
        request["port"] = 4444; request["lan"] = true;
        servers.Properties(request);
        auto saved = servers.Properties(Json{{"id", id}});
        auto text = ReadText(dir / "server.properties").value_or("");
        Check(saved["values"]["motd"] == "欢迎\n🌿" && saved["values"]["view-distance"] == "7" &&
              text.find("# preserve\r\ncustom=keep") != std::string::npos && text.find("server-port=25572") != std::string::npos &&
              text.find("server-ip=127.0.0.1") != std::string::npos, "Preserve unknown options and enforce managed port/address");
        bool conflict = false;
        try { servers.Properties(request); } catch (const AppError& e) { conflict = e.code == "SERVER_PROPERTIES_CONFLICT"; }
        Check(conflict, "Prevent stale configuration overwrite");
        bool stopped = false;
        try { servers.Tunnel(Json{{"id",id},{"action","start"}}); }
        catch (const AppError& e) { stopped = e.code == "SERVER_NOT_READY"; }
        Check(stopped && !servers.Tunnel(Json{{"id",id},{"action","status"}}).at("running").get<bool>(),
              "No tunnel for stopped server");
    }
    {
        // Installation folders are validated before any network request.
        ServerManager pathValidator(root / L"folder-validation");
        TaskContext context;
        auto rejects = [&](const Json& extra, const std::string& expectedCode) {
            Json input{{"name", "folder-check"}, {"version", "1.21.1"},
                       {"eulaAccepted", true}, {"privacyAccepted", true}};
            for (const auto& [key, value] : extra.items()) input[key] = value;
            try { pathValidator.Create(input, context); }
            catch (const AppError& e) { return e.code == expectedCode; }
            return false;
        };
        Check(rejects(Json{{"installDir", "relative-server-folder"}}, "INVALID_INSTALL_DIR"),
              "Reject relative server installation folder before network access");
        auto occupied = root / L"occupied-server-install";
        EnsureDir(occupied);
        WriteTextAtomic(occupied / L"keep.txt", "user data");
        Check(rejects(Json{{"installDir", PathUtf8(occupied)}}, "INSTALL_DIR_NOT_EMPTY") &&
              ReadText(occupied / L"keep.txt").value_or("") == "user data",
              "Reject non-empty server folder and leave its files unchanged");
        Check(rejects(Json{{"installDir", PathUtf8(root / L"folder-validation" / L"servers" / L"nested")}}, "INSTALL_DIR_RESERVED"),
              "Keep the default server root separate from custom installations");
        Check(pathValidator.List()["servers"].empty(), "No server is registered after rejected install locations");
    }
    {
        auto dataDir = root / L"custom-location-manager";
        auto customDir = root / L"AnyPlace" / L"我的服务器";
        auto customId = GuidString();
        EnsureDir(customDir);
        WriteTextAtomic(customDir / L"server.jar", "custom-folder-fixture");
        WriteTextAtomic(customDir / L"eula.txt", "# synthetic fixture");
        WriteTextAtomic(customDir / L"server.properties", "motd=custom-folder-fixture\n");
        Json meta{{"id", customId}, {"name", "custom folder fixture"}, {"version", "1.21.1"},
                  {"port", 25574}, {"javaMajor", 21}, {"jarSize", FileSize(customDir / L"server.jar")},
                  {"sha1", Sha1File(customDir / L"server.jar")}};
        WriteTextAtomic(customDir / L"server.json", meta.dump());
        auto invalidId = GuidString();
        auto invalidDir = root / L"invalid-server-location";
        EnsureDir(invalidDir);
        WriteTextAtomic(invalidDir / L"server.json", meta.dump()); // wrong id for this registry entry
        Json locations{{customId, PathUtf8(customDir)}, {invalidId, PathUtf8(invalidDir)},
                       {GuidString(), PathUtf8(root / L"missing-folder")}};
        WriteTextAtomic(dataDir / L"server-locations.json", Json{{"version", 1}, {"locations", locations}}.dump());
        ServerManager customServers(dataDir);
        auto list = customServers.List()["servers"];
        bool foundCustom = false;
        if (list.size() == 1 && list[0].value("id", "") == customId)
            foundCustom = list[0].value("directory", "") == PathUtf8(customDir);
        Check(foundCustom, "Reload a server directly from its user-selected installation folder");
        Check(customServers.Properties(Json{{"id", customId}}).at("values").value("motd", "") == "custom-folder-fixture",
              "Open properties for a server in a custom folder");
        ServerManager reopened(dataDir);
        Check(reopened.List()["servers"].size() == 1, "Custom server location persists after restart");
    }
    {
        auto directStore = std::make_shared<Store>(root / L"direct-game-dir-store");
        directStore->Load();
        auto customGame = root / L"MyGames" / L".minecraft";
        EnsureDir(customGame);
        auto direct = directStore->CreateInstance("direct game dir", "1.21.1", "release",
                                                  Json{{"type", "vanilla"}, {"version", ""}}, "🌿", "test", false, PathUtf8(customGame));
        Check(direct.value("gameDirMode", "") == "custom" && ToLower(direct.value("gameDir", "")) == ToLower(PathUtf8(customGame)) &&
              fs::exists(customGame / L"saves"), "Use an exact user-selected .minecraft directory");
    }
    auto inst = store->CreateInstance("测试实例", "1.21.1", "release", Json{{"type", "fabric"}, {"version", "0.16.0"}}, "🌿", "冒险", true);
    Check(!inst.value("id", "").empty() && fs::exists(store->GameDir(inst.value("id", ""))), "CreateInstance creates isolated game directory");
    std::string instanceId = inst.value("id", "");
    Json baseMeta{{"id", "1.21.1"}, {"type", "release"}, {"mainClass", "net.minecraft.client.main.Main"},
                  {"javaVersion", {{"majorVersion", 21}}}, {"libraries", Json::array()}, {"assets", "17"}};
    fs::path fakeVersionDir = store->SharedDir() / L"versions" / L"1.21.1";
    EnsureDir(fakeVersionDir);
    WriteTextAtomic(fakeVersionDir / L"1.21.1.json", baseMeta.dump(2));
    auto accounts = std::make_shared<Accounts>(store, sink);
    auto added = accounts->AddOffline("Tester_1");
    Check(added["account"].value("name", "") == "Tester_1" && added["accounts"].size() >= 2, "Add offline account");
    bool rejected = false;
    try { accounts->AddOffline("a b"); } catch (const AppError& e) { rejected = e.code == "INVALID_USERNAME"; }
    Check(rejected, "Offline username validation rejects invalid names");
    auto prepared = accounts->PrepareForLaunch(added["account"].value("id", ""));
    Check(prepared.value("accessToken", "") == "0" && prepared.value("type", "") == "offline", "Offline account prepares without token");
    Check(store->ToggleFavorite("modrinth:AANobbMI") && store->IsFavorite("modrinth:AANobbMI"), "Favorites toggle and persist");

    // --- Mod metadata, enable/disable, ordering, relations ---
    auto mods = std::make_shared<Mods>(store, sink);
    std::string nestedJson = R"({"schemaVersion":1,"id":"nestedlib","version":"1.2.3","name":"Nested Lib"})";
    auto nestedBytes = MakeZip({{"fabric.mod.json", nestedJson}});
    {
        fs::path tmp = root / L"outer-alpha.zip";
        ZipWriter writer;
        writer.Open(tmp);
        writer.AddText("fabric.mod.json", R"({"schemaVersion":1,"id":"alpha","version":"1.0.0","name":"Alpha Mod","description":"Test alpha","authors":["HBC"],"depends":{"fabricloader":">=0.15.0","minecraft":"1.21.1","missinglib":">=1.0.0"}})");
        writer.AddData("META-INF/jars/nestedlib.jar", nestedBytes.data(), nestedBytes.size());
        writer.Close();
        CopyFileTo(tmp, store->GameDir(instanceId) / L"mods" / L"alpha-1.0.jar");
    }
    {
        fs::path tmp = root / L"beta.zip";
        ZipWriter writer;
        writer.Open(tmp);
        writer.AddText("META-INF/mods.toml", "modLoader=\"javafml\"\nloaderVersion=\"[47,)\"\n[[mods]]\nmodId=\"beta\"\nversion=\"2.0.0\"\ndisplayName=\"Beta Forge\"\ndescription='''A test Forge mod'''\nauthors=[\"HBC\"]\n[[dependencies.beta]]\nmodId=\"alpha\"\nmandatory=true\nversionRange=\"[1.0,2.0)\"\nordering=\"AFTER\"\nside=\"BOTH\"\n");
        writer.Close();
        CopyFileTo(tmp, store->GameDir(instanceId) / L"mods" / L"beta-2.0.jar");
    }
    auto listing = mods->List(instanceId);
    Check(listing["mods"].size() == 2 && listing["counts"].value("total", 0) == 2, "Mod scanning lists jars");
    bool hasNested = false, alphaFound = false, betaFound = false;
    for (const auto& m : listing["mods"]) {
        if (m.value("primaryId", "") == "alpha") {
            alphaFound = m.value("name", "") == "Alpha Mod" && !m["nested"].empty();
            if (!m["nested"].empty() && m["nested"][0].value("id", "") == "nestedlib") hasNested = true;
        }
        if (m.value("primaryId", "") == "beta") betaFound = m.value("name", "") == "Beta Forge" && !m["dependencies"].empty();
    }
    Check(alphaFound && hasNested, "Fabric metadata & Jar-in-Jar nested parsing");
    Check(betaFound, "Forge mods.toml metadata parsing");
    auto relations = mods->Relations(instanceId);
    Check(relations["summary"].value("embedded", 0) >= 1 && relations["summary"].value("missing", 0) >= 1, "Relations detect nested dependencies and missing required mods");
    bool hasConflictIssue = false;
    for (const auto& issue : relations["issues"])
        if (issue.value("code", "") == "MISSING_DEPENDENCY" && issue.value("modId", "") == "missinglib") hasConflictIssue = true;
    Check(hasConflictIssue, "Relations report missing dependency with Chinese hint");

    // Forge mod declares a hard dependency on Fabric "alpha": the jar-level scanner doesn't know loaders, so this should be satisfied.
    auto disabled = mods->Bulk(instanceId, "disable", {"alpha-1.0.jar"});
    bool alphaDisabled = false;
    for (const auto& m : disabled["mods"]) if (m.value("canonicalName", "") == "alpha-1.0.jar") alphaDisabled = !m.value("enabled", true);
    Check(alphaDisabled && fs::exists(store->GameDir(instanceId) / L"mods" / L"alpha-1.0.jar.disabled"), "Bulk disable renames .jar.disabled");
    auto relDisabled = mods->Relations(instanceId);
    bool disabledIssue = false;
    for (const auto& issue : relDisabled["issues"])
        if (issue.value("code", "") == "DEPENDENCY_DISABLED" && issue.value("modId", "") == "alpha") disabledIssue = true;
    Check(disabledIssue, "Relations report disabled required dependency");
    auto enabled = mods->Bulk(instanceId, "enable", {"alpha-1.0.jar.disabled"});
    Check(fs::exists(store->GameDir(instanceId) / L"mods" / L"alpha-1.0.jar"), "Bulk enable restores original file");
    auto reordered = mods->Reorder(instanceId, {"beta-2.0.jar", "alpha-1.0.jar"}, true);
    bool orderApplied = reordered.value("applied", false) &&
                        fs::exists(store->GameDir(instanceId) / L"mods" / L"001_beta-2.0.jar") &&
                        fs::exists(store->GameDir(instanceId) / L"mods" / L"002_alpha-1.0.jar");
    Check(orderApplied, "Apply mod order renames files with numeric prefixes");
    auto locked = mods->Bulk(instanceId, "lock", {"002_alpha-1.0.jar"});
    bool alphaLocked = false;
    for (const auto& m : locked["mods"]) if (m.value("canonicalName", "") == "002_alpha-1.0.jar") alphaLocked = m.value("locked", false);
    Check(alphaLocked, "Per-mod update lock");

    // --- Diagnostics ---
    auto oomReports = Diagnostics::AnalyzeText("java.lang.OutOfMemoryError: Java heap space\n at net.minecraft.client.Main.run(Main.java:1)", instanceId, "测试实例", "logs/latest.log", false, 1,
                                               {Json{{"primaryId", "alpha"}, {"name", "Alpha Mod"}, {"filename", "002_alpha-1.0.jar"}}});
    Check(!oomReports.empty() && oomReports[0].value("title", "").find("内存不足") != std::string::npos, "Diagnostics recognizes OutOfMemoryError in Chinese");
    auto javaReports = Diagnostics::AnalyzeText("java.lang.UnsupportedClassVersionError: net/minecraft/client/Main has been compiled by a more recent version of the Java Runtime (class file version 65.0)", instanceId, "测试实例", "logs/latest.log", false, 1, {});
    Check(!javaReports.empty() && javaReports[0].value("category", "") == "java", "Diagnostics recognizes Java version mismatch");
    auto mixinReports = Diagnostics::AnalyzeText("Mixin apply failed: mixin from alpha failed injection into sodium\nMod loading has failed", instanceId, "测试实例", "crash-reports/crash-1.txt", true, 1,
                                                 {Json{{"primaryId", "alpha"}, {"name", "Alpha Mod"}, {"filename", "002_alpha-1.0.jar"}}});
    bool modConflict = false;
    for (const auto& r : mixinReports) if (r.value("category", "") == "mod-conflict") modConflict = true;
    Check(modConflict && !mixinReports[0]["relatedMods"].empty(), "Diagnostics recognizes Mixin/mod conflicts and links related mods");
    WriteTextAtomic(store->GameDir(instanceId) / L"logs" / L"latest.log", "java.lang.OutOfMemoryError: Java heap space\n");
    auto sharedVersions = std::make_shared<Versions>(*store, sink);
    auto diagnostics = std::make_shared<Diagnostics>(store, sharedVersions, mods);
    auto health = diagnostics->Health(instanceId);
    Check(health["items"].is_array() && !health["items"].empty() && health.contains("score"), "Instance health check returns items and score");
    auto reportPath = root / L"diag-report.md";
    auto exported = diagnostics->ExportReport(instanceId, PathUtf8(reportPath));
    auto reportText = ReadText(reportPath).value_or("");
    Check(FileExists(reportPath) && reportText.find("内存不足") != std::string::npos && reportText.find("内嵌依赖") != std::string::npos, "Diagnostic report export includes cause and Jar-in-Jar info");
    Check(exported.value("embeddedModCount", 0) >= 1, "Diagnostic export counts embedded mods");
    auto logData = diagnostics->Logs(instanceId, "latest.log", 100);
    Check(logData.value("current", "") == "latest.log" && logData.value("content", "").find("OutOfMemoryError") != std::string::npos, "Log viewer reads game log");

    // --- Modpack exports ---
    WriteTextAtomic(store->GameDir(instanceId) / L"config" / L"test.txt", "config-data");
    auto resources = std::make_shared<Resources>(store, sharedVersions, mods, sink);
    auto modpacks = std::make_shared<Modpacks>(store, sharedVersions, mods, resources, sink);
    auto mmcPath = root / L"export-mmc.zip";
    auto mmc = modpacks->Export(instanceId, "mmc", PathUtf8(mmcPath));
    ZipReader mmcReader;
    bool mmcOk = mmcReader.OpenFile(mmcPath) && mmcReader.HasEntry("instance.cfg") && mmcReader.HasEntry("mmc-pack.json") &&
                 mmcReader.HasEntry(".minecraft/config/test.txt") && modpacks->DetectFormat(mmcPath) == "multimc";
    Check(mmcOk, "MultiMC export contains instance.cfg, mmc-pack.json and .minecraft payload");
    auto hbcPath = root / L"export-hbc.zip";
    modpacks->Export(instanceId, "hbcpack", PathUtf8(hbcPath));
    ZipReader hbcReader;
    bool hbcOk = hbcReader.OpenFile(hbcPath) && hbcReader.HasEntry("hbcpack.json") && hbcReader.HasEntry(".minecraft/config/test.txt");
    Check(hbcOk, "HBC native pack export");
    auto mrPath = root / L"export.mrpack";
    modpacks->Export(instanceId, "mrpack", PathUtf8(mrPath));
    ZipReader mrReader;
    bool mrOk = mrReader.OpenFile(mrPath) && mrReader.HasEntry("modrinth.index.json") && mrReader.HasEntry("overrides/config/test.txt") &&
                modpacks->DetectFormat(mrPath) == "mrpack";
    Json mrIndex;
    if (mrOk) mrIndex = Json::parse(mrReader.ReadText("modrinth.index.json").value_or(std::string("{}")));
    Check(mrOk && mrIndex.value("dependencies", Json::object()).value("fabric-loader", "") == "0.16.0", "Modrinth mrpack export includes loader dependency and overrides");

    // --- Friends room codes ---
    std::string code = Friends::EncodeRoomCode("192.168.1.20", 25565);
    auto [host, port] = Friends::DecodeRoomCode(code);
    Check(host == "192.168.1.20" && port == 25565 && StartsWith(code, "HBC1-"), "Friend room code round-trip");
    bool badCode = false;
    try { Friends::DecodeRoomCode("NOT-A-CODE"); } catch (const AppError& e) { badCode = e.code == "INVALID_ROOM_CODE"; }
    Check(badCode, "Invalid room code is rejected");
    auto [friendHost, friendPort] = Friends::ParseAddress("mc.example.com:25570");
    Check(friendHost == "mc.example.com" && friendPort == 25570, "Friend address parsing");

    // --- HTTP downloader with Range resume ---
    ResumeServer server;
    server.payload.resize(250000);
    for (size_t i = 0; i < server.payload.size(); ++i) server.payload[i] = (char)('A' + (i % 26));
    fs::path downloadDest = root / L"resume.bin";
    fs::path part = downloadDest;
    part += L".part";
    WriteBytesAtomic(part, server.payload.data(), 12345);
    auto download = DownloadFile({server.Url()}, downloadDest, "", nullptr, nullptr);
    auto downloaded = ReadText(downloadDest).value_or("");
    Check(download.ok && downloaded == server.payload, "DownloadFile resumes a .part file via HTTP Range", download.error);
    Check(server.rangeRequests.load() >= 1 && server.okRequests.load() >= 1, "Resume server actually observed a Range request");

    // --- Task manager ---
    TaskManager tasks([](const std::string&, const Json&) {}, 2);
    std::atomic<int> steps{0};
    bool sawTaskEnd = false;
    std::string taskId = tasks.Start("test", "Self test task", [&](TaskContext& ctx) {
        for (int i = 0; i < 4; ++i) {
            if (ctx.Cancelled()) throw AppError("CANCELLED", "cancelled");
            ctx.SetProgress((double)(i + 1) / 4.0);
            ++steps;
        }
        ctx.SetResult(Json{{"ok", true}});
    });
    tasks.WaitAll(5000);
    auto task = tasks.Get(taskId);
    sawTaskEnd = task.value("status", "") == "completed";
    Check(sawTaskEnd && steps.load() == 4 && task["result"].value("ok", false), "TaskManager runs queued work and reports completion");
    tasks.Shutdown();

    store->Log("INFO", "selftest", "completed");
    std::error_code ec;
    fs::remove_all(root, ec);
    if (SUCCEEDED(com)) CoUninitialize();
    std::cout << "\nSelftest summary: " << gPassed << " passed, " << gFailed << " failed\n";
    return gFailed == 0 ? 0 : 1;
}

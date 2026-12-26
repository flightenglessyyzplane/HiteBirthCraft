#include "resources.hpp"
#include "archive.hpp"
#include "crypto.hpp"
#include "http.hpp"
#include "world_import.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace hbc {

namespace {

const char* kModrinthUserAgent = "HiteBirthCraft/1.5.1 (Windows launcher; Modrinth API)";
const char* kCrfUserAgent = "HiteBirthCraft/1.5.1 (Windows launcher; CurseForge API)";

std::string ClassNameForLoader(int id) {
    switch (id) {
        case 1: return "forge";
        case 2: return "cauldron";
        case 3: return "liteloader";
        case 4: return "fabric";
        case 5: return "quilt";
        case 6: return "neoforge";
        default: return "";
    }
}

std::string FileNameFromUrl(const std::string& url) {
    std::string clean = url;
    auto q = clean.find_first_of("?#");
    if (q != std::string::npos) clean = clean.substr(0, q);
    auto slash = clean.find_last_of('/');
    std::string name = slash == std::string::npos ? clean : clean.substr(slash + 1);
    return SanitizeFilename(UrlDecode(name));
}

std::string FirstNonEmpty(std::initializer_list<std::string> values) {
    for (const auto& v : values)
        if (!v.empty()) return v;
    return "";
}

} // namespace

Resources::Resources(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, std::shared_ptr<Mods> mods,
                     EventEmitter emitter)
    : store_(std::move(store)), versions_(std::move(versions)), mods_(std::move(mods)), emitter_(std::move(emitter)) {}

void Resources::SetEmitter(EventEmitter emitter) {
    std::lock_guard<std::mutex> lock(emitMutex_);
    emitter_ = std::move(emitter);
}

void Resources::Emit(const std::string& event, const Json& data) {
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(emitMutex_);
        emitter = emitter_;
    }
    if (emitter) emitter(event, data);
}

std::string Resources::NormalizeProjectType(const std::string& type) {
    auto t = ToLower(Trim(type));
    if (t == "mods") return "mod";
    if (t == "map" || t == "maps" || t == "worlds" || t == "world") return "world";
    if (t == "modpacks") return "modpack";
    if (t == "resourcepacks" || t == "resourcepack" || t == "resource-packs" || t == "texture-packs") return "resourcepack";
    if (t == "shaders" || t == "shader" || t == "shaderpack" || t == "shaderpacks") return "shader";
    if (t == "mod" || t == "modpack") return t;
    return "mod";
}

std::string Resources::NormalizeLoader(const std::string& loader) {
    auto l = ToLower(Trim(loader));
    if (l == "neo" || l == "neo forge" || l == "neoforged") return "neoforge";
    if (l == "cleanroom") return "forge";
    if (l == "vanilla" || l.empty()) return "";
    if (l == "fabric" || l == "forge" || l == "neoforge" || l == "quilt" || l == "labymod") return l;
    return l;
}

int Resources::ClassIdForType(const std::string& projectType) {
    if (projectType == "world") return 17;
    if (projectType == "modpack") return 4471;
    if (projectType == "resourcepack") return 12;
    if (projectType == "shader") return 6552;
    return 6;
}

std::string Resources::ProjectTypeForClassId(int classId) {
    if (classId == 17) return "world";
    if (classId == 4471) return "modpack";
    if (classId == 12) return "resourcepack";
    if (classId == 6552) return "shader";
    return "mod";
}

int Resources::LoaderFacetId(const std::string& loader) {
    auto l = NormalizeLoader(loader);
    if (l == "forge") return 1;
    if (l == "fabric") return 4;
    if (l == "quilt") return 5;
    if (l == "neoforge") return 6;
    return 0;
}

std::string Resources::ExpandQuery(const std::string& query) const {
    static const std::vector<std::pair<std::string, std::string>> map = {
        {"机械动力", "create"}, {"钠", "sodium"}, {"锂", "lithium"}, {"光影", "shaders"},
        {"优化", "optimization performance"}, {"小地图", "minimap map"}, {"地图", "map"},
        {"空岛", "skyblock"}, {"空島", "skyblock"}, {"跑酷", "parkour"}, {"解谜", "puzzle"}, {"解謎", "puzzle"},
        {"城市", "city"}, {"城堡", "castle"}, {"恐怖", "horror"}, {"单方块", "oneblock"}, {"單方塊", "oneblock"},
        {"合成", "jei recipe"}, {"物品管理器", "jei"}, {"农夫乐事", "farmers delight"},
        {"暮色森林", "twilight forest"}, {"家具", "furniture"}, {"建筑", "building"},
        {"魔法", "magic"}, {"冒险", "adventure"}, {"科技", "tech technology"},
        {"生存", "survival"}, {"地牢", "dungeon"}, {"枪械", "gun"}, {"火车", "train railway"},
        {"铁路", "railway"}, {"存储", "storage"}, {"背包", "backpack"}, {"附魔", "enchant"},
        {"怪物", "mob"}, {"女仆", "maid"}, {"车万", "touhou"}, {"动漫", "anime"},
        {"材质", "texture pack"}, {"字体", "font"}, {"音效", "sound"}, {"界面", "ui"},
        {"等价交换", "projecte"}, {"植物魔法", "botania"}, {"热力膨胀", "thermal"},
        {"神秘时代", "thaumcraft"}, {"高清修复", "optifine"}, {"铷", "rubidium"},
        {"钠扩展", "sodium extra"}, {"投影", "litematica"}, {"自动上坡", "step up"},
    };
    // The public Modrinth/CurseForge search endpoints use AND-like matching. Adding
    // English translations after a Chinese phrase therefore *reduces* the result set
    // (e.g. "钠 sodium" only matches projects mentioning both). When we know a
    // translation, search with the English terms instead so common Chinese queries
    // such as "钠" actually find Sodium.
    bool matched = false;
    std::vector<std::string> tokens;
    std::string lower = ToLower(query);
    auto addToken = [&](const std::string& token) {
        auto t = ToLower(token);
        if (t.empty()) return;
        if (std::find(tokens.begin(), tokens.end(), t) == tokens.end()) tokens.push_back(t);
    };
    for (const auto& [zh, en] : map) {
        if (query.find(zh) == std::string::npos) continue;
        matched = true;
        for (const auto& token : Split(en, ' ', true)) {
            addToken(token);
        }
    }
    if (!matched) return query;
    // Keep any plain ASCII words the user typed alongside the Chinese keywords.
    for (const auto& raw : Split(query, ' ', true)) {
        bool ascii = std::all_of(raw.begin(), raw.end(), [](unsigned char c) { return c < 128; });
        if (ascii) addToken(raw);
        else {
            // Remove mapped Chinese phrases; leave any unmapped fragments out to avoid AND-empty results.
            (void)raw;
        }
    }
    return Join(tokens, " ");
}

std::map<std::string, std::string> Resources::CurseForgeHeaders() const {
    auto settings = store_->Settings();
    auto key = settings.value("curseforgeApiKey", "");
    std::map<std::string, std::string> headers{{"User-Agent", kCrfUserAgent}, {"Accept", "application/json"}};
    if (!key.empty()) headers["x-api-key"] = key;
    return headers;
}

std::string Resources::CfMirrorDownloadUrl(const std::string& url) {
    // PCL CE 2.15+ routes CurseForge API and edge.forgecdn.net downloads through
    // MCIMirror so that no personal API key is needed in the launcher.
    std::string lower = ToLower(url);
    auto scheme = lower.find("://");
    if (scheme == std::string::npos) return url;
    auto hostStart = scheme + 3;
    auto slash = lower.find('/', hostStart);
    if (slash == std::string::npos) return url;
    std::string host = lower.substr(hostStart, slash - hostStart);
    auto colon = host.find(':');
    if (colon != std::string::npos) host = host.substr(0, colon);
    if (EndsWith(host, "forgecdn.net")) return "https://mod.mcimirror.top" + url.substr(slash);
    return url;
}

Json Resources::CurseForgeRequest(const std::string& path, const std::string& queryString) const {
    auto settings = store_->Settings();
    const std::string official = "https://api.curseforge.com";
    const std::string mirror = "https://mod.mcimirror.top/curseforge";
    std::string configured = Trim(settings.value("curseforgeApiBase", official));
    while (!configured.empty() && configured.back() == '/') configured.pop_back();
    if (configured.empty()) configured = official;
    std::string key = Trim(settings.value("curseforgeApiKey", ""));
    struct Candidate { std::string base; bool withKey; };
    std::vector<Candidate> candidates;
    auto addCandidate = [&](const std::string& base, bool withKey) {
        if (base.empty()) return;
        for (const auto& c : candidates)
            if (c.base == base && c.withKey == withKey) return;
        candidates.push_back({base, withKey});
    };
    if (!key.empty()) {
        // A user-supplied official API key still works; the public mirror remains a fallback.
        addCandidate(configured, !IEquals(configured, mirror));
        addCandidate(mirror, false);
        addCandidate(official, false);
    } else {
        if (!IEquals(configured, official)) addCandidate(configured, false);
        addCandidate(mirror, false);
        addCandidate(official, false);
    }
    std::string lastError = "没有可用的 CurseForge 接口";
    for (const auto& candidate : candidates) {
        std::string url = candidate.base + path + (queryString.empty() ? "" : "?" + queryString);
        std::map<std::string, std::string> headers{{"User-Agent", kCrfUserAgent}, {"Accept", "application/json"}};
        if (candidate.withKey && !key.empty()) headers["x-api-key"] = key;
        HttpResult res;
        for (int attempt = 0; attempt < 2; ++attempt) {
            res = HttpGet(url, headers, 30000);
            if (res.transportOk() && res.status < 500) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        if (res.ok()) {
            try {
                return Json::parse(res.body);
            } catch (...) {
                lastError = "CurseForge 返回了无效数据";
                continue;
            }
        }
        lastError = res.transportOk() ? ("HTTP " + std::to_string(res.status)) : res.error;
        // 401/403/404 from an official API candidate should fall through to the public mirror.
    }
    throw AppError("CF_REQUEST_FAILED", "CurseForge 请求失败：" + lastError + "。请检查网络连接或稍后重试。");
}

Json Resources::ModrinthRequest(const std::string& path, const std::string& queryString) const {
    std::string url = "https://api.modrinth.com" + path + (queryString.empty() ? "" : "?" + queryString);
    HttpResult res;
    for (int attempt = 0; attempt < 3; ++attempt) {
        res = HttpGet(url, {{"User-Agent", kModrinthUserAgent}, {"Accept", "application/json"}}, 30000);
        // WinHTTP occasionally reports a transient read failure on long-lived TLS connections
        // in this environment. Retry network errors and transient server errors quickly.
        if (res.transportOk() && res.status != 429 && res.status < 500) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(350 * (attempt + 1)));
    }
    if (!res.transportOk()) throw AppError("NETWORK_ERROR", "无法连接 Modrinth：" + res.error);
    if (res.status == 404) throw AppError("NOT_FOUND", "Modrinth 上找不到该项目");
    if (res.status == 429) throw AppError("RATE_LIMITED", "Modrinth 请求过于频繁，请稍后再试");
    if (!res.ok()) throw AppError("MODRINTH_REQUEST_FAILED", "Modrinth 请求失败（HTTP " + std::to_string(res.status) + "）");
    try {
        return Json::parse(res.body);
    } catch (...) {
        throw AppError("MODRINTH_REQUEST_FAILED", "Modrinth 返回了无效数据");
    }
}

Json Resources::NormalizeModrinthHit(const Json& hit) const {
    std::string projectId = FirstNonEmpty({hit.value("project_id", ""), hit.value("id", "")});
    std::string projectType = NormalizeProjectType(hit.value("project_type", "mod"));
    std::string slug = hit.value("slug", "");
    std::vector<std::string> categories;
    if (hit.contains("display_categories") && hit["display_categories"].is_array()) {
        for (const auto& c : hit["display_categories"])
            if (c.is_string()) categories.push_back(c.get<std::string>());
    } else if (hit.contains("categories") && hit["categories"].is_array()) {
        for (const auto& c : hit["categories"])
            if (c.is_string()) categories.push_back(c.get<std::string>());
    }
    std::vector<std::string> hitCategories;
    if (hit.contains("categories") && hit["categories"].is_array())
        for (const auto& c : hit["categories"])
            if (c.is_string()) hitCategories.push_back(c.get<std::string>());
    std::vector<std::string> loaders;
    const std::set<std::string> knownLoaders = {"fabric", "forge", "neoforge", "quilt", "labymod"};
    if (hit.contains("loaders") && hit["loaders"].is_array()) {
        for (const auto& l : hit["loaders"])
            if (l.is_string()) loaders.push_back(NormalizeLoader(l));
    }
    if (loaders.empty()) {
        for (const auto& c : hitCategories) {
            auto l = NormalizeLoader(c);
            if (knownLoaders.count(l) && std::find(loaders.begin(), loaders.end(), l) == loaders.end()) loaders.push_back(l);
        }
    }
    std::vector<std::string> gameVersions;
    if (hit.contains("versions") && hit["versions"].is_array())
        for (const auto& v : hit["versions"])
            if (v.is_string()) gameVersions.push_back(v);
    else if (hit.contains("game_versions") && hit["game_versions"].is_array())
        for (const auto& v : hit["game_versions"])
            if (v.is_string()) gameVersions.push_back(v);
    std::vector<std::string> gallery;
    if (hit.contains("gallery") && hit["gallery"].is_array())
        for (const auto& g : hit["gallery"])
            if (g.is_string()) gallery.push_back(g);
    std::string iconUrl = hit.value("icon_url", "");
    if (iconUrl.empty()) iconUrl = hit.value("iconUrl", "");
    std::string typePath = projectType == "mod" ? "mod" : projectType == "modpack" ? "modpack" :
                           projectType == "resourcepack" ? "resourcepack" : "shader";
    std::string license;
    if (hit.contains("license")) {
        if (hit["license"].is_string()) license = hit["license"].get<std::string>();
        else if (hit["license"].is_object()) license = hit["license"].value("id", "");
    }
    Json out{{"key", "modrinth:" + projectId}, {"source", "modrinth"}, {"projectId", projectId},
             {"slug", slug}, {"name", FirstNonEmpty({hit.value("title", ""), hit.value("name", "")})},
             {"summary", FirstNonEmpty({hit.value("description", ""), hit.value("summary", "")})},
             {"author", FirstNonEmpty({hit.value("author", ""), "Modrinth"})}, {"iconUrl", iconUrl},
             {"downloads", hit.value("downloads", (int64_t)0)}, {"follows", hit.value("follows", (int64_t)0)},
             {"projectType", projectType}, {"categories", categories}, {"loaders", loaders},
             {"gameVersions", gameVersions}, {"dateModified", hit.value("date_modified", "")},
             {"dateCreated", hit.value("date_created", "")},
             {"websiteUrl", std::string("https://modrinth.com/") + typePath + "/" + slug},
             {"license", license}, {"gallery", gallery}, {"featured", hit.value("featured", false)}};
    if (hit.contains("color") && hit["color"].is_number()) out["color"] = hit["color"];
    return out;
}

Json Resources::NormalizeModrinthProject(const Json& p) const {
    Json out = NormalizeModrinthHit(p);
    std::vector<std::string> loaders;
    if (p.contains("loaders") && p["loaders"].is_array())
        for (const auto& l : p["loaders"])
            if (l.is_string()) {
                auto n = NormalizeLoader(l);
                if (!n.empty() && std::find(loaders.begin(), loaders.end(), n) == loaders.end()) loaders.push_back(n);
            }
    out["loaders"] = loaders;
    if (p.contains("game_versions") && p["game_versions"].is_array()) {
        std::vector<std::string> gv;
        for (const auto& v : p["game_versions"])
            if (v.is_string()) gv.push_back(v);
        out["gameVersions"] = gv;
    }
    std::vector<std::string> gallery;
    if (p.contains("gallery") && p["gallery"].is_array()) {
        for (const auto& g : p["gallery"]) {
            if (g.is_string()) gallery.push_back(g);
            else if (g.is_object() && g.contains("url")) gallery.push_back(g.value("url", ""));
        }
        out["gallery"] = gallery;
    }
    if (p.contains("license") && p["license"].is_object()) out["license"] = p["license"].value("id", "");
    if (p.contains("body")) out["body"] = p["body"];
    out["projectId"] = p.value("id", out.value("projectId", ""));
    out["key"] = "modrinth:" + out["projectId"].get<std::string>();
    return out;
}

Json Resources::NormalizeModrinthVersion(const Json& v) const {
    Json files = v.value("files", Json::array());
    const Json* chosen = nullptr;
    for (const auto& f : files)
        if (f.value("primary", false)) {
            chosen = &f;
            break;
        }
    if (!chosen && !files.empty()) chosen = &files[0];
    Json file = chosen ? *chosen : Json{{"filename", ""}, {"url", ""}, {"size", (int64_t)0}, {"hashes", Json::object()}};
    std::vector<std::string> loaders, gameVersions;
    for (const auto& l : v.value("loaders", Json::array())) loaders.push_back(NormalizeLoader(l.get<std::string>()));
    for (const auto& g : v.value("game_versions", Json::array())) gameVersions.push_back(g.get<std::string>());
    Json deps = Json::array();
    for (const auto& d : v.value("dependencies", Json::array())) {
        std::string type = d.value("dependency_type", "required");
        if (type != "required" && type != "optional" && type != "incompatible" && type != "embedded") type = "required";
        deps.push_back(Json{{"projectId", d.contains("project_id") && !d["project_id"].is_null() ? d["project_id"].get<std::string>() : ""},
                            {"versionId", d.contains("version_id") && !d["version_id"].is_null() ? d["version_id"].get<std::string>() : ""},
                            {"type", type}});
    }
    auto hashes = file.value("hashes", Json::object());
    std::string type = v.value("version_type", "release");
    if (type != "release" && type != "beta" && type != "alpha") type = "release";
    return Json{{"id", v.value("id", "")}, {"name", v.value("name", v.value("version_number", ""))},
                {"versionNumber", v.value("version_number", v.value("name", ""))}, {"versionType", type},
                {"gameVersions", gameVersions}, {"loaders", loaders},
                {"fileName", file.value("filename", "")}, {"fileSize", file.value("size", (int64_t)0)},
                {"downloadUrl", file.value("url", "")},
                {"hashes", Json{{"sha1", hashes.value("sha1", "")}, {"sha512", hashes.value("sha512", "")}}},
                {"datePublished", v.value("date_published", "")}, {"changelog", v.value("changelog", "")},
                {"dependencies", deps}};
}

Json Resources::NormalizeCurseForgeResource(const Json& mod, const std::string& projectTypeHint) const {
    std::string projectId = std::to_string(mod.value("id", (int64_t)0));
    std::string projectType = NormalizeProjectType(projectTypeHint);
    if (mod.contains("classId") && mod["classId"].is_number()) {
        std::string fromClass = ProjectTypeForClassId(mod["classId"].get<int>());
        if (projectTypeHint.empty() || fromClass == "world" || projectType == "world") projectType = fromClass;
    }
    std::string author;
    if (mod.contains("authors") && mod["authors"].is_array()) {
        for (const auto& a : mod["authors"]) {
            if (a.is_object()) {
                if (!author.empty()) author += ", ";
                author += a.value("name", "");
            }
        }
    }
    std::string icon;
    if (mod.contains("logo") && mod["logo"].is_object()) {
        icon = mod["logo"].value("thumbnailUrl", "");
        if (icon.empty()) icon = mod["logo"].value("url", "");
    }
    std::vector<std::string> categories, loaders, gameVersions;
    if (mod.contains("categories") && mod["categories"].is_array()) {
        for (const auto& c : mod["categories"]) {
            if (!c.is_object()) continue;
            categories.push_back(c.value("name", c.value("slug", "")));
        }
    }
    if (mod.contains("latestFilesIndexes") && mod["latestFilesIndexes"].is_array()) {
        for (const auto& idx : mod["latestFilesIndexes"]) {
            if (!idx.is_object()) continue;
            auto gv = idx.value("gameVersion", "");
            if (!gv.empty() && std::find(gameVersions.begin(), gameVersions.end(), gv) == gameVersions.end())
                gameVersions.push_back(gv);
            auto l = ClassNameForLoader(idx.contains("modLoader") && idx["modLoader"].is_number_integer() ? idx["modLoader"].get<int>() : 0);
            if (!l.empty() && std::find(loaders.begin(), loaders.end(), l) == loaders.end()) loaders.push_back(l);
        }
    }
    if (loaders.empty()) {
        for (const auto& c : categories) {
            auto l = NormalizeLoader(c);
            if ((l == "fabric" || l == "forge" || l == "quilt" || l == "neoforge") &&
                std::find(loaders.begin(), loaders.end(), l) == loaders.end())
                loaders.push_back(l);
        }
    }
    std::string slug = mod.value("slug", "");
    std::string website;
    if (mod.contains("links") && mod["links"].is_object()) website = mod["links"].value("websiteUrl", "");
    if (website.empty()) {
        std::string path = projectType == "world" ? "worlds" : projectType == "mod" ? "mc-mods" : projectType == "modpack" ? "modpacks" : projectType == "resourcepack" ? "texture-packs" : "shaders";
        website = "https://www.curseforge.com/minecraft/" + path + "/" + slug;
    }
    return Json{{"key", "curseforge:" + projectId}, {"source", "curseforge"}, {"projectId", projectId},
                {"slug", slug}, {"name", mod.value("name", "")}, {"summary", mod.value("summary", "")},
                {"author", author.empty() ? "CurseForge 作者" : author}, {"iconUrl", icon},
                {"downloads", mod.value("downloadCount", (int64_t)0)}, {"follows", mod.value("thumbsUpCount", (int64_t)0)},
                {"projectType", projectType}, {"categories", categories}, {"loaders", loaders},
                {"gameVersions", gameVersions}, {"dateModified", mod.value("dateModified", "")},
                {"websiteUrl", website}, {"gallery", Json::array()}, {"featured", mod.value("featured", false)}};
}

Json Resources::NormalizeCurseForgeVersion(const Json& file, const std::string& projectId) const {
    int releaseType = file.value("releaseType", 1);
    std::string type = releaseType == 1 ? "release" : releaseType == 2 ? "beta" : "alpha";
    std::vector<std::string> gameVersions, loaders;
    for (const auto& gv : file.value("gameVersions", Json::array())) {
        if (!gv.is_string()) continue;
        std::string s = gv.get<std::string>();
        auto l = NormalizeLoader(s);
        if (l == "fabric" || l == "forge" || l == "neoforge" || l == "quilt") {
            if (std::find(loaders.begin(), loaders.end(), l) == loaders.end()) loaders.push_back(l);
        } else if (!s.empty() && std::isdigit((unsigned char)s[0])) {
            gameVersions.push_back(s);
        }
    }
    // MCIMirror also exposes a dedicated "loaders" array (e.g. ["Fabric", "Client"]).
    for (const auto& lv : file.value("loaders", Json::array())) {
        if (!lv.is_string()) continue;
        auto l = NormalizeLoader(lv.get<std::string>());
        if ((l == "fabric" || l == "forge" || l == "neoforge" || l == "quilt") &&
            std::find(loaders.begin(), loaders.end(), l) == loaders.end()) loaders.push_back(l);
    }
    auto h = file.value("hashes", Json::object());
    std::string hashSha1, hashMd5;
    if (h.is_object()) {
        hashSha1 = h.value("sha1", "");
        hashMd5 = h.value("md5", "");
    } else if (h.is_array()) {
        // CurseForge returns hashes as [{value, algo}]: 1 = SHA-1, 2 = MD5.
        for (const auto& hh : h) {
            if (!hh.is_object()) continue;
            int algo = hh.value("algo", 0);
            if (algo == 1) hashSha1 = hh.value("value", "");
            else if (algo == 2) hashMd5 = hh.value("value", "");
        }
    }
    Json deps = Json::array();
    for (const auto& d : file.value("dependencies", Json::array())) {
        int rel = d.value("relationType", 3);
        std::string dt = rel == 3 ? "required" : rel == 2 ? "optional" : rel == 5 ? "incompatible" : rel == 1 ? "embedded" : "required";
        deps.push_back(Json{{"projectId", std::to_string(d.value("modId", (int64_t)0))},
                            {"versionId", d.contains("fileId") && !d["fileId"].is_null() ? std::to_string(d["fileId"].get<int64_t>()) : ""},
                            {"type", dt}});
    }
    std::string originalUrl = file.contains("downloadUrl") && file["downloadUrl"].is_string() ? file["downloadUrl"].get<std::string>() : "";
    std::string fileName = file.value("fileName", "");
    // MCIMirror returns downloadUrl for distributable files. When it is null the author has
    // disabled third-party distribution; there is no key-less fallback endpoint for that case.
    std::string downloadUrl = originalUrl.empty() ? "" : CfMirrorDownloadUrl(originalUrl);
    Json version{{"id", std::to_string(file.value("id", (int64_t)0))}, {"name", file.value("displayName", fileName)},
                 {"versionNumber", file.value("displayName", fileName)}, {"versionType", type},
                 {"gameVersions", gameVersions}, {"loaders", loaders}, {"fileName", fileName},
                 {"fileSize", file.value("fileLength", (int64_t)0)}, {"downloadUrl", downloadUrl},
                 {"hashes", Json{{"sha1", hashSha1}, {"md5", hashMd5}, {"sha512", ""}}},
                 {"datePublished", file.value("fileDate", "")}, {"changelog", ""}, {"dependencies", deps}};
    if (!originalUrl.empty() && downloadUrl != originalUrl) version["fallbackUrl"] = originalUrl;
    return version;
}

Json Resources::Search(const Json& params) {
    std::string source = ToLower(params.value("source", "modrinth"));
    std::string query = Trim(params.value("query", ""));
    std::string expanded = ExpandQuery(query);
    std::string projectType = NormalizeProjectType(params.value("projectType", "mod"));
    if (projectType == "world") source = "curseforge";
    std::string gameVersion = params.value("gameVersion", "");
    std::string loader = NormalizeLoader(params.value("loader", ""));
    std::string sort = params.value("sort", "relevance");
    int offset = std::max(0, params.value("offset", 0));
    int limit = std::clamp(params.value("limit", 20), 1, 50);
    if (source == "curseforge") {
        std::string qs = "gameId=432&classId=" + std::to_string(ClassIdForType(projectType)) +
                         "&index=" + std::to_string(offset) + "&pageSize=" + std::to_string(limit);
        if (!expanded.empty()) qs += "&searchFilter=" + UrlEncode(expanded);
        if (!gameVersion.empty()) qs += "&gameVersion=" + UrlEncode(gameVersion);
        int loaderId = LoaderFacetId(loader);
        if (loaderId && projectType == "mod") qs += "&modLoaderType=" + std::to_string(loaderId);
        qs += "&sortField=" + std::string(sort == "downloads" ? "6" : sort == "updated" ? "3" : "2") + "&sortOrder=desc";
        auto data = CurseForgeRequest("/v1/mods/search", qs);
        Json hits = Json::array();
        for (const auto& mod : data.value("data", Json::array()))
            hits.push_back(NormalizeCurseForgeResource(mod, projectType));
        return Json{{"hits", hits}, {"total", data.value("pagination", Json::object()).value("totalCount", (int64_t)hits.size())},
                    {"source", "curseforge"}, {"queryExpanded", expanded}};
    }
    // Modrinth
    Json facets = Json::array();
    facets.push_back(Json::array({"project_type:" + projectType}));
    if (!gameVersion.empty()) facets.push_back(Json::array({"versions:" + gameVersion}));
    if (!loader.empty() && projectType == "mod") facets.push_back(Json::array({"categories:" + loader}));
    std::string index = sort == "downloads" ? "downloads" : sort == "updated" ? "updated" : sort == "follows" ? "follows" : "relevance";
    std::string qs = "query=" + UrlEncode(expanded) + "&facets=" + UrlEncode(facets.dump()) + "&index=" + index +
                     "&offset=" + std::to_string(offset) + "&limit=" + std::to_string(limit);
    auto data = ModrinthRequest("/v2/search", qs);
    Json hits = Json::array();
    for (const auto& hit : data.value("hits", Json::array())) hits.push_back(NormalizeModrinthHit(hit));
    return Json{{"hits", hits}, {"total", data.value("total_hits", (int64_t)hits.size())},
                {"source", "modrinth"}, {"queryExpanded", expanded}};
}

Json Resources::FetchBundle(const std::string& source, const std::string& projectId, const std::string& projectTypeHint,
                            const Json& instance) const {
    if (source == "curseforge") {
        auto data = CurseForgeRequest("/v1/mods/" + UrlEncode(projectId));
        if (!data.contains("data") || !data["data"].is_object()) throw AppError("NOT_FOUND", "CurseForge 上找不到该项目");
        Json project = NormalizeCurseForgeResource(data["data"], projectTypeHint);
        if (NormalizeProjectType(projectTypeHint) == "world" && data["data"].value("classId", 0) != 17)
            throw AppError("INVALID_WORLD", "所选项目不是 CurseForge Java 地图");
        auto files = CurseForgeRequest("/v1/mods/" + UrlEncode(projectId) + "/files", "pageSize=50&index=0");
        Json versions = Json::array();
        for (const auto& f : files.value("data", Json::array())) versions.push_back(NormalizeCurseForgeVersion(f, projectId));
        Json compatible = Json::array();
        if (!instance.is_null() && instance.is_object()) {
            for (const auto& v : versions)
                if (CompatibilityReasons(v, project, instance, project.value("projectType", "mod")).empty())
                    compatible.push_back(v.value("id", ""));
        }
        return Json{{"project", project}, {"versions", versions}, {"compatibleVersionIds", compatible}};
    }
    Json raw = ModrinthRequest("/v2/project/" + UrlEncode(projectId));
    Json project = NormalizeModrinthProject(raw);
    // The endpoint accepts slugs; the canonical id is needed for facets and source metadata.
    if (project.value("projectId", "").empty()) throw AppError("NOT_FOUND", "Modrinth 上找不到该项目");
    auto rawVersions = ModrinthRequest("/v2/project/" + UrlEncode(projectId) + "/version");
    Json versions = Json::array();
    if (rawVersions.is_array())
        for (const auto& v : rawVersions) versions.push_back(NormalizeModrinthVersion(v));
    Json compatible = Json::array();
    if (!instance.is_null() && instance.is_object()) {
        for (const auto& v : versions)
            if (CompatibilityReasons(v, project, instance, project.value("projectType", "mod")).empty())
                compatible.push_back(v.value("id", ""));
    }
    return Json{{"project", project}, {"versions", versions}, {"compatibleVersionIds", compatible}};
}

std::vector<std::string> Resources::CompatibilityReasons(const Json& version, const Json& project, const Json& instance,
                                                         const std::string& rawProjectType) const {
    std::vector<std::string> reasons;
    if (!instance.is_object() || instance.empty()) return reasons;
    auto projectType = NormalizeProjectType(rawProjectType);
    std::string mc = instance.value("versionId", "");
    if (projectType == "world" && !EndsWith(ToLower(version.value("fileName", "")), ".zip"))
        reasons.push_back("地图安装仅支持包含一个 Java 世界的 ZIP 压缩包");
    if (version.value("downloadUrl", "").empty()) {
        reasons.push_back("该文件没有可用的下载地址（作者可能关闭了 CurseForge 第三方分发）");
    }
    std::string instLoader = NormalizeLoader(instance["loader"].value("type", "vanilla"));
    std::vector<std::string> gameVersions;
    for (const auto& g : version.value("gameVersions", Json::array()))
        if (g.is_string()) gameVersions.push_back(g.get<std::string>());
    if (!gameVersions.empty() && std::find(gameVersions.begin(), gameVersions.end(), mc) == gameVersions.end()) {
        std::string sample = Join(std::vector<std::string>(gameVersions.begin(), gameVersions.begin() + std::min<size_t>(5, gameVersions.size())), "、");
        reasons.push_back("不支持游戏版本 " + mc + "（该文件支持：" + sample + (gameVersions.size() > 5 ? " …" : "") + "）");
    }
    bool needsLoader = projectType == "mod" || projectType == "modpack";
    if (needsLoader) {
        std::vector<std::string> loaders;
        for (const auto& l : version.value("loaders", Json::array()))
            if (l.is_string()) loaders.push_back(NormalizeLoader(l.get<std::string>()));
        if (instLoader.empty()) {
            if (loaders.empty())
                reasons.push_back("该资源需要模组加载器，而当前实例是原版（vanilla）");
            else
                reasons.push_back("需要 " + Join(loaders, " / ") + " 加载器，而当前实例是原版（vanilla）");
        } else if (!loaders.empty() && std::find(loaders.begin(), loaders.end(), instLoader) == loaders.end()) {
            reasons.push_back("需要 " + Join(loaders, " / ") + " 加载器，当前实例为 " + instLoader);
        }
    }
    return reasons;
}

std::vector<std::string> Resources::CompatibleVersionIds(const Json& versions, const Json& project, const Json& instance,
                                                         const std::string& projectType) const {
    std::vector<std::string> ids;
    for (const auto& v : versions)
        if (CompatibilityReasons(v, project, instance, projectType).empty()) ids.push_back(v.value("id", ""));
    return ids;
}

Json Resources::Details(const Json& params) {
    std::string source = ToLower(params.value("source", "modrinth"));
    std::string projectId = params.value("projectId", "");
    if (projectId.empty()) throw AppError("INVALID_PARAMS", "缺少项目 ID");
    std::string projectTypeHint = params.value("projectType", "");
    if (NormalizeProjectType(projectTypeHint) == "world") source = "curseforge";
    Json instance = params.value("instanceId", "").empty() ? Json() : store_->GetInstance(params.value("instanceId", ""));
    auto bundle = FetchBundle(source, projectId, projectTypeHint, instance);
    Json out{{"project", bundle["project"]}, {"versions", bundle["versions"]}, {"compatibleVersionIds", bundle["compatibleVersionIds"]}};
    return out;
}

std::string Resources::SelectRelativePath(const std::string& rawProjectType, const std::string& rawFileName) const {
    auto projectType = NormalizeProjectType(rawProjectType);
    std::string fileName = SanitizeFilename(rawFileName.empty() ? "download.bin" : rawFileName);
    if (projectType == "world") return "saves/" + fileName;
    std::string folder = projectType == "mod" ? "mods" : projectType == "resourcepack" ? "resourcepacks" :
                         projectType == "shader" ? "shaderpacks" : "modpacks";
    if (projectType == "mod" && !EndsWith(ToLower(fileName), ".jar")) fileName += ".jar";
    return folder + "/" + fileName;
}

Json Resources::MakePlanItem(const Json& project, const Json& version, const std::string& projectType, bool required,
                             const std::string& reason, bool selected) const {
    std::string fileName = version.value("fileName", "");
    if (fileName.empty()) fileName = FileNameFromUrl(version.value("downloadUrl", ""));
    std::string relativePath = SelectRelativePath(projectType, fileName);
    auto slash = relativePath.find('/');
    if (slash != std::string::npos) fileName = relativePath.substr(slash + 1);
    Json item{{"key", project.value("key", "")}, {"source", project.value("source", "modrinth")},
                {"projectId", project.value("projectId", "")}, {"title", project.value("name", "未知资源")},
                {"iconUrl", project.value("iconUrl", "")}, {"author", project.value("author", "")},
                {"summary", project.value("summary", "")}, {"projectType", projectType},
                {"versionId", version.value("id", "")}, {"versionName", version.value("versionNumber", version.value("name", ""))},
                {"fileName", fileName}, {"downloadUrl", version.value("downloadUrl", "")},
                {"fileSize", version.value("fileSize", (int64_t)0)}, {"hashes", version.value("hashes", Json::object())},
                {"relativePath", relativePath}, {"required", required}, {"reason", reason}, {"selected", selected}};
    if (version.contains("fallbackUrl") && version["fallbackUrl"].is_string())
        item["fallbackUrl"] = version["fallbackUrl"];
    return item;
}

Json Resources::FetchModrinthVersion(const std::string& versionId) const {
    return NormalizeModrinthVersion(ModrinthRequest("/v2/version/" + UrlEncode(versionId)));
}

Json Resources::Plan(const Json& params) {
    std::string source = ToLower(params.value("source", "modrinth"));
    std::string projectId = params.value("projectId", "");
    std::string explicitVersionId = params.value("versionId", "");
    std::string typeHint = params.value("projectType", "");
    if (NormalizeProjectType(typeHint) == "world") source = "curseforge";
    std::string instanceId = params.value("instanceId", "");
    if (projectId.empty()) throw AppError("INVALID_PARAMS", "缺少项目 ID");
    if (instanceId.empty()) throw AppError("INSTANCE_REQUIRED", "请先选择一个实例，以便检查资源兼容性");
    Json instance = store_->GetInstance(instanceId);
    if (instance.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在，请重新选择");
    auto bundle = FetchBundle(source, projectId, typeHint, instance);
    Json project = bundle["project"];
    Json versions = bundle["versions"];
    std::string projectType = NormalizeProjectType(project.value("projectType", typeHint));
    if (project.value("projectType", "") == "" ||
        (project.value("projectType", "") == "mod" && !typeHint.empty() && NormalizeProjectType(typeHint) != "mod"))
        projectType = NormalizeProjectType(typeHint.empty() ? "mod" : typeHint);
    Json chosen;
    std::vector<std::string> compatibleIds;
    for (const auto& id : bundle["compatibleVersionIds"]) compatibleIds.push_back(id.get<std::string>());
    if (!explicitVersionId.empty()) {
        for (const auto& v : versions)
            if (v.value("id", "") == explicitVersionId) chosen = v;
        if (chosen.is_null()) throw AppError("VERSION_NOT_FOUND", "找不到所选资源版本，请刷新详情后重试");
    } else {
        for (const auto& v : versions) {
            if (v.value("id", "") == (compatibleIds.empty() ? "" : compatibleIds.front())) {
                chosen = v;
                break;
            }
        }
        // Prefer a release build among the compatible versions.
        if (!compatibleIds.empty()) {
            for (const auto& v : versions) {
                if (v.value("versionType", "") == "release" &&
                    std::find(compatibleIds.begin(), compatibleIds.end(), v.value("id", "")) != compatibleIds.end()) {
                    chosen = v;
                    break;
                }
            }
        }
    }
    if (chosen.is_null()) {
        std::string detail;
        if (!versions.empty()) {
            auto reasons = CompatibilityReasons(versions[0], project, instance, projectType);
            detail = Join(reasons, "；");
        }
        throw AppError("NO_COMPATIBLE_VERSION",
                       "没有找到适用于 Minecraft " + instance.value("versionId", "") + " + " + instance["loader"].value("type", "vanilla") +
                           " 的 " + project.value("name", "该资源") + " 版本" + (detail.empty() ? "。" : "：" + detail + "。"),
                       {{"instanceId", instanceId}, {"projectId", projectId}});
    }
    auto rootReasons = CompatibilityReasons(chosen, project, instance, projectType);
    bool rootCompatible = rootReasons.empty();
    if (chosen.value("downloadUrl", "").empty()) {
        throw AppError("NO_DOWNLOAD_URL",
                       "该文件没有可用的下载地址（作者可能关闭了 CurseForge 第三方分发）。请选择其他版本或前往项目页面手动下载。");
    }
    Json rootItem = MakePlanItem(project, chosen, projectType, true, "root", true);
    if (projectType == "world") rootItem["relativePath"] = "saves/" + SanitizeFilename(project.value("name", "World")) + "/";
    Json items = Json::array({rootItem});
    Json optional = Json::array();
    Json warnings = Json::array();

    // World archives are data only. Never silently install code listed as a map dependency.
    if (projectType == "world") {
        if (!EndsWith(ToLower(chosen.value("fileName", "")), ".zip"))
            throw AppError("INVALID_WORLD", "请选择包含单个 Java 世界的 ZIP 文件");
        if (!chosen.value("dependencies", Json::array()).empty())
            warnings.push_back("地图可能需要额外资源或模组，请查阅作者说明并自行确认安装。");
        return Json{{"root",project},{"version",chosen},{"items",items},{"optional",optional},
                    {"compatible",rootCompatible},{"compatibilityReasons",rootReasons},{"warnings",warnings}};
    }

    struct Pending { std::string source, projectId, versionId, type; int depth; };
    std::vector<Pending> queue;
    auto enqueueDependencies = [&](const Json& version, int depth) {
        for (const auto& dep : version.value("dependencies", Json::array())) {
            std::string type = dep.value("type", "required");
            if (type != "required" && type != "optional") continue;
            std::string depProject = dep.value("projectId", "");
            std::string depVersion = dep.value("versionId", "");
            if (source == "modrinth" && depProject.empty() && !depVersion.empty()) {
                try {
                    auto dv = FetchModrinthVersion(depVersion);
                    depProject = dv.value("projectId", "");
                } catch (...) {}
            }
            if (!depProject.empty()) queue.push_back({source, depProject, depVersion, type, depth});
        }
    };
    enqueueDependencies(chosen, 0);
    std::set<std::string> visited;
    visited.insert(source + ":" + projectId);
    size_t cursor = 0;
    while (cursor < queue.size()) {
        auto pending = queue[cursor++];
        if (pending.depth > 8) continue;
        std::string key = pending.source + ":" + pending.projectId;
        if (visited.count(key)) continue;
        visited.insert(key);
        Json depBundle;
        try {
            depBundle = FetchBundle(pending.source, pending.projectId, "", instance);
        } catch (const std::exception& e) {
            if (pending.type == "required")
                warnings.push_back("无法查询必需依赖 " + pending.projectId + "：" + e.what());
            continue;
        }
        Json depProject = depBundle["project"];
        std::string depType = NormalizeProjectType(depProject.value("projectType", "mod"));
        std::vector<std::string> depCompat;
        for (const auto& id : depBundle["compatibleVersionIds"]) depCompat.push_back(id.get<std::string>());
        Json depVersion;
        if (!pending.versionId.empty()) {
            for (const auto& v : depBundle["versions"])
                if (v.value("id", "") == pending.versionId) depVersion = v;
            if (!depVersion.is_null() && std::find(depCompat.begin(), depCompat.end(), pending.versionId) == depCompat.end()) {
                warnings.push_back("依赖 " + depProject.value("name", pending.projectId) + " 的指定版本与当前实例不兼容，已尝试自动选择兼容版本");
                depVersion = Json();
            }
        }
        if (depVersion.is_null() && !depCompat.empty()) {
            for (const auto& v : depBundle["versions"]) {
                if (v.value("id", "") == depCompat.front() && v.value("versionType", "") == "release") {
                    depVersion = v;
                    break;
                }
            }
            if (depVersion.is_null()) {
                for (const auto& v : depBundle["versions"])
                    if (v.value("id", "") == depCompat.front()) {
                        depVersion = v;
                        break;
                    }
            }
        }
        if (depVersion.is_null()) {
            if (pending.type == "required")
                warnings.push_back("缺少必需依赖 " + depProject.value("name", pending.projectId) +
                                   "：没有适用于当前实例的兼容版本，请手动搜索安装");
            continue;
        }
        bool isOptional = pending.type == "optional";
        Json item = MakePlanItem(depProject, depVersion, depType, !isOptional,
                                 isOptional ? "optional" : "dependency", !isOptional);
        if (isOptional) {
            optional.push_back(item);
        } else {
            items.push_back(item);
            enqueueDependencies(depVersion, pending.depth + 1);
        }
    }
    return Json{{"root", project}, {"version", chosen}, {"items", items}, {"optional", optional},
                {"compatible", rootCompatible}, {"compatibilityReasons", rootReasons}, {"warnings", warnings}};
}

Json Resources::ResolveFile(const std::string& rawSource, const std::string& projectId, const std::string& versionId,
                            const std::string& projectTypeHint, const std::string& instanceId) {
    std::string source = ToLower(rawSource);
    if (source != "modrinth" && source != "curseforge") source = "curseforge";
    if (projectId.empty() || versionId.empty()) throw AppError("INVALID_PARAMS", "整合包文件缺少项目或版本 ID");
    if (source == "curseforge") {
        auto data = CurseForgeRequest("/v1/mods/" + UrlEncode(projectId) + "/files/" + UrlEncode(versionId));
        if (!data.contains("data") || !data["data"].is_object())
            throw AppError("FILE_NOT_FOUND", "CurseForge 上找不到指定的文件（项目 " + projectId + "，文件 " + versionId + "）");
        Json version = NormalizeCurseForgeVersion(data["data"], projectId);
        Json bundle = FetchBundle("curseforge", projectId, projectTypeHint.empty() ? "modpack" : projectTypeHint,
                                  Json{{"versionId", instanceId}, {"loader", {{"type", "vanilla"}}}});
        std::string projectType = NormalizeProjectType(bundle["project"].value("projectType", projectTypeHint.empty() ? "mod" : projectTypeHint));
        return MakePlanItem(bundle["project"], version, projectType, true, "dependency", true);
    }
    Json version = FetchModrinthVersion(versionId);
    Json rawProject = ModrinthRequest("/v2/project/" + UrlEncode(projectId));
    Json project = NormalizeModrinthProject(rawProject);
    std::string projectType = NormalizeProjectType(project.value("projectType", projectTypeHint.empty() ? "mod" : projectTypeHint));
    version["projectId"] = project.value("projectId", projectId);
    return MakePlanItem(project, version, projectType, true, "dependency", true);
}

Json Resources::ResolveUrl(const std::string& rawUrl) {
    std::string url = Trim(rawUrl);
    if (url.empty()) throw AppError("INVALID_URL", "剪贴板为空，请先复制 Modrinth 或 CurseForge 项目链接");
    std::string clean = url;
    auto q = clean.find_first_of("?#");
    if (q != std::string::npos) clean = clean.substr(0, q);
    std::string lower = ToLower(clean);
    std::string path;
    auto scheme = lower.find("://");
    if (scheme == std::string::npos) throw AppError("INVALID_URL", "无法识别的链接，请粘贴完整的 https:// 项目链接");
    auto slash = lower.find('/', scheme + 3);
    std::string host = lower.substr(scheme + 3, slash == std::string::npos ? std::string::npos : slash - (scheme + 3));
    if (slash != std::string::npos) path = clean.substr(slash);
    auto segments = Split(path, '/', true);
    for (auto& s : segments) s = UrlDecode(s);
    if (host == "modrinth.com" || host == "www.modrinth.com") {
        if (segments.size() >= 2) {
            std::string type = NormalizeProjectType(segments[0] == "project" ? "" : segments[0]);
            std::string slug = segments[0] == "project" ? segments[1] : segments[1];
            Json detail = Details(Json{{"source", "modrinth"}, {"projectId", slug}, {"projectType", type}});
            return Json{{"resource", detail["project"]}};
        }
    } else if (host == "curseforge.com" || EndsWith(host, ".curseforge.com")) {
        // https://www.curseforge.com/minecraft/mc-mods/<slug>
        int idx = -1;
        for (size_t i = 0; i < segments.size(); ++i)
            if (segments[i] == "minecraft") idx = (int)i;
        if (idx >= 0 && idx + 1 < (int)segments.size()) {
            std::string section = ToLower(segments[idx + 1]);
            std::string slug = idx + 2 < (int)segments.size() ? segments[idx + 2] : "";
            if (slug.empty()) throw AppError("INVALID_URL", "CurseForge 链接缺少项目名称");
            std::string type = section == "worlds" ? "world" : section == "mc-mods" ? "mod" : section == "modpacks" ? "modpack" :
                               section == "texture-packs" ? "resourcepack" : section == "shaders" ? "shader" : "mod";
            auto data = CurseForgeRequest("/v1/mods/search", "gameId=432&slug=" + UrlEncode(slug) + "&classId=" + std::to_string(ClassIdForType(type)));
            auto list = data.value("data", Json::array());
            if (list.empty()) throw AppError("NOT_FOUND", "CurseForge 上找不到该项目，请确认链接是否正确");
            Json detail = Details(Json{{"source", "curseforge"}, {"projectId", std::to_string(list[0].value("id", (int64_t)0))},
                                       {"projectType", type}});
            return Json{{"resource", detail["project"]}};
        }
    }
    throw AppError("INVALID_URL", "无法识别的资源链接。请粘贴 Modrinth 或 CurseForge 的项目页面链接。");
}

Json Resources::ToggleFavorite(const std::string& key) {
    if (key.empty()) throw AppError("INVALID_PARAMS", "收藏标识不能为空");
    bool now = store_->ToggleFavorite(key);
    return Json{{"favorites", store_->Favorites()}, {"isFavorite", now}};
}

void Resources::InstallTask(TaskContext& ctx, const std::string& instanceId, const Json& items) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    if (!items.is_array() || items.empty()) throw AppError("INVALID_PARAMS", "没有要安装的资源");
    auto gameDir = store_->GameDir(instanceId);
    std::vector<DownloadItem> downloads;
    std::vector<Json> validItems;
    std::unordered_set<std::string> seen;
    for (const auto& item : items) {
        if (!item.is_object()) continue;
        std::string rel = ReplaceAll(item.value("relativePath", ""), "\\", "/");
        std::string projectType = NormalizeProjectType(item.value("projectType", "mod"));
        if (projectType == "world") {
            if (items.size() != 1 || item.value("source", "") != "curseforge")
                throw AppError("INVALID_WORLD", "请单独选择一张 CurseForge 地图");
            // Re-resolve the public project and file instead of trusting a caller-supplied URL or path.
            auto projectId = item.value("projectId", ""), versionId = item.value("versionId", "");
            auto numeric = [](const std::string& id) { return !id.empty() && id.size() <= 18 && id.find_first_not_of("0123456789") == std::string::npos; };
            if (!numeric(projectId) || !numeric(versionId)) throw AppError("INVALID_WORLD", "地图或版本 ID 无效");
            ctx.SetDetail("确认地图来源和版本");
            ctx.ThrowIfCancelled();
            const auto plan = Plan(Json{{"source","curseforge"},{"projectType","world"},{"projectId",projectId},
                                        {"versionId",versionId},{"instanceId",instanceId}});
            const auto& verified = plan.at("items").at(0);
            if (!plan.value("compatible", false)) throw AppError("INCOMPATIBLE_WORLD", "请为目标实例选择兼容的地图版本");
            auto digest = ToLower(verified.at("hashes").value("sha1", ""));
            auto size = verified.value("fileSize", int64_t{0});
            if (verified.value("projectId", "") != projectId || verified.value("versionId", "") != versionId ||
                verified.value("projectType", "") != "world" || size <= 0 || size > 1024ll * 1024 * 1024 ||
                digest.size() != 40 || digest.find_first_not_of("0123456789abcdef") != std::string::npos)
                throw AppError("INVALID_WORLD", "地图来源或校验信息无效，或 ZIP 超过 1 GiB");
            std::vector<std::string> urls;
            for (auto key : {"downloadUrl", "fallbackUrl"}) {
                auto url = verified.value(key, "");
                if (StartsWith(url, "https://mod.mcimirror.top/files/") || StartsWith(url, "https://edge.forgecdn.net/files/") ||
                    StartsWith(url, "https://mediafilez.forgecdn.net/files/") || StartsWith(url, "https://media.forgecdn.net/files/"))
                    urls.push_back(url);
            }
            if (urls.empty()) throw AppError("NO_DOWNLOAD_URL", "无可用的地图下载地址，请前往作者页面");
            struct TempZip {
                fs::path file;
                ~TempZip() { std::error_code ec; fs::remove(file, ec); fs::remove(file.wstring() + L".part", ec); }
            } temp{store_->CacheDir() / (L"world-" + Wide(GuidString()) + L".zip")};
            ctx.SetDetail("下载并校验地图 · " + verified.value("title", ""));
            auto result = DownloadFile(urls, temp.file, digest, [&](uint64_t done, uint64_t) {
                if (done > static_cast<uint64_t>(size)) throw AppError("INVALID_WORLD", "地图文件超过声明大小");
                ctx.SetProgress(done, static_cast<uint64_t>(size));
            }, [&] { return ctx.Cancelled(); });
            ctx.ThrowIfCancelled();
            if (!result.ok || FileSize(temp.file) != static_cast<uint64_t>(size))
                throw AppError("WORLD_DOWNLOAD_FAILED", "地图下载或完整性校验失败：" + result.error);
            if (!store_->HasInstance(instanceId) || store_->GameDir(instanceId) != gameDir)
                throw AppError("INSTANCE_NOT_FOUND", "目标实例已删除或移动");
            ctx.SetDetail("解压到实例存档");
            auto world = ImportWorldZip(temp.file, gameDir, SanitizeFilename(verified.value("title", "World")), &ctx);
            ctx.Log("地图安装完成：" + world.value("path", ""));
            ctx.SetResult({{"installed",1},{"instanceId",instanceId},{"world",world},{"path",world.at("path")}});
            return;
        }
        std::string expectedFolder = projectType == "mod" ? "mods" : projectType == "resourcepack" ? "resourcepacks" :
                                     projectType == "shader" ? "shaderpacks" : "modpacks";
        if (projectType == "modpack")
            throw AppError("INVALID_PARAMS", "整合包请使用整合包导入功能，而不是直接安装文件");
        if (!StartsWith(rel, expectedFolder + "/") || !IsSafeArchivePath(rel) || rel.find("..") != std::string::npos)
            throw AppError("INVALID_PARAMS", "资源安装路径无效：" + rel);
        std::string url = item.value("downloadUrl", "");
        if (url.empty()) throw AppError("INVALID_PARAMS", "资源缺少下载地址：" + item.value("title", rel));
        auto dest = gameDir / U8Path(rel);
        std::string key = ToLower(PathUtf8(dest));
        if (seen.count(key)) continue;
        seen.insert(key);
        DownloadItem di;
        auto addUrl = [&](const std::string& candidate) {
            if (candidate.empty()) return;
            if (std::find(di.urls.begin(), di.urls.end(), candidate) == di.urls.end()) di.urls.push_back(candidate);
        };
        addUrl(CfMirrorDownloadUrl(url));
        if (item.contains("fallbackUrl") && item["fallbackUrl"].is_string()) {
            addUrl(CfMirrorDownloadUrl(item["fallbackUrl"].get<std::string>()));
            addUrl(item["fallbackUrl"].get<std::string>());
        }
        addUrl(url);
        di.dest = dest;
        di.sha1 = item.value("hashes", Json::object()).value("sha1", "");
        di.size = (uint64_t)item.value("fileSize", (int64_t)0);
        di.label = item.value("title", dest.filename().u8string().empty() ? rel : rel);
        downloads.push_back(std::move(di));
        validItems.push_back(item);
    }
    if (downloads.empty()) throw AppError("INVALID_PARAMS", "没有可安装的资源");
    versions_->DownloadPool(ctx, downloads, "下载资源");
    inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例已被删除");
    if (!inst.contains("modSources") || !inst["modSources"].is_object()) inst["modSources"] = Json::object();
    for (const auto& item : validItems) {
        std::string rel = ReplaceAll(item.value("relativePath", ""), "\\", "/");
        inst["modSources"][rel] = Json{{"source", item.value("source", "modrinth")}, {"projectId", item.value("projectId", "")},
                                       {"versionId", item.value("versionId", "")}, {"title", item.value("title", "")}};
    }
    store_->SaveInstance(inst);
    Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
    ctx.Log("资源安装完成，共 " + std::to_string(validItems.size()) + " 个文件");
    ctx.SetResult({{"installed", validItems.size()}, {"instanceId", instanceId}});
}

} // namespace hbc

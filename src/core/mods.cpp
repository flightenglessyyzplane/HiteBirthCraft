#include "mods.hpp"
#include "archive.hpp"
#include "crypto.hpp"
#include "http.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <regex>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace hbc {

namespace {

int64_t FileMtimeMs(const fs::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    ULARGE_INTEGER value{};
    value.LowPart = data.ftLastWriteTime.dwLowDateTime;
    value.HighPart = data.ftLastWriteTime.dwHighDateTime;
    return (int64_t)(value.QuadPart / 10000ULL) - 11644473600000LL;
}

std::vector<long long> ParseNumbers(const std::string& version) {
    std::vector<long long> out;
    long long cur = 0;
    bool has = false;
    for (char c : version) {
        if (c >= '0' && c <= '9') {
            cur = cur * 10 + (c - '0');
            has = true;
        } else {
            if (has) out.push_back(cur);
            cur = 0;
            has = false;
            if (out.size() >= 4) break;
        }
    }
    if (has && out.size() < 4) out.push_back(cur);
    while (out.size() < 4) out.push_back(0);
    return out;
}

int CompareVersion(const std::string& a, const std::string& b) {
    auto pa = ParseNumbers(a), pb = ParseNumbers(b);
    if (pa < pb) return -1;
    if (pb < pa) return 1;
    return 0;
}

bool CompareOp(const std::string& version, const std::string& op, const std::string& target) {
    int cmp = CompareVersion(version, target);
    if (op == ">=") return cmp >= 0;
    if (op == ">") return cmp > 0;
    if (op == "<=") return cmp <= 0;
    if (op == "<") return cmp < 0;
    if (op == "=" || op == "==") return cmp == 0;
    return cmp == 0;
}

bool SatisfyComparator(const std::string& version, std::string term) {
    term = Trim(term);
    if (term.empty() || term == "*" || term == "x" || term == "X") return true;
    if (term.find('*') != std::string::npos || term.find('x') != std::string::npos) {
        auto a = ParseNumbers(version), b = ParseNumbers(term);
        auto raw = term;
        int idx = 0;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == 'x' || raw[i] == 'X' || raw[i] == '*') break;
            if (raw[i] == '.') {
                if (idx >= 4 || idx >= (int)a.size()) return false;
                if (a[idx] != b[idx]) return false;
                ++idx;
            }
        }
        return true;
    }
    if (StartsWith(term, "^")) {
        auto base = term.substr(1);
        auto b = ParseNumbers(base);
        auto v = ParseNumbers(version);
        if (CompareVersion(version, base) < 0) return false;
        if (b[0] > 0) return v[0] == b[0];
        if (b[1] > 0) return v[0] == 0 && v[1] == b[1];
        if (b[2] > 0) return v[0] == 0 && v[1] == 0 && v[2] == b[2];
        return v == b;
    }
    if (StartsWith(term, "~")) {
        std::string base = term.substr(1);
        auto v = ParseNumbers(version), b = ParseNumbers(base);
        if (CompareVersion(version, base) < 0) return false;
        // ~1.2.3 allows patch updates, ~1.2 allows minor updates.
        int dots = (int)std::count(base.begin(), base.end(), '.');
        if (dots >= 2) return v[0] == b[0] && v[1] == b[1];
        return v[0] == b[0];
    }
    for (const std::string& op : {">=", "<=", "==", ">", "<", "="}) {
        if (StartsWith(term, op)) return CompareOp(version, op, Trim(term.substr(op.size())));
    }
    return CompareOp(version, "=", term);
}

std::string StripTomlComment(const std::string& line) {
    bool inDouble = false, inSingle = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '"' && !inSingle && (i == 0 || line[i - 1] != '\\')) inDouble = !inDouble;
        else if (c == '\'' && !inDouble) inSingle = !inSingle;
        else if (c == '#' && !inDouble && !inSingle) return line.substr(0, i);
    }
    return line;
}

std::string TomlString(const std::string& raw) {
    auto s = Trim(raw);
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')))
        return s.substr(1, s.size() - 2);
    return s;
}

Json TomlArray(const std::string& raw) {
    Json out = Json::array();
    auto s = Trim(raw);
    if (s.size() < 2 || s.front() != '[' || s.back() != ']') return out;
    std::string inner = s.substr(1, s.size() - 2);
    std::string cur;
    bool inQuote = false;
    char quote = 0;
    for (size_t i = 0; i < inner.size(); ++i) {
        char c = inner[i];
        if (inQuote) {
            if (c == quote && (i == 0 || inner[i - 1] != '\\')) inQuote = false;
            cur.push_back(c);
        } else if (c == '"' || c == '\'') {
            inQuote = true;
            quote = c;
            cur.push_back(c);
        } else if (c == ',') {
            out.push_back(TomlString(cur));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!Trim(cur).empty()) out.push_back(TomlString(cur));
    return out;
}

std::vector<std::string> JsonStringList(const Json& value) {
    std::vector<std::string> out;
    if (value.is_string()) {
        out.push_back(value.get<std::string>());
    } else if (value.is_array()) {
        for (const auto& v : value) {
            if (v.is_string()) out.push_back(v.get<std::string>());
            else if (v.is_object() && v.contains("name") && v["name"].is_string()) out.push_back(v["name"].get<std::string>());
        }
    }
    return out;
}

void AddDependencies(Json& mod, const Json& deps, const std::string& type) {
    if (!deps.is_object()) return;
    if (!mod.contains("dependencyList") || !mod["dependencyList"].is_array()) mod["dependencyList"] = Json::array();
    for (auto it = deps.begin(); it != deps.end(); ++it) {
        auto versions = JsonStringList(it.value());
        Json dep{{"modId", it.key()}, {"mandatory", type == "required"}, {"type", type}, {"versionRange", ""}};
        if (!versions.empty()) dep["versionRange"] = Join(versions, " ");
        mod["dependencyList"].push_back(dep);
    }
}

Json MakeFallbackMod(const std::string& displayName) {
    std::string stem = displayName;
    auto slash = stem.find_last_of("/\\");
    if (slash != std::string::npos) stem = stem.substr(slash + 1);
    if (EndsWith(ToLower(stem), ".disabled")) stem = stem.substr(0, stem.size() - 9);
    if (EndsWith(ToLower(stem), ".jar")) stem = stem.substr(0, stem.size() - 4);
    std::string id = ToLower(stem);
    std::string clean;
    for (char c : id)
        if (std::isalnum((unsigned char)c) || c == '_' || c == '-') clean.push_back(c);
    if (clean.empty()) clean = "unknown_mod";
    return Json{{"id", clean}, {"name", stem.empty() ? clean : stem}, {"version", "未知"}, {"description", ""},
                {"authors", Json::array()}, {"loader", "unknown"}, {"dependencyList", Json::array()}};
}

} // namespace

bool VersionSatisfies(const std::string& version, const std::string& range) {
    auto r = Trim(range);
    if (r.empty() || r == "*" || r == "任何" || r == "any") return true;
    if (version.empty() || version == "未知") return true;
    auto alternatives = Split(r, '|', true);
    for (std::string alt : alternatives) {
        alt = Trim(alt);
        if (alt.empty()) continue;
        // Forge / Maven style: [1.0,2.0), (1.0,], [1.0]
        if ((alt.front() == '[' || alt.front() == '(') && (alt.back() == ']' || alt.back() == ')')) {
            bool includeLo = alt.front() == '[', includeHi = alt.back() == ']';
            auto inner = alt.substr(1, alt.size() - 2);
            auto comma = inner.find(',');
            if (comma == std::string::npos) return CompareVersion(version, inner) == 0;
            std::string lo = Trim(inner.substr(0, comma)), hi = Trim(inner.substr(comma + 1));
            bool ok = true;
            if (!lo.empty()) {
                int cmp = CompareVersion(version, lo);
                ok = ok && (includeLo ? cmp >= 0 : cmp > 0);
            }
            if (!hi.empty()) {
                int cmp = CompareVersion(version, hi);
                ok = ok && (includeHi ? cmp <= 0 : cmp < 0);
            }
            if (ok) return true;
            continue;
        }
        auto terms = Split(ReplaceAll(alt, ",", " "), ' ', true);
        bool ok = true;
        for (size_t i = 0; i < terms.size(); ++i) {
            std::string term = terms[i];
            if (i + 1 < terms.size() && (term == ">" || term == ">=" || term == "<" || term == "<=" || term == "=")) {
                term += terms[++i];
            }
            if (!SatisfyComparator(version, term)) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

Mods::Mods(std::shared_ptr<Store> store, EventEmitter emitter) : store_(std::move(store)), emitter_(std::move(emitter)) {}

void Mods::SetEmitter(EventEmitter emitter) {
    std::lock_guard<std::mutex> lock(emitMutex_);
    emitter_ = std::move(emitter);
}

void Mods::Emit(const std::string& event, const Json& data) {
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(emitMutex_);
        emitter = emitter_;
    }
    if (emitter) emitter(event, data);
}

bool Mods::IsDisabledName(const std::string& name) { return EndsWith(ToLower(name), ".jar.disabled"); }

std::string Mods::CanonicalName(const std::string& name) {
    if (IsDisabledName(name)) return name.substr(0, name.size() - 9);
    return name;
}

std::string Mods::StripOrderPrefix(const std::string& name) {
    if (name.size() > 4 && std::isdigit((unsigned char)name[0]) && std::isdigit((unsigned char)name[1]) &&
        std::isdigit((unsigned char)name[2]) && name[3] == '_')
        return name.substr(4);
    return name;
}

std::string Mods::FormatJarName(const std::string& fileName, Json& /*meta*/) {
    std::string name = Trim(fileName);
    if (!EndsWith(ToLower(name), ".jar") && !EndsWith(ToLower(name), ".jar.disabled")) name += ".jar";
    return SanitizeFilename(name);
}

std::string Mods::IconDataUrl(const std::vector<uint8_t>& bytes, const std::string& name) {
    if (bytes.empty() || bytes.size() > 160 * 1024) return "";
    auto lower = ToLower(name);
    std::string mime = "image/png";
    if (EndsWith(lower, ".jpg") || EndsWith(lower, ".jpeg")) mime = "image/jpeg";
    else if (EndsWith(lower, ".gif")) mime = "image/gif";
    else if (EndsWith(lower, ".webp")) mime = "image/webp";
    else if (!EndsWith(lower, ".png")) {
        if (bytes.size() >= 4 && bytes[0] == 0x89 && bytes[1] == 'P') mime = "image/png";
        else if (bytes.size() >= 3 && bytes[0] == 0xFF && bytes[1] == 0xD8) mime = "image/jpeg";
        else return "";
    }
    return "data:" + mime + ";base64," + Base64Encode(bytes);
}

void Mods::ParseDependencies(const Json& deps, const std::string& fromId, const std::string& kind, Json& edges) {
    if (!deps.is_object()) return;
    std::string type = kind == "depends" ? "required" : (kind == "breaks" || kind == "conflicts" || kind == "incompatible") ? "incompatible" : "optional";
    for (auto it = deps.begin(); it != deps.end(); ++it) {
        auto versions = JsonStringList(it.value());
        Json e{{"from", fromId}, {"modId", it.key()}, {"type", type}, {"mandatory", type == "required"}, {"versionRange", ""}};
        if (!versions.empty()) e["versionRange"] = Join(versions, " ");
        edges.push_back(e);
    }
}

std::vector<Json> Mods::ParseFabricJson(const Json& doc, const std::string& loader, const std::string& iconData) {
    Json mod{{"id", doc.value("id", "unknown")}, {"name", doc.value("name", doc.value("id", "unknown"))},
             {"version", doc.value("version", "未知")}, {"description", ""}, {"authors", Json::array()},
             {"loader", loader}, {"dependencyList", Json::array()}};
    if (doc.contains("description")) {
        if (doc["description"].is_string()) mod["description"] = doc["description"];
        else if (doc["description"].is_object() && doc["description"].contains("text"))
            mod["description"] = doc["description"]["text"];
    }
    if (doc.contains("authors")) {
        auto authors = JsonStringList(doc["authors"]);
        if (!authors.empty()) {
            mod["authors"] = authors;
        } else if (doc["authors"].is_array()) {
            for (const auto& a : doc["authors"]) {
                if (a.is_object()) {
                    if (a.contains("name")) mod["authors"].push_back(a.value("name", ""));
                }
            }
        }
    }
    if (doc.contains("icon")) {
        if (doc["icon"].is_string()) mod["_iconFile"] = doc["icon"];
        else if (doc["icon"].is_object()) {
            std::string best;
            for (auto it = doc["icon"].begin(); it != doc["icon"].end(); ++it)
                if (it.value().is_string() && (best.empty() || atoi(it.key().c_str()) > 0)) best = it.value().get<std::string>();
            if (!best.empty()) mod["_iconFile"] = best;
        }
    }
    for (const char* kind : {"depends", "recommends", "suggests", "breaks", "conflicts"}) {
        if (doc.contains(kind)) {
            Json tmp = Json::array();
            ParseDependencies(doc[kind], doc.value("id", "unknown"), kind, tmp);
            for (const auto& e : tmp) {
                Json d{{"modId", e["modId"]}, {"mandatory", e["mandatory"]}, {"type", e["type"]}, {"versionRange", e["versionRange"]}};
                mod["dependencyList"].push_back(d);
            }
        }
    }
    if (!iconData.empty()) mod["icon"] = iconData;
    return {mod};
}

std::vector<Json> Mods::ParseQuiltJson(const Json& doc, const std::string& iconData) {
    const auto& ql = doc.contains("quilt_loader") && doc["quilt_loader"].is_object() ? doc["quilt_loader"] : Json::object();
    const auto& meta = doc.contains("metadata") && doc["metadata"].is_object() ? doc["metadata"] : Json::object();
    Json mod{{"id", ql.value("id", "unknown")}, {"name", meta.value("name", ql.value("id", "unknown"))},
             {"version", ql.value("version", "未知")}, {"description", meta.value("description", "")},
             {"authors", Json::array()}, {"loader", "quilt"}, {"dependencyList", Json::array()}};
    if (!iconData.empty()) mod["icon"] = iconData;
    if (meta.contains("contributors")) {
        for (auto it = meta["contributors"].begin(); it != meta["contributors"].end(); ++it) {
            mod["authors"].push_back(it.key());
        }
    }
    auto addList = [&](const Json& list, const std::string& type) {
        if (!list.is_array()) return;
        for (const auto& d : list) {
            if (!d.is_object()) continue;
            std::string id = d.value("id", "");
            if (id.empty()) continue;
            std::string range;
            if (d.contains("versions")) {
                auto vs = JsonStringList(d["versions"]);
                if (!vs.empty()) range = Join(vs, " ");
            }
            bool optional = d.value("optional", false) || type == "optional";
            mod["dependencyList"].push_back(Json{{"modId", id}, {"mandatory", type == "required" && !optional},
                                                 {"type", optional ? "optional" : type}, {"versionRange", range}});
        }
    };
    if (ql.contains("depends")) addList(ql["depends"], "required");
    if (ql.contains("breaks")) addList(ql["breaks"], "incompatible");
    if (doc.contains("depends")) addList(doc["depends"], "required");
    return {mod};
}

std::vector<Json> Mods::ParseForgeToml(const std::string& toml, const std::string& loader, const std::string& iconData) {
    std::vector<Json> mods;
    std::vector<Json> deps;
    enum class Mode { None, Mod, Dep } mode = Mode::None;
    auto lines = Split(toml, '\n', false);
    for (auto line : lines) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string s = Trim(StripTomlComment(line));
        if (s.empty()) continue;
        if (StartsWith(s, "[[") && EndsWith(s, "]]")) {
            std::string section = Trim(s.substr(2, s.size() - 4));
            if (section == "mods") {
                mode = Mode::Mod;
                mods.push_back(Json{{"id", ""}, {"name", ""}, {"version", "未知"}, {"description", ""},
                                    {"authors", Json::array()}, {"loader", loader}, {"dependencyList", Json::array()}});
            } else if (StartsWith(section, "dependencies.")) {
                mode = Mode::Dep;
                std::string from = section.substr(13);
                // Quoted dependency section names are possible.
                if (from.size() >= 2 && (from.front() == '"' || from.front() == '\'')) from = from.substr(1, from.size() - 2);
                deps.push_back(Json{{"from", from}, {"modId", ""}, {"mandatory", true}, {"type", "required"}, {"versionRange", ""}});
            } else {
                mode = Mode::None;
            }
            continue;
        }
        if (StartsWith(s, "[")) {
            mode = Mode::None;
            continue;
        }
        auto eq = s.find('=');
        if (eq == std::string::npos || mode == Mode::None) continue;
        std::string key = Trim(s.substr(0, eq));
        std::string raw = Trim(s.substr(eq + 1));
        if (mode == Mode::Mod && !mods.empty()) {
            auto& mod = mods.back();
            if (key == "modId") mod["id"] = TomlString(raw);
            else if (key == "displayName") mod["name"] = TomlString(raw);
            else if (key == "version") mod["version"] = TomlString(raw);
            else if (key == "description") mod["description"] = TomlString(raw);
            else if (key == "logoFile") mod["_iconFile"] = TomlString(raw);
            else if (key == "authors") {
                auto authors = TomlArray(raw);
                if (authors.empty()) {
                    for (const auto& a : Split(TomlString(raw), ',', true)) mod["authors"].push_back(Trim(a));
                } else {
                    for (const auto& a : authors)
                        if (a.is_string()) mod["authors"].push_back(a);
                }
            }
        } else if (mode == Mode::Dep && !deps.empty()) {
            auto& dep = deps.back();
            if (key == "modId") dep["modId"] = TomlString(raw);
            else if (key == "mandatory") dep["mandatory"] = ToLower(TomlString(raw)) != "false";
            else if (key == "versionRange") dep["versionRange"] = TomlString(raw);
            else if (key == "type") dep["type"] = ToLower(TomlString(raw));
        }
    }
    // Attach dependency entries to their owning mod.
    for (auto& mod : mods) {
        if (mod["id"].get<std::string>().empty()) mod["id"] = "unknown";
        if (mod["name"].get<std::string>().empty()) mod["name"] = mod["id"];
        std::string id = mod["id"];
        for (const auto& dep : deps) {
            if (dep.value("from", "") != id) continue;
            std::string type = dep.value("type", "required");
            if (!dep.value("mandatory", true) && type == "required") type = "optional";
            if (type == "discouraged") type = "incompatible";
            if (type != "required" && type != "optional" && type != "incompatible") type = "required";
            mod["dependencyList"].push_back(Json{{"modId", dep.value("modId", "")}, {"mandatory", type == "required"},
                                                 {"type", type}, {"versionRange", dep.value("versionRange", "")}});
        }
        if (!iconData.empty()) mod["icon"] = iconData;
    }
    if (mods.empty()) return {};
    return mods;
}

std::vector<Json> Mods::ParseMcmodInfo(const Json& doc) {
    std::vector<Json> mods;
    Json list = doc;
    if (doc.is_object() && doc.contains("modList")) list = doc["modList"];
    if (list.is_object()) list = Json::array({list});
    if (!list.is_array()) return mods;
    for (const auto& item : list) {
        if (!item.is_object()) continue;
        Json mod{{"id", item.value("modid", "unknown")}, {"name", item.value("name", item.value("modid", "unknown"))},
                 {"version", item.value("version", "未知")}, {"description", item.value("description", "")},
                 {"authors", JsonStringList(item.value("authorList", Json::array()))}, {"loader", "forge"},
                 {"dependencyList", Json::array()}};
        if (item.contains("dependencies")) {
            for (const auto& d : item["dependencies"]) {
                if (!d.is_string()) continue;
                std::string id = d.get<std::string>();
                std::string range;
                auto sep = id.find('@');
                if (sep != std::string::npos) {
                    range = id.substr(sep + 1);
                    id = id.substr(0, sep);
                }
                mod["dependencyList"].push_back(Json{{"modId", id}, {"mandatory", true}, {"type", "required"}, {"versionRange", range}});
            }
        }
        mods.push_back(mod);
    }
    return mods;
}

Json Mods::ParseJarBytes(const std::vector<uint8_t>& bytes, const std::string& displayName, int depth) {
    ZipReader zip;
    std::string zipError;
    if (!zip.OpenBytes(bytes, &zipError)) {
        Json fallback = MakeFallbackMod(displayName);
        fallback["error"] = zipError;
        fallback["mods"] = Json::array({fallback});
        fallback.erase("error");
        fallback["dependencyEdges"] = Json::array();
        fallback["dependencies"] = Json::array();
        fallback["nested"] = Json::array();
        return Json{{"mods", Json::array({fallback})}, {"primaryId", fallback["id"]}, {"name", fallback["name"]},
                    {"version", fallback["version"]}, {"description", ""}, {"authors", Json::array()},
                    {"nested", Json::array()}, {"dependencies", Json::array()}, {"dependencyEdges", Json::array()},
                    {"icon", ""}, {"error", zipError}};
    }
    std::vector<Json> mods;
    std::string iconData;
    auto readText = [&](const std::string& name) -> std::optional<std::string> { return zip.ReadText(name); };
    std::string detectedLoader = "unknown";
    auto parseJson = [&](const std::optional<std::string>& text) -> Json {
        if (!text) return Json();
        try {
            Json parsed = Json::parse(*text);
            return parsed;
        } catch (...) {
            return Json();
        }
    };
    if (zip.HasEntry("fabric.mod.json")) {
        detectedLoader = "fabric";
        mods = ParseFabricJson(parseJson(readText("fabric.mod.json")), "fabric", "");
    } else if (zip.HasEntry("quilt.mod.json")) {
        detectedLoader = "quilt";
        mods = ParseQuiltJson(parseJson(readText("quilt.mod.json")), "");
    } else if (zip.HasEntry("META-INF/neoforge.mods.toml") || zip.HasEntry("META-INF/mods.toml")) {
        detectedLoader = zip.HasEntry("META-INF/neoforge.mods.toml") ? "neoforge" : "forge";
        auto text = readText(zip.HasEntry("META-INF/neoforge.mods.toml") ? "META-INF/neoforge.mods.toml" : "META-INF/mods.toml");
        if (text) mods = ParseForgeToml(*text, detectedLoader, "");
    } else if (zip.HasEntry("mcmod.info")) {
        detectedLoader = "forge";
        mods = ParseMcmodInfo(parseJson(readText("mcmod.info")));
    }
    if (mods.empty()) mods.push_back(MakeFallbackMod(displayName));
    // Extract a small icon if metadata names one.
    std::string iconFile;
    for (const auto& m : mods)
        if (m.contains("_iconFile") && m["_iconFile"].is_string()) {
            iconFile = m["_iconFile"].get<std::string>();
            break;
        }
    if (!iconFile.empty()) {
        auto iconBytes = zip.Read(iconFile, 160 * 1024);
        if (iconBytes) iconData = IconDataUrl(*iconBytes, iconFile);
    }
    Json cleanMods = Json::array();
    Json topDeps = Json::array();
    Json allEdges = Json::array();
    for (auto& m : mods) {
        Json entry{{"id", m.value("id", "unknown")}, {"name", m.value("name", m.value("id", "unknown"))},
                   {"version", m.value("version", "未知")}, {"description", m.value("description", "")},
                   {"authors", m.value("authors", Json::array())}, {"loader", m.value("loader", detectedLoader)}};
        cleanMods.push_back(entry);
        for (const auto& dep : m.value("dependencyList", Json::array())) {
            Json edge = dep;
            edge["from"] = entry["id"];
            allEdges.push_back(edge);
            Json publicDep{{"modId", dep.value("modId", "")}, {"mandatory", dep.value("mandatory", true)},
                           {"type", dep.value("type", "required")}, {"versionRange", dep.value("versionRange", "")}};
            topDeps.push_back(publicDep);
        }
    }
    // Nested jars (Fabric/Quilt META-INF/jars, Forge/NeoForge META-INF/jarjar).
    Json nested = Json::array();
    if (depth < 2) {
        for (const auto& entry : zip.List()) {
            std::string lower = ToLower(entry.name);
            if (entry.isDir || !EndsWith(lower, ".jar")) continue;
            bool isNested = StartsWith(lower, "meta-inf/jars/") || StartsWith(lower, "meta-inf/jarjar/");
            if (!isNested) continue;
            auto nestedBytes = zip.ReadIndex(entry.index, 80ull * 1024 * 1024);
            if (!nestedBytes) continue;
            Json nestedMeta = ParseJarBytes(*nestedBytes, entry.name, depth + 1);
            for (const auto& nm : nestedMeta.value("mods", Json::array())) {
                Json n{{"id", nm.value("id", "unknown")}, {"name", nm.value("name", nm.value("id", "unknown"))},
                       {"version", nm.value("version", "未知")}, {"path", entry.name},
                       {"description", nm.value("description", "")}};
                nested.push_back(n);
            }
            for (const auto& edge : nestedMeta.value("dependencyEdges", Json::array())) allEdges.push_back(edge);
        }
        // NeoForge jarjar metadata can name nested jars that are not under the usual path.
        if (zip.HasEntry("META-INF/jarjar/metadata.json")) {
            auto jarjar = parseJson(readText("META-INF/jarjar/metadata.json"));
            if (jarjar.is_object() && jarjar.contains("jars") && jarjar["jars"].is_array()) {
                for (const auto& item : jarjar["jars"]) {
                    if (!item.is_object() || !item.contains("path")) continue;
                    std::string path = item["path"].get<std::string>();
                    bool exists = false;
                    for (const auto& n : nested)
                        if (n.value("path", "") == path) exists = true;
                    if (exists) continue;
                    auto data = zip.Read(path, 80ull * 1024 * 1024);
                    if (!data) continue;
                    Json nestedMeta = ParseJarBytes(*data, path, depth + 1);
                    for (const auto& nm : nestedMeta.value("mods", Json::array())) {
                        nested.push_back(Json{{"id", nm.value("id", "unknown")}, {"name", nm.value("name", nm.value("id", "unknown"))},
                                              {"version", nm.value("version", "未知")}, {"path", path},
                                              {"description", nm.value("description", "")}});
                    }
                    for (const auto& edge : nestedMeta.value("dependencyEdges", Json::array())) allEdges.push_back(edge);
                }
            }
        }
    }
    auto primary = cleanMods[0];
    return Json{{"mods", cleanMods}, {"primaryId", primary["id"]}, {"name", primary["name"]},
                {"version", primary["version"]}, {"description", primary.value("description", "")},
                {"authors", primary.value("authors", Json::array())}, {"nested", nested},
                {"dependencies", topDeps}, {"dependencyEdges", allEdges}, {"icon", iconData}};
}

Json Mods::ReadJarMetadata(const fs::path& jarPath) {
    auto bytes = ReadBytes(jarPath);
    if (!bytes) return Json{{"error", "无法读取 JAR 文件"}};
    auto info = ParseJarBytes(*bytes, PathUtf8(jarPath.filename()));
    info["sha1"] = Sha1Bytes(*bytes);
    return info;
}

Json Mods::EnrichMod(const std::string& /*instanceId*/, const Json& raw, const Json& inst, bool enabled,
                     const std::string& actualName, const std::string& canonical, int order) {
    Json out = raw;
    out["filename"] = actualName;
    out["canonicalName"] = canonical;
    out["enabled"] = enabled;
    out["locked"] = inst.contains("modLocks") && inst["modLocks"].is_object() &&
                    inst["modLocks"].value(canonical, false);
    out["order"] = order;
    if (inst.contains("modSources") && inst["modSources"].is_object()) {
        auto it = inst["modSources"].find("mods/" + canonical);
        if (it != inst["modSources"].end()) out["source"] = *it;
    }
    return out;
}

Json Mods::List(const std::string& instanceId) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    auto modsDir = store_->GameDir(instanceId) / L"mods";
    EnsureDir(modsDir);
    struct FileItem { std::string name, canonical; bool enabled; fs::path path; };
    std::vector<FileItem> files;
    std::error_code ec;
    for (auto& entry : fs::directory_iterator(modsDir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        auto name = PathUtf8(entry.path().filename());
        auto lower = ToLower(name);
        if (!EndsWith(lower, ".jar") && !EndsWith(lower, ".jar.disabled")) continue;
        files.push_back({name, CanonicalName(name), !IsDisabledName(name), entry.path()});
    }
    std::vector<std::string> orderList;
    if (inst.contains("modOrder") && inst["modOrder"].is_array())
        for (const auto& x : inst["modOrder"])
            if (x.is_string()) orderList.push_back(x.get<std::string>());
    auto orderIndex = [&](const std::string& canonical) -> int {
        for (size_t i = 0; i < orderList.size(); ++i)
            if (orderList[i] == canonical) return (int)i;
        return (int)orderList.size() + 1;
    };
    std::sort(files.begin(), files.end(), [&](const FileItem& a, const FileItem& b) {
        int oa = orderIndex(a.canonical), ob = orderIndex(b.canonical);
        if (oa != ob) return oa < ob;
        return ToLower(a.name) < ToLower(b.name);
    });
    Json mods = Json::array();
    int enabledCount = 0, disabledCount = 0, lockedCount = 0;
    int order = 0;
    for (const auto& f : files) {
        uint64_t size = FileSize(f.path);
        auto mtime = FileMtimeMs(f.path);
        std::string key = PathUtf8(f.path) + "|" + std::to_string(size) + "|" + std::to_string(mtime);
        Json raw;
        {
            std::lock_guard<std::mutex> lock(cacheMutex_);
            auto it = cache_.find(key);
            if (it != cache_.end()) raw = it->second;
        }
        if (raw.is_null()) {
            auto bytes = ReadBytes(f.path);
            if (!bytes) {
                raw = Json{{"mods", Json::array()}, {"primaryId", "unknown"}, {"name", f.name}, {"version", "未知"},
                           {"nested", Json::array()}, {"dependencies", Json::array()}, {"dependencyEdges", Json::array()}};
            } else {
                raw = ParseJarBytes(*bytes, f.name);
                raw["sha1"] = Sha1Bytes(*bytes);
            }
            {
                std::lock_guard<std::mutex> lock(cacheMutex_);
                cache_[key] = raw;
                if (cache_.size() > 500) cache_.clear();
            }
        }
        auto enriched = EnrichMod(instanceId, raw, inst, f.enabled, f.name, f.canonical, order++);
        enriched["size"] = size;
        if (f.enabled) ++enabledCount; else ++disabledCount;
        if (enriched.value("locked", false)) ++lockedCount;
        mods.push_back(std::move(enriched));
    }
    return Json{{"instanceId", instanceId}, {"mods", mods}, {"modsDir", PathUtf8(modsDir)},
                {"counts", Json{{"total", mods.size()}, {"enabled", enabledCount}, {"disabled", disabledCount},
                                {"locked", lockedCount}}}};
}

Json Mods::Bulk(const std::string& instanceId, const std::string& rawAction, const std::vector<std::string>& filenames) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    auto action = ToLower(rawAction);
    if (action != "enable" && action != "disable" && action != "lock" && action != "unlock" && action != "delete")
        throw AppError("INVALID_ACTION", "不支持的模组操作：" + rawAction);
    auto modsDir = store_->GameDir(instanceId) / L"mods";
    if (!inst.contains("modLocks") || !inst["modLocks"].is_object()) inst["modLocks"] = Json::object();
    if (!inst.contains("modSources") || !inst["modSources"].is_object()) inst["modSources"] = Json::object();
    if (!inst.contains("modOrder") || !inst["modOrder"].is_array()) inst["modOrder"] = Json::array();
    int changed = 0;
    for (const auto& requested : filenames) {
        auto actualName = PathUtf8(U8Path(requested).filename());
        if (actualName.empty() || actualName.find("..") != std::string::npos) continue;
        auto sourcePath = modsDir / Wide(actualName);
        if (!FileExists(sourcePath)) {
            // Callers may pass a canonical name instead of the current on-disk name.
            auto alt = modsDir / Wide(CanonicalName(actualName));
            if (FileExists(alt)) actualName = CanonicalName(actualName), sourcePath = alt;
            else if (FileExists(modsDir / (Wide(CanonicalName(actualName)) + L".disabled"))) {
                actualName = CanonicalName(actualName) + ".disabled";
                sourcePath = modsDir / Wide(actualName);
            } else continue;
        }
        auto canonical = CanonicalName(actualName);
        bool enabled = !IsDisabledName(actualName);
        std::error_code ec;
        if (action == "enable" && !enabled) {
            auto target = modsDir / Wide(canonical);
            if (fs::exists(target, ec)) throw AppError("CONFLICT", "无法启用 " + canonical + "：同名模组已存在且处于启用状态");
            fs::rename(sourcePath, target, ec);
            if (ec) throw AppError("IO_ERROR", "启用模组失败：" + canonical);
            ++changed;
        } else if (action == "disable" && enabled) {
            auto target = modsDir / Wide(canonical + ".disabled");
            fs::rename(sourcePath, target, ec);
            if (ec) throw AppError("IO_ERROR", "禁用模组失败：" + canonical);
            ++changed;
        } else if (action == "lock") {
            if (!inst["modLocks"].value(canonical, false)) {
                inst["modLocks"][canonical] = true;
                ++changed;
            }
        } else if (action == "unlock") {
            if (inst["modLocks"].value(canonical, false)) {
                inst["modLocks"][canonical] = false;
                ++changed;
            }
        } else if (action == "delete") {
            fs::remove(sourcePath, ec);
            inst["modLocks"].erase(canonical);
            inst["modSources"].erase("mods/" + canonical);
            Json newOrder = Json::array();
            for (const auto& o : inst["modOrder"])
                if (o.is_string() && o.get<std::string>() != canonical) newOrder.push_back(o);
            inst["modOrder"] = newOrder;
            ++changed;
        }
    }
    if (changed > 0) store_->SaveInstance(inst);
    auto listing = List(instanceId);
    if (changed > 0) Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
    return listing;
}

Json Mods::Reorder(const std::string& instanceId, const std::vector<std::string>& filenames, bool apply) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    auto modsDir = store_->GameDir(instanceId) / L"mods";
    auto listingBefore = List(instanceId);
    Json currentMods = listingBefore["mods"];
    std::unordered_map<std::string, Json> byCanonical;
    for (const auto& m : currentMods) byCanonical[m.value("canonicalName", "")] = m;
    std::vector<std::string> desired;
    for (const auto& name : filenames) {
        auto canonical = CanonicalName(PathUtf8(U8Path(name).filename()));
        if (byCanonical.count(canonical) && std::find(desired.begin(), desired.end(), canonical) == desired.end())
            desired.push_back(canonical);
    }
    for (const auto& m : currentMods) {
        auto c = m.value("canonicalName", "");
        if (byCanonical.count(c) && std::find(desired.begin(), desired.end(), c) == desired.end()) desired.push_back(c);
    }
    if (!inst.contains("modLocks") || !inst["modLocks"].is_object()) inst["modLocks"] = Json::object();
    if (!inst.contains("modSources") || !inst["modSources"].is_object()) inst["modSources"] = Json::object();
    if (!apply) {
        inst["modOrder"] = desired;
        store_->SaveInstance(inst);
        return Json{{"mods", List(instanceId)["mods"]}, {"applied", false}};
    }
    // Apply real numeric prefixes so the filesystem enumeration order reflects the chosen order.
    struct Rename { std::string oldCanonical, newCanonical, actualName; bool enabled; int oldIndex; };
    std::vector<Rename> renames;
    for (size_t i = 0; i < desired.size(); ++i) {
        const auto& oldC = desired[i];
        if (!byCanonical.count(oldC)) continue;
        const auto& m = byCanonical[oldC];
        std::string base = StripOrderPrefix(oldC);
        char prefix[16];
        std::snprintf(prefix, sizeof(prefix), "%03zu_", i + 1);
        std::string newC = prefix + base;
        renames.push_back({oldC, newC, m.value("filename", ""), m.value("enabled", false), (int)i});
    }
    // Two-phase rename avoids collisions when only the numeric prefix changes.
    std::vector<fs::path> temps;
    for (auto& r : renames) {
        auto oldPath = modsDir / Wide(r.actualName);
        auto tmpPath = modsDir / (L".hbc-reorder-" + Wide(NewId(4)) + L".tmp");
        std::error_code ec;
        fs::rename(oldPath, tmpPath, ec);
        if (ec) {
            // Roll back already moved files.
            throw AppError("IO_ERROR", "无法重命名模组文件：" + r.actualName);
        }
        temps.push_back(tmpPath);
    }
    Json newLocks = Json::object();
    Json newSources = Json::object();
    for (size_t i = 0; i < renames.size(); ++i) {
        auto& r = renames[i];
        std::string targetName = r.newCanonical + (r.enabled ? "" : ".disabled");
        auto targetPath = modsDir / Wide(targetName);
        std::error_code ec;
        fs::rename(temps[i], targetPath, ec);
        if (ec) throw AppError("IO_ERROR", "无法移动重命名后的模组：" + targetName);
        if (inst["modLocks"].contains(r.oldCanonical)) newLocks[r.newCanonical] = inst["modLocks"][r.oldCanonical];
        if (inst["modSources"].contains("mods/" + r.oldCanonical))
            newSources["mods/" + r.newCanonical] = inst["modSources"]["mods/" + r.oldCanonical];
    }
    inst["modLocks"] = newLocks;
    inst["modSources"] = newSources;
    inst["modOrder"] = desired; // canonical names have new prefixes now; rebuild below
    Json orderAfter = Json::array();
    for (const auto& r : renames) orderAfter.push_back(r.newCanonical);
    inst["modOrder"] = orderAfter;
    store_->SaveInstance(inst);
    Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
    return Json{{"mods", List(instanceId)["mods"]}, {"applied", true}};
}

Json Mods::Relations(const std::string& instanceId) {
    auto listing = List(instanceId);
    Json nodes = Json::array();
    Json edges = Json::array();
    Json issues = Json::array();
    std::unordered_map<std::string, std::string> idToNode;      // mod id -> preferred node id
    std::unordered_map<std::string, std::vector<Json>> candidates;
    int topCount = (int)listing["mods"].size();
    int embeddedCount = 0;
    int serial = 0;
    for (const auto& m : listing["mods"]) {
        std::string nodeId = m.value("primaryId", "unknown") + "#" + std::to_string(serial++);
        // Use modId as the public node id when it is unique; suffixes keep collisions renderable.
        Json node{{"id", m.value("primaryId", "unknown")}, {"label", m.value("name", m.value("filename", "?"))},
                  {"version", m.value("version", "未知")}, {"kind", m.value("enabled", true) ? "mod" : "disabled"},
                  {"filename", m.value("filename", "")}, {"icon", m.value("icon", "")}, {"modId", m.value("primaryId", "")}};
        nodes.push_back(node);
        candidates[m.value("primaryId", "")].push_back(node);
        if (!idToNode.count(m.value("primaryId", ""))) idToNode[m.value("primaryId", "")] = node["id"];
        for (const auto& n : m.value("nested", Json::array())) {
            std::string enode = "embedded:" + std::to_string(serial++);
            Json en{{"id", enode}, {"label", n.value("name", n.value("id", "embedded"))},
                    {"version", n.value("version", "未知")}, {"kind", "embedded"},
                    {"filename", m.value("filename", "")}, {"modId", n.value("id", "")},
                    {"path", n.value("path", "")}, {"parent", m.value("primaryId", "")}};
            nodes.push_back(en);
            candidates[n.value("id", "")].push_back(en);
            if (!idToNode.count(n.value("id", ""))) idToNode[n.value("id", "")] = enode;
            ++embeddedCount;
            Json edge{{"from", m.value("primaryId", "")}, {"to", enode}, {"type", "embedded"},
                      {"status", "embedded"}, {"range", ""}};
            edges.push_back(edge);
        }
    }
    // Duplicate mod ids among top-level jars are always suspicious.
    std::unordered_map<std::string, int> idSeen;
    for (const auto& m : listing["mods"]) idSeen[m.value("primaryId", "")]++;
    for (const auto& [id, count] : idSeen) {
        if (count > 1) {
            issues.push_back(Json{{"severity", "error"}, {"code", "DUPLICATE_MOD"}, {"title", "检测到重复模组：" + id},
                                  {"detail", "存在 " + std::to_string(count) + " 个同 ID 的模组，游戏可能无法启动。请禁用或删除多余版本。"},
                                  {"modId", id}});
        }
    }
    int missingCount = 0, conflictCount = 0, satisfiedCount = 0;
    const std::set<std::string> builtInDependencies = {
        "minecraft", "fabricloader", "fabric-loader", "quilt_loader", "quilt-loader", "quiltloader",
        "java", "forge", "neoforge", "fml", "fml_loader"};
    for (const auto& m : listing["mods"]) {
        for (const auto& e : m.value("dependencyEdges", Json::array())) {
            std::string from = e.value("from", "");
            std::string target = e.value("modId", "");
            std::string type = e.value("type", "required");
            if (target.empty() || target == from) continue;
            if (builtInDependencies.count(ToLower(target))) continue;
            std::string fromNode = idToNode.count(from) ? idToNode[from] : from;
            auto found = candidates.find(target);
            bool any = found != candidates.end() && !found->second.empty();
            Json chosenNode = any ? found->second.front() : Json();
            if (any) {
                // Prefer enabled top-level, then enabled embedded, then disabled.
                for (const auto& c : found->second) {
                    if (c.value("kind", "") == "mod") chosenNode = c;
                }
                if (chosenNode.value("kind", "") == "disabled") {
                    for (const auto& c : found->second)
                        if (c.value("kind", "") == "embedded") chosenNode = c;
                }
            }
            std::string range = e.value("versionRange", "");
            if (any) {
                std::string targetId = chosenNode.value("id", "");
                bool disabledOnly = chosenNode.value("kind", "") == "disabled";
                bool satisfiedRange = VersionSatisfies(chosenNode.value("version", ""), range);
                if (type == "incompatible") {
                    if (!disabledOnly) {
                        edges.push_back(Json{{"from", fromNode}, {"to", targetId}, {"type", "incompatible"},
                                             {"range", range}, {"status", "conflict"}});
                        issues.push_back(Json{{"severity", "error"}, {"code", "INCOMPATIBLE_MOD"},
                                              {"title", "模组冲突：" + m.value("name", from) + " ↔ " + chosenNode.value("label", target)},
                                              {"detail", "前者声明与 " + target + " 不兼容，请禁用或移除其中一个。此冲突常导致 Mixin 注入失败或启动崩溃。"},
                                              {"modId", from}, {"from", fromNode}, {"relatedIds", Json::array({targetId})}});
                        ++conflictCount;
                    }
                } else if (disabledOnly) {
                    edges.push_back(Json{{"from", fromNode}, {"to", targetId}, {"type", type}, {"range", range}, {"status", "disabled"}});
                    if (type == "required") {
                        issues.push_back(Json{{"severity", "error"}, {"code", "DEPENDENCY_DISABLED"},
                                              {"title", "必需依赖被禁用：" + target},
                                              {"detail", m.value("name", from) + " 需要 " + target + "，但它当前处于禁用状态。请启用该模组。"},
                                              {"modId", target}, {"from", fromNode}, {"relatedIds", Json::array({targetId})}});
                        ++missingCount;
                    }
                } else if (!satisfiedRange) {
                    edges.push_back(Json{{"from", fromNode}, {"to", targetId}, {"type", type}, {"range", range}, {"status", "conflict"}});
                    issues.push_back(Json{{"severity", type == "required" ? "error" : "warning"}, {"code", "VERSION_MISMATCH"},
                                          {"title", "依赖版本不匹配：" + target},
                                          {"detail", m.value("name", from) + " 要求 " + target + " 版本 " + range + "，当前安装的是 " +
                                                         chosenNode.value("version", "未知") + "。请更换兼容版本或更新模组。"},
                                          {"modId", target}, {"from", fromNode}, {"relatedIds", Json::array({targetId})}});
                    ++conflictCount;
                } else {
                    edges.push_back(Json{{"from", fromNode}, {"to", targetId}, {"type", type}, {"range", range}, {"status", "satisfied"}});
                    ++satisfiedCount;
                }
            } else if (type == "required") {
                std::string missingNodeId = "missing:" + target;
                if (!idToNode.count(missingNodeId)) {
                    Json mn{{"id", missingNodeId}, {"label", target}, {"version", ""}, {"kind", "missing"}, {"modId", target}};
                    nodes.push_back(mn);
                    idToNode[missingNodeId] = missingNodeId;
                }
                edges.push_back(Json{{"from", fromNode}, {"to", missingNodeId}, {"type", "required"}, {"range", range}, {"status", "missing"}});
                issues.push_back(Json{{"severity", "error"}, {"code", "MISSING_DEPENDENCY"},
                                      {"title", "缺少必需依赖：" + target},
                                      {"detail", m.value("name", from) + " 需要 " + target + (range.empty() ? "" : " (" + range + ")") +
                                                     "，但实例中没有找到。可以在资源页搜索并安装该依赖，或重新下载整合包。"},
                                      {"modId", target}, {"from", fromNode}, {"relatedIds", Json::array({missingNodeId})}});
                ++missingCount;
            }
            // Optional dependencies that are absent are intentionally not shown as problems.
        }
    }
    return Json{{"nodes", nodes}, {"edges", edges}, {"issues", issues},
                {"summary", Json{{"mods", topCount}, {"embedded", embeddedCount}, {"missing", missingCount},
                                 {"conflicts", conflictCount}, {"satisfied", satisfiedCount}}}};
}

Json Mods::CheckUpdates(const std::string& instanceId) {
    auto listing = List(instanceId);
    Json updates = Json::array();
    Json errors = Json::array();
    int checked = 0, lockedSkipped = 0;
    std::vector<Json> eligible;
    std::vector<std::string> hashes;
    for (const auto& m : listing["mods"]) {
        if (m.value("locked", false)) {
            ++lockedSkipped;
            continue;
        }
        auto sha1 = m.value("sha1", "");
        if (sha1.empty()) continue;
        eligible.push_back(m);
        hashes.push_back(sha1);
    }
    if (hashes.empty()) return Json{{"updates", updates}, {"checked", 0}, {"lockedSkipped", lockedSkipped}, {"errors", errors}};
    Json body{{"hashes", hashes}, {"algorithm", "sha1"}};
    Json instance = store_->GetInstance(instanceId);
    if (!instance.is_null()) {
        Json gameVersions = Json::array();
        if (!instance.value("versionId", "").empty()) gameVersions.push_back(instance.value("versionId", ""));
        if (!gameVersions.empty()) body["game_versions"] = gameVersions;
        std::string loaderType = ToLower(instance["loader"].value("type", "vanilla"));
        if (loaderType == "cleanroom") loaderType = "forge";
        if (!loaderType.empty() && loaderType != "vanilla" && loaderType != "labymod") {
            body["loaders"] = Json::array({loaderType});
        } else if (loaderType == "labymod") {
            body["loaders"] = Json::array({"fabric"});
        }
    }
    auto res = HttpPostJson("https://api.modrinth.com/v2/version_files/update", body.dump(),
                            {{"User-Agent", "HiteBirthCraft/1.2.0 (Minecraft launcher)"}}, 30000);
    if (!res.ok()) {
        errors.push_back(res.error.empty() ? "Modrinth 更新检查失败（HTTP " + std::to_string(res.status) + "）" : res.error);
        return Json{{"updates", updates}, {"checked", 0}, {"lockedSkipped", lockedSkipped}, {"errors", errors}};
    }
    Json versions;
    try {
        versions = Json::parse(res.body);
    } catch (...) {
        errors.push_back("Modrinth 返回了无效响应");
        return Json{{"updates", updates}, {"checked", 0}, {"lockedSkipped", lockedSkipped}, {"errors", errors}};
    }
    checked = (int)hashes.size();
    for (const auto& m : eligible) {
        auto sha1 = m.value("sha1", "");
        if (!versions.contains(sha1) || !versions[sha1].is_object()) continue;
        const auto& v = versions[sha1];
        const Json* chosenFile = nullptr;
        if (v.contains("files") && v["files"].is_array()) {
            for (const auto& f : v["files"]) {
                if (f.value("primary", false)) {
                    chosenFile = &f;
                    break;
                }
            }
            if (!chosenFile && !v["files"].empty()) chosenFile = &v["files"][0];
        }
        if (!chosenFile || !chosenFile->is_object()) continue;
        auto newSha1 = chosenFile->value("hashes", Json::object()).value("sha1", "");
        if (!newSha1.empty() && IEquals(newSha1, sha1)) continue; // already up to date
        Json upd{{"filename", m.value("filename", "")}, {"name", m.value("name", m.value("filename", ""))},
                 {"currentVersion", m.value("version", "未知")}, {"newVersion", v.value("version_number", v.value("name", "新版本"))},
                 {"versionId", v.value("id", "")}, {"projectId", v.value("project_id", "")},
                 {"fileName", chosenFile->value("filename", m.value("filename", ""))},
                 {"downloadUrl", chosenFile->value("url", "")},
                 {"fileSize", chosenFile->value("size", (int64_t)0)},
                 {"sha1", newSha1}, {"locked", false}, {"changelog", v.value("changelog", "")}};
        updates.push_back(upd);
    }
    // CurseForge updates require the official API key; mention when such files are present.
    for (const auto& m : eligible) {
        if (m.contains("source") && m["source"].value("source", "") == "curseforge") {
            errors.push_back("CurseForge 模组无法通过公共接口检查更新：" + m.value("filename", ""));
        }
    }
    return Json{{"updates", updates}, {"checked", checked}, {"lockedSkipped", lockedSkipped}, {"errors", errors}};
}

void Mods::ApplyUpdatesTask(TaskContext& ctx, const std::string& instanceId, const std::vector<std::string>& filenames) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    auto modsDir = store_->GameDir(instanceId) / L"mods";
    EnsureDir(modsDir);
    Json listing = List(instanceId);
    Json check = CheckUpdates(instanceId);
    if (check.contains("errors")) {
        for (const auto& e : check["errors"]) ctx.Log("提示：" + e.get<std::string>());
    }
    std::vector<Json> selected;
    int skippedLocked = 0;
    for (const auto& u : check["updates"]) {
        if (!filenames.empty()) {
            bool requested = false;
            for (const auto& f : filenames)
                if (f == u.value("filename", "") || f == u.value("canonicalName", "")) requested = true;
            if (!requested) continue;
        }
        // Check the live lock state (an update check result could be slightly stale).
        std::string fn = u.value("filename", "");
        bool locked = false;
        for (const auto& m : listing["mods"])
            if (m.value("filename", "") == fn && m.value("locked", false)) locked = true;
        if (locked) {
            ++skippedLocked;
            continue;
        }
        selected.push_back(u);
    }
    if (selected.empty()) {
        ctx.Log(skippedLocked > 0 ? "没有可更新的模组（已锁定 " + std::to_string(skippedLocked) + " 项被跳过）"
                                  : "所有模组均为最新版本");
        ctx.SetResult({{"updated", 0}, {"skippedLocked", skippedLocked}});
        return;
    }
    uint64_t total = 0;
    for (const auto& u : selected) total += (uint64_t)u.value("fileSize", (int64_t)0);
    uint64_t doneBase = 0;
    int updated = 0;
    for (const auto& u : selected) {
        ctx.ThrowIfCancelled();
        auto fn = u.value("fileName", "");
        if (fn.empty() || fn.find_first_of("/\\") != std::string::npos || fn.find("..") != std::string::npos)
            throw AppError("UPDATE_FAILED", "更新文件名无效");
        auto dest = modsDir / Wide(fn);
        ctx.SetDetail("更新 " + u.value("name", fn) + " → " + u.value("newVersion", ""));
        auto outcome = DownloadFile({u.value("downloadUrl", "")}, dest, u.value("sha1", ""),
                                    [&](uint64_t done, uint64_t) { if (total > 0) ctx.SetProgress(doneBase + done, total); },
                                    [&] { return ctx.Cancelled(); });
        if (outcome.cancelled) throw AppError("CANCELLED", "任务已取消");
        if (!outcome.ok) throw AppError("UPDATE_FAILED", "更新 " + fn + " 失败：" + outcome.error);
        // Remove the previous file if the new version has a different file name.
        auto oldFn = u.value("filename", "");
        if (oldFn != fn && !oldFn.empty()) {
            std::error_code ec;
            fs::remove(modsDir / Wide(oldFn), ec);
        }
        std::error_code ec;
        fs::remove(modsDir / Wide(u.value("filename", "") + ".disabled"), ec);
        Json instNow = store_->GetInstance(instanceId);
        if (!instNow.contains("modSources") || !instNow["modSources"].is_object()) instNow["modSources"] = Json::object();
        instNow["modSources"]["mods/" + fn] = Json{{"source", "modrinth"}, {"projectId", u.value("projectId", "")},
                                                   {"versionId", u.value("versionId", "")}, {"title", u.value("name", "")}};
        store_->SaveInstance(instNow);
        doneBase += (uint64_t)u.value("fileSize", (int64_t)0);
        ++updated;
        ctx.Log("已更新：" + fn + " → " + u.value("newVersion", ""));
    }
    if (total > 0) ctx.SetProgress(total, total);
    Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
    ctx.SetResult({{"updated", updated}, {"skippedLocked", skippedLocked}});
}

std::string Mods::ImportJarFile(const std::string& instanceId, const fs::path& source, bool overwrite) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    if (!FileExists(source)) throw AppError("FILE_NOT_FOUND", "找不到要导入的模组文件");
    if (!EndsWith(ToLower(PathUtf8(source.filename())), ".jar"))
        throw AppError("INVALID_FILE", "只能导入 .jar 格式的模组文件");
    auto modsDir = store_->GameDir(instanceId) / L"mods";
    EnsureDir(modsDir);
    auto fileName = SanitizeFilename(StripOrderPrefix(PathUtf8(source.filename())));
    auto dest = modsDir / Wide(fileName);
    std::error_code ec;
    if (fs::exists(dest, ec) && !overwrite)
        throw AppError("CONFLICT", "模组目录中已存在同名文件：" + fileName);
    fs::remove(modsDir / Wide(fileName + ".disabled"), ec);
    if (!CopyFileTo(source, dest)) throw AppError("IO_ERROR", "无法写入模组目录：" + fileName);
    if (!inst.contains("modOrder") || !inst["modOrder"].is_array()) inst["modOrder"] = Json::array();
    bool present = false;
    for (const auto& x : inst["modOrder"])
        if (x.is_string() && x.get<std::string>() == CanonicalName(fileName)) present = true;
    if (!present) inst["modOrder"].push_back(CanonicalName(fileName));
    store_->SaveInstance(inst);
    return fileName;
}

} // namespace hbc

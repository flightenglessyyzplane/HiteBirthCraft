#include "server_properties.hpp"
#include "crypto.hpp"

#include <algorithm>
#include <charconv>
#include <map>

namespace hbc {
namespace {
constexpr size_t maxSize = 1024 * 1024;
// https://docs.papermc.io/paper/reference/server-properties/
// https://zh.minecraft.wiki/w/Server.properties — limits here are editor limits.
const Json& Fields() {
    static const auto fields = [] {
        Json list = Json::array();
        auto add = [&](const char* key, const char* initial, const char* title, const char* zh,
                       const char* en, int min = 0, int max = 0, Json choices = nullptr) {
            const bool flag = !max && choices.is_null();
            if (flag) choices = Json::array({"true", "false"});
            list.push_back({{"key", key}, {"default", initial}, {"title", title}, {"zh", zh}, {"en", en},
                {"type", flag ? "boolean" : !max ? "enum" : std::string(key) == "motd" ? "text" : "integer"},
                {"min", min}, {"max", max}, {"choices", choices}});
        };
        add("motd", "A Minecraft Server", "服务器简介", "显示在多人游戏列表，可换行。", "Message in the multiplayer list. Line breaks are supported.", 0, 256);
        add("max-players", "20", "人数上限", "允许同时在线的玩家数。", "Maximum concurrent players.", 1, 1000);
        add("difficulty", "easy", "难度", "影响敌对生物和饥饿等机制。", "Affects hostile mobs and hunger.", 0, 0, {"peaceful", "easy", "normal", "hard"});
        add("gamemode", "survival", "默认游戏模式", "新玩家首次加入时使用的模式。", "Game mode for new players.", 0, 0, {"survival", "creative", "adventure", "spectator"});
        add("force-gamemode", "false", "强制默认模式", "玩家每次加入时重置为默认游戏模式。", "Reset game mode on every join.");
        add("spawn-protection", "16", "出生点保护", "非管理员不能修改的出生点半径（格）；0 关闭。需有管理员。", "Spawn protection radius in blocks. Requires an operator; 0 disables it.", 0, 1024);
        add("white-list", "false", "白名单", "限制非管理员加入，请先将玩家加入白名单。", "Restrict access. Add players to the whitelist first.");
        add("enforce-whitelist", "false", "强制执行白名单", "重载白名单时踢出不再符合条件的玩家。", "Kick excluded players on whitelist reload.");
        add("hide-online-players", "false", "隐藏玩家名单", "不在服务器列表的状态响应中显示在线玩家姓名。", "Hide player names in server list responses.");
        add("player-idle-timeout", "0", "空闲超时", "踢出空闲玩家前等待的分钟数；0 不限制。", "Minutes before kicking idle players. 0 disables the timeout.", 0, 1440);
        add("view-distance", "10", "视距", "发送给玩家的区块半径，降低可减少网络开销。", "Chunk radius sent to players. Lower to reduce traffic.", 3, 32);
        add("simulation-distance", "10", "模拟距离", "更新实体的区块半径，降低可减少运算量。", "Chunk radius for entity updates. Lower to reduce CPU load.", 3, 32);
        add("allow-flight", "false", "允许飞行", "关闭时可能踢出在生存模式下悬空的玩家；开启不会授予飞行能力。", "Avoid kicking flying players. Does not grant flight.");
        add("pvp", "true", "玩家对战", "允许玩家直接互相造成伤害。新版可能改用游戏规则。", "Allow player vs player damage. New versions may use a game rule instead.");
        add("hardcore", "false", "极限模式", "死亡后玩家只能旁观。建议仅在创建新世界前设置。", "Death restricts players to spectator mode. Set before creating a world.");
        add("allow-nether", "true", "下界通行", "允许玩家通过传送门进入下界。仅对支持该属性的版本生效。", "Allow travel through Nether portals on supported versions.");
        add("generate-structures", "true", "生成结构", "新建世界时生成村庄等结构，不会重建已有区块。", "Generate structures such as villages when creating a world. Existing chunks are unchanged.");
        add("spawn-monsters", "true", "怪物生成", "允许自然生成怪物，和平难度等规则仍会限制生成。", "Allow natural monster spawning, subject to difficulty and game rules.");
        add("spawn-animals", "true", "动物生成", "控制动物生成。部分新版本不再读取此项。", "Allow animal spawning. Ignored by some newer versions.");
        add("spawn-npcs", "true", "村民生成", "允许生成村民；旧版本关闭后可能移除现有村民，请先备份。", "Allow villagers. Older versions may remove existing villagers when off. Back up first.");
        add("enable-command-block", "false", "命令方块", "允许执行命令方块中的指令。只对可信世界开启。", "Execute commands in command blocks. Use only with trusted worlds.");
        add("enable-status", "true", "列表状态查询", "向多人游戏列表返回服务器状态。关闭后仍可直接连接。", "Reply to multiplayer server list pings. Direct connections remain possible.");
        add("entity-broadcast-range-percentage", "100", "实体可见距离比例", "按百分比调整实体发送距离。调低可节省带宽。", "Scale entity tracking range in percent. Lower values reduce traffic.", 10, 1000);
        add("network-compression-threshold", "256", "网络压缩阈值", "达到此字节数的数据包会压缩。-1 禁用压缩，0 压缩所有包。", "Minimum packet size in bytes for compression. -1 disables; 0 compresses all packets.", -1, 65535);
        add("max-tick-time", "60000", "单刻超时", "单个游戏刻耗时超过此毫秒数时，看门狗可能关闭服务端。", "The watchdog may shut down the server if a tick exceeds this many milliseconds.", 10000, 600000);
        add("sync-chunk-writes", "true", "同步区块写入", "同步写入区块以降低意外断电时的数据风险，可能增加磁盘等待。", "Use synchronous chunk writes for durability at a possible I/O cost.");
        return list;
    }();
    return fields;
}

struct Handle {
    HANDLE value;
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

std::string ReadConfig(const fs::path& path) {
    Handle file{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    BY_HANDLE_FILE_INFORMATION info{};
    if (file.value == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file.value, &info) ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT) ||
        info.nNumberOfLinks != 1 || info.nFileSizeHigh || info.nFileSizeLow > maxSize)
        throw AppError("SERVER_INVALID", "配置文件不可用、链接不安全或超过 1 MiB");
    std::string raw(info.nFileSizeLow, '\0');
    DWORD count = 0;
    if (!ReadFile(file.value, raw.data(), info.nFileSizeLow, &count, nullptr) || count != raw.size())
        throw AppError("IO_ERROR", "无法读取 server.properties");
    return raw;
}

[[noreturn]] void Conflict() {
    throw AppError("SERVER_PROPERTIES_CONFLICT", "配置已在外部修改，请重新载入后再编辑。");
}

void SaveConfig(const fs::path& path, const std::string& original, const std::string& next) {
    if (next.size() > maxSize) throw AppError("SERVER_INVALID", "配置超过 1 MiB");
    auto temp = path;
    temp += L".tmp-" + Wide(RandomHex(16));
    HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) throw AppError("IO_ERROR", "无法创建临时配置文件");
    try {
        {
            Handle output{h};
            DWORD count = 0;
            if (!WriteFile(h, next.data(), static_cast<DWORD>(next.size()), &count, nullptr) ||
                count != next.size() || !FlushFileBuffers(h)) throw AppError("IO_ERROR", "写入临时配置失败");
        }
        if (ReadConfig(path) != original) Conflict();
        // Same-volume replace only: never delete the destination on failure.
        if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw AppError("IO_ERROR", "无法替换配置文件，请检查占用和权限");
    } catch (...) { DeleteFileW(temp.c_str()); throw; }
}

std::string Decode(const std::string& raw) {
    auto s = Wide(raw);
    if (Utf8(s) != raw) { // legacy ISO-8859-1 properties
        s.clear();
        for (unsigned char c : raw) s += c;
    }
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != L'\\') { out += s[i]; continue; }
        if (++i == s.size()) break;
        switch (s[i]) {
        case L'n': out += L'\n'; break;
        case L'r': out += L'\r'; break;
        case L't': out += L'\t'; break;
        case L'f': out += L'\f'; break;
        case L'u': {
            unsigned n = 0;
            for (int j = 0; j < 4; ++j) {
                auto c = ++i < s.size() ? s[i] : 0;
                int digit = c >= '0' && c <= '9' ? c-'0' : c >= 'a' && c <= 'f' ? c-'a'+10 : c >= 'A' && c <= 'F' ? c-'A'+10 : -1;
                if (digit < 0) throw AppError("SERVER_INVALID", "配置中的 Unicode 转义不完整");
                n = n * 16 + digit;
            }
            out += static_cast<wchar_t>(n);
            break;
        }
        default: out += s[i];
        }
    }
    return Utf8(out);
}

std::string Encode(const std::string& value) {
    std::string out;
    for (auto c : Wide(value)) {
        if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c < 32 || c > 126) {
            out += "\\u";
            for (int shift : {12, 8, 4, 0}) out += "0123456789ABCDEF"[(c >> shift) & 15];
        } else {
            if (c == '\\' || (c == ' ' && out.empty())) out += '\\';
            out += static_cast<char>(c);
        }
    }
    return out;
}

// Traverse Java logical lines while retaining original byte ranges and endings.
// Only requested keys are decoded into values; secrets never enter the response.
struct Entry { size_t first, end; std::string value; };
using Entries = std::map<std::string, Entry>;
Entries Parse(const std::string& raw, const Json& known) {
    Entries entries;
    size_t pos = StartsWith(raw, "\xef\xbb\xbf") ? 3 : 0;
    while (pos < raw.size()) {
        size_t first = pos, end;
        std::string line;
        do {
            end = std::min(raw.find_first_of("\r\n", pos), raw.size());
            auto part = std::string_view(raw).substr(pos, end - pos);
            pos = end;
            if (pos < raw.size() && raw[pos] == '\r') ++pos;
            if (pos < raw.size() && raw[pos] == '\n') ++pos;
            part.remove_prefix(std::min(part.find_first_not_of(" \t\f"), part.size()));
            if (line.empty() && !part.empty() && (part.front() == '#' || part.front() == '!')) break;
            line += part;
            size_t n = part.size();
            while (n && part[n-1] == '\\') --n;
            if ((part.size() - n) % 2 == 0) break;
            line.pop_back();
        } while (pos < raw.size());
        if (line.empty()) continue;
        size_t i = 0;
        while (i < line.size() && std::string_view(" \t\f=:").find(line[i]) == std::string_view::npos) {
            if (line[i] == '\\' && i+1 < line.size()) ++i;
            ++i;
        }
        auto key = Decode(line.substr(0, i));
        if (!known.contains(key)) continue;
        auto spaces = [&] { while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\f')) ++i; };
        spaces();
        if (i < line.size() && (line[i] == '=' || line[i] == ':')) ++i;
        spaces();
        entries[key] = {first, end, Decode(line.substr(i))};
    }
    return entries;
}

bool Valid(const Json& field, const std::string& value) {
    if (field["type"] == "text") return Wide(value).size() <= field["max"].get<size_t>() &&
        Utf8(Wide(value)) == value && value.find('\0') == std::string::npos;
    if (field["type"] == "integer") {
        int n = 0;
        auto end = value.data() + value.size();
        auto result = std::from_chars(value.data(), end, n);
        return result.ec == std::errc{} && result.ptr == end && n >= field["min"].get<int>() && n <= field["max"].get<int>();
    }
    const auto& choices = field["choices"];
    return std::find(choices.begin(), choices.end(), value) != choices.end();
}
} // namespace

Json ServerProperties(const fs::path& dir, const Json& params) {
    auto attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        throw AppError("SERVER_INVALID", "服务端目录无效");
    const auto path = dir / L"server.properties";
    auto raw = ReadConfig(path);
    auto revision = Sha256(raw);
    Json required = {{"online-mode", "true"}, {"enable-query", "false"}, {"enable-rcon", "false"},
                     {"enable-jmx-monitoring", "false"}, {"management-server-enabled", "false"}};
    Json known = required;
    known["server-ip"] = known["server-port"] = "";
    Json values = Json::object();
    for (const auto& f : Fields()) {
        auto key = f["key"].get<std::string>();
        known[key] = values[key] = f["default"];
    }
    const auto entries = Parse(raw, known);
    for (const auto& [key, entry] : entries) if (values.contains(key)) values[key] = entry.value;
    if (params.contains("changes")) {
        if (revision.empty() || params.value("revision", "") != revision) Conflict();
        const auto& changes = params.at("changes");
        if (!changes.is_object()) throw AppError("INVALID_ARGUMENT", "配置更改必须是对象");
        for (const auto& [key, val] : changes.items()) {
            auto it = std::find_if(Fields().begin(), Fields().end(), [&](const auto& f) { return f["key"] == key; });
            if (it == Fields().end() || !val.is_string() || !Valid(*it, val.get<std::string>()))
                throw AppError("INVALID_ARGUMENT", "不可编辑的配置项或取值超出范围：" + key);
            required[key] = values[key] = val;
        }
        int port = params.at("port").get<int>();
        if (port < 1 || port > 65535) throw AppError("SERVER_INVALID", "服务端端口无效");
        required["server-port"] = std::to_string(port);
        required["server-ip"] = params.at("lan").get<bool>() ? "" : "127.0.0.1";
        const std::string nl = raw.find("\r\n") != std::string::npos ? "\r\n" : "\n";
        std::string next = raw, append;
        std::map<size_t, std::pair<size_t, std::string>, std::greater<>> edits;
        for (const auto& [key, val] : required.items()) {
            auto line = key + "=" + Encode(val.get<std::string>());
            auto it = entries.find(key);
            if (it == entries.end()) append += line + nl;
            else if (it->second.value != val.get<std::string>()) edits[it->second.first] = {it->second.end - it->second.first, line};
        }
        for (const auto& [start, edit] : edits) next.replace(start, edit.first, edit.second);
        if (!append.empty()) next += nl + nl + append; // terminate any dangling continuation
        if (next != raw) { SaveConfig(path, raw, next); revision = Sha256(next); }
    }
    return {{"revision", revision}, {"fields", Fields()}, {"values", values}};
}
} // namespace hbc

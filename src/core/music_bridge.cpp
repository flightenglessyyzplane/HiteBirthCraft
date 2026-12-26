#include "music_bridge.hpp"
#include "util.hpp"

#include <shellapi.h>

namespace hbc {
namespace {

bool HasMusicScheme(const wchar_t* scheme) {
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CLASSES_ROOT, scheme, L"URL Protocol", RRF_RT_REG_SZ,
                     nullptr, nullptr, &bytes) != ERROR_SUCCESS) return false;
    const auto command = std::wstring(scheme) + L"\\shell\\open\\command";
    bytes = 0;
    return RegGetValueW(HKEY_CLASSES_ROOT, command.c_str(), nullptr, RRF_RT_REG_SZ,
                        nullptr, nullptr, &bytes) == ERROR_SUCCESS && bytes > sizeof(wchar_t);
}

std::string Field(const Json& params, const char* key) {
    const auto it = params.find(key);
    return it != params.end() && it->is_string() ? it->get<std::string>() : "";
}

} // namespace

Json MusicBridge(const Json& params) {
    const auto action = Field(params, "action");
    if (action == "status") {
        return Json{{"ceru", HasMusicScheme(L"cerumusic")}, {"lx", HasMusicScheme(L"lxmusic")}};
    }
    const auto player = Field(params, "player");
    if (player != "ceru" && player != "lx") throw AppError("INVALID_PARAMS", "请选择澜音或洛雪音乐助手");
    const bool lx = player == "lx";

    // Only these documented transport actions are allowed. Never forward raw deep links,
    // executable paths, source scripts, plugin installation URLs or player credentials.
    // https://github.com/timeshiftsauce/CeruMusic/blob/main/docs/guide/used/scheme-url.md
    // https://lxmusic.toside.cn/desktop/scheme-url
    std::string uri;
    if (action == "prev") uri = lx ? "lxmusic://player/skipPrev" : "cerumusic://play/prev";
    else if (action == "toggle") uri = lx ? "lxmusic://player/togglePlay" : "cerumusic://play/toggle";
    else if (action == "next") uri = lx ? "lxmusic://player/skipNext" : "cerumusic://play/next";
    else if (action == "search" && lx) {
        const auto query = Trim(Field(params, "query"));
        if (query.empty() || query.size() > 512 || Wide(query).size() > 128 ||
            query.find_first_of("\r\n\0", 0, 3) != std::string::npos)
            throw AppError("INVALID_PARAMS", "请输入 1–128 个字符的搜索词");
        uri = "lxmusic://music/search?data=" + UrlEncode(Json{{"keywords", query}}.dump());
    } else throw AppError("INVALID_PARAMS", "该播放器不支持此操作");

    if (!HasMusicScheme(lx ? L"lxmusic" : L"cerumusic"))
        throw AppError("MUSIC_NOT_REGISTERED", "请先安装并启动一次播放器，完成系统协议注册");
    const auto target = Wide(uri);
    SHELLEXECUTEINFOW request{};
    request.cbSize = sizeof(request);
    request.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    request.lpVerb = L"open";
    request.lpFile = target.c_str();
    request.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&request)) throw AppError("MUSIC_OPEN_FAILED", "系统无法调起播放器，请检查其协议关联");
    return Json{{"dispatched", true}, {"player", player}, {"action", action}};
}

} // namespace hbc

#include "summary_translate.hpp"

#include "http.hpp"
#include "util.hpp"

#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>

namespace hbc {
namespace {

constexpr size_t MaxSummaryBytes = 2000;
constexpr size_t MaxResponseBytes = 128 * 1024;

std::string Field(const Json& object, const char* key) {
    auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : "";
}

bool Supported(const std::string& language) {
    return language == "zh-CN" || language == "zh-TW" || language == "ja-JP" || language == "en-US";
}

// MyMemory requires a source language. Recognize the launcher's four locales
// locally; most Modrinth and CurseForge descriptions are English.
std::string DetectSource(const std::wstring& text) {
    bool han = false;
    for (wchar_t c : text) {
        if ((c >= 0x3040 && c <= 0x30ff) || (c >= 0xff66 && c <= 0xff9f)) return "ja-JP";
        if (c >= 0x3400 && c <= 0x9fff) han = true;
    }
    return han ? "zh-CN" : "en-US";
}

std::string ChineseVariant(const std::string& text, const std::string& target) {
    const auto input = Wide(text);
    const DWORD flags = target == "zh-TW" ? LCMAP_TRADITIONAL_CHINESE : LCMAP_SIMPLIFIED_CHINESE;
    const int length = static_cast<int>(input.size());
    const int count = LCMapStringEx(L"zh-CN", flags, input.data(), length, nullptr, 0, nullptr, nullptr, 0);
    std::wstring output(count, L'\0');
    if (!count || !LCMapStringEx(L"zh-CN", flags, input.data(), length, output.data(), count, nullptr, nullptr, 0))
        throw AppError("TRANSLATE_FAILED", "简繁转换失败，请查看原文");
    return Utf8(output);
}

// MCIM maintains Chinese translations indexed by project ID. Reject stale
// entries rather than presenting a translation of an older description.
std::string LookupMcim(const std::string& platform, const std::string& id, const std::string& text) {
    auto response = HttpGet("https://mod.mcimirror.top/translate/" + platform + "/" + id,
                            {{"Accept", "application/json"}}, 4500, MaxResponseBytes);
    if (!response.ok()) return {};
    auto data = Json::parse(response.body, nullptr, false);
    if (!data.is_object() || Trim(Field(data, "original")) != text) return {};
    if (platform == "modrinth" && Field(data, "project_id") != id) return {};
    if (platform == "curseforge" && (!data.contains("modid") || data.at("modid").dump() != id)) return {};
    auto result = Trim(Field(data, "translated"));
    if (result == text || result.size() > 8192 || result.find('\0') != std::string::npos) return {};
    return result;
}

[[noreturn]] void QuotaExceeded() {
    throw AppError("TRANSLATE_LIMIT", "MyMemory 翻译额度已用完或请求过于频繁，请稍后再试");
}

std::string TranslatePart(const std::string& part, const std::string& pair, int timeout) {
    const auto response = HttpGet("https://api.mymemory.translated.net/get?q=" + UrlEncode(part) + "&langpair=" + pair,
                                  {{"Accept", "application/json"}}, timeout, MaxResponseBytes);
    if (response.status == 429) QuotaExceeded();
    if (!response.transportOk()) throw AppError("TRANSLATE_NETWORK", "连接 MyMemory 超时或网络异常，请稍后再试");
    if (!response.ok()) throw AppError("TRANSLATE_FAILED", "MyMemory 暂不可用（HTTP " + std::to_string(response.status) + "）");
    const auto data = Json::parse(response.body, nullptr, false);
    if (!data.is_object()) throw AppError("TRANSLATE_FAILED", "MyMemory 返回了无效数据");
    const auto status = data.find("responseStatus");
    const auto result = data.find("responseData");
    const auto translated = result == data.end() ? std::string{} : Trim(Field(*result, "translatedText"));
    if ((status != data.end() && (*status == 429 || *status == "429")) ||
        (data.contains("quotaFinished") && data.at("quotaFinished") == true) ||
        StartsWith(ToUpper(translated), "MYMEMORY WARNING") || StartsWith(ToUpper(Field(data, "responseDetails")), "MYMEMORY WARNING"))
        QuotaExceeded();
    if (status == data.end() || (*status != 200 && *status != "200") || translated.empty() ||
        translated.size() > 8192 || translated.find('\0') != std::string::npos)
        throw AppError("TRANSLATE_FAILED", "MyMemory 未返回有效译文，请稍后再试");
    return translated;
}

std::string TranslateMyMemory(std::string_view text, const std::string& source, const std::string& target) {
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + seconds(15);
    const auto pair = source + "%7C" + target;
    std::string output;
    while (!text.empty()) {
        // The official GET API limits each UTF-8 segment to 500 bytes.
        size_t end = std::min<size_t>(500, text.size());
        if (end < text.size()) {
            const auto space = text.find_last_of(" \n\t\r", end);
            if (space != text.npos && space >= 250) end = space;
            else while ((static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) --end;
        }
        const auto remaining = duration_cast<milliseconds>(deadline - steady_clock::now()).count();
        if (remaining <= 0) throw AppError("TRANSLATE_NETWORK", "MyMemory 翻译超时，请稍后再试");
        output += TranslatePart(std::string(text.substr(0, end)), pair, std::min(8000, static_cast<int>(remaining)));
        text.remove_prefix(end);
        while (!text.empty() && std::string_view(" \n\t\r").find(text.front()) != text.npos) {
            output += text.front();
            text.remove_prefix(1);
        }
    }
    return output;
}

} // namespace

Json TranslateSummary(const Json& params) {
    if (!params.is_object()) throw AppError("INVALID_PARAMS", "无效的翻译参数");
    for (const auto& [key, value] : params.items()) {
        if (!value.is_string() || (key != "text" && key != "target" && key != "source" && key != "projectId" && key != "platform"))
            throw AppError("INVALID_PARAMS", "无效的翻译参数");
    }
    if (!params.contains("text") || params.at("text").get_ref<const std::string&>().size() > MaxSummaryBytes)
        throw AppError("INVALID_PARAMS", "仅支持不超过 2000 字节的资源简介");
    const auto text = Trim(Field(params, "text"));
    const auto wide = Wide(text);
    if (text.empty() || text.find('\0') != text.npos || Utf8(wide) != text || text.find("://") != text.npos ||
        StartsWith(ToLower(text), "www.") || StartsWith(text, "//"))
        throw AppError("INVALID_PARAMS", "请提供非空的资源简介，不支持网址");
    const auto target = Field(params, "target");
    auto source = params.value("source", "auto");
    if (source == "auto") source = DetectSource(wide);
    if (!Supported(target) || !Supported(source)) throw AppError("INVALID_PARAMS", "不支持此翻译语言");
    const auto platform = Field(params, "platform");
    const auto id = Field(params, "projectId");
    if (params.contains("platform") || params.contains("projectId")) {
        const auto allowed = platform == "modrinth" ? "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" : "0123456789";
        if ((platform != "modrinth" && platform != "curseforge") || id.empty() || id.size() > 20 || id.find_first_not_of(allowed) != id.npos)
            throw AppError("INVALID_PARAMS", "无效的资源平台或项目 ID");
    }

    const bool chinese = StartsWith(target, "zh-");
    if (chinese && StartsWith(source, "zh-")) return {{"provider", "Local"}, {"text", ChineseVariant(text, target)}};
    if (source == target) return {{"provider", "Local"}, {"text", text}};

    static std::mutex mutex;
    static std::map<std::string, Json> cache;
    const auto key = platform + ":" + id + ":" + source + ":" + target + ":" + text;
    {
        std::lock_guard guard(mutex);
        if (auto it = cache.find(key); it != cache.end()) return it->second;
    }
    std::string translated;
    if (chinese && !id.empty()) translated = LookupMcim(platform, id, text);
    const bool mcim = !translated.empty();
    if (!mcim) translated = TranslateMyMemory(text, source, target);
    if (chinese) translated = ChineseVariant(translated, target);
    if (translated == text) throw AppError("TRANSLATE_FAILED", "未获得有效译文，请查看原文");
    Json result{{"provider", mcim ? "MCIM" : "MyMemory"}, {"text", translated}};
    {
        std::lock_guard guard(mutex);
        if (cache.size() >= 128) cache.erase(cache.begin());
        cache.insert_or_assign(key, result);
    }
    return result;
}

} // namespace hbc

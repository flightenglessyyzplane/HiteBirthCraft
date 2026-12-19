#pragma once

#include "errors.hpp"
#include "store.hpp"
#include "tasks.hpp"
#include "util.hpp"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace hbc {

bool VersionSatisfies(const std::string& version, const std::string& range);

class Mods {
public:
    Mods(std::shared_ptr<Store> store, EventEmitter emitter = {});

    void SetEmitter(EventEmitter emitter);
    Json List(const std::string& instanceId);
    Json Bulk(const std::string& instanceId, const std::string& action, const std::vector<std::string>& filenames);
    Json Reorder(const std::string& instanceId, const std::vector<std::string>& filenames, bool apply);
    Json Relations(const std::string& instanceId);
    Json CheckUpdates(const std::string& instanceId);
    void ApplyUpdatesTask(TaskContext& ctx, const std::string& instanceId, const std::vector<std::string>& filenames);

    // Imports a local jar into an instance's mods directory and returns its canonical file name.
    std::string ImportJarFile(const std::string& instanceId, const fs::path& source, bool overwrite = true);

    // Exposed for tests and for pack/diagnostics helpers.
    Json ReadJarMetadata(const fs::path& jarPath);
    static bool IsDisabledName(const std::string& name);
    static std::string CanonicalName(const std::string& name);
    static std::string StripOrderPrefix(const std::string& name);
    static std::string FormatJarName(const std::string& fileName, Json& meta);

private:
    std::shared_ptr<Store> store_;
    EventEmitter emitter_;
    std::mutex emitMutex_;
    std::mutex cacheMutex_;
    std::unordered_map<std::string, Json> cache_;

    void Emit(const std::string& event, const Json& data);
    Json ParseJarBytes(const std::vector<uint8_t>& bytes, const std::string& displayName, int depth = 0);
    std::vector<Json> ParseFabricJson(const Json& doc, const std::string& loader, const std::string& iconData);
    std::vector<Json> ParseQuiltJson(const Json& doc, const std::string& iconData);
    std::vector<Json> ParseForgeToml(const std::string& toml, const std::string& loader, const std::string& iconData);
    std::vector<Json> ParseMcmodInfo(const Json& doc);
    void ParseDependencies(const Json& deps, const std::string& fromId, const std::string& kind, Json& edges);
    Json EnrichMod(const std::string& instanceId, const Json& raw, const Json& inst, bool enabled,
                   const std::string& actualName, const std::string& canonical, int order);
    std::string IconDataUrl(const std::vector<uint8_t>& bytes, const std::string& name);
};

} // namespace hbc

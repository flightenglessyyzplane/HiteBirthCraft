#pragma once

#include "errors.hpp"
#include "mods.hpp"
#include "store.hpp"
#include "tasks.hpp"
#include "util.hpp"
#include "versions.hpp"

#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace hbc {

class Resources {
public:
    Resources(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, std::shared_ptr<Mods> mods,
              EventEmitter emitter = {});

    void SetEmitter(EventEmitter emitter);
    Json Search(const Json& params);
    Json Details(const Json& params);
    Json Plan(const Json& params);
    Json ResolveFile(const std::string& source, const std::string& projectId, const std::string& versionId,
                     const std::string& projectTypeHint, const std::string& instanceId);
    Json ResolveUrl(const std::string& url);
    Json ToggleFavorite(const std::string& key);
    void InstallTask(TaskContext& ctx, const std::string& instanceId, const Json& items);

    std::string ExpandQuery(const std::string& query) const;
    static std::string CfMirrorDownloadUrl(const std::string& url);

private:
    std::shared_ptr<Store> store_;
    std::shared_ptr<Versions> versions_;
    std::shared_ptr<Mods> mods_;
    EventEmitter emitter_;
    std::mutex emitMutex_;

    void Emit(const std::string& event, const Json& data);
    std::map<std::string, std::string> CurseForgeHeaders() const;
    Json CurseForgeRequest(const std::string& path, const std::string& queryString = "") const;
    Json ModrinthRequest(const std::string& path, const std::string& queryString = "") const;
    Json NormalizeModrinthHit(const Json& hit) const;
    Json NormalizeModrinthProject(const Json& project) const;
    Json NormalizeModrinthVersion(const Json& version) const;
    Json NormalizeCurseForgeResource(const Json& mod, const std::string& projectTypeHint) const;
    Json NormalizeCurseForgeVersion(const Json& file, const std::string& projectId) const;
    Json FetchBundle(const std::string& source, const std::string& projectId, const std::string& projectTypeHint,
                     const Json& instance) const;
    Json FetchModrinthVersion(const std::string& versionId) const;
    std::vector<std::string> CompatibleVersionIds(const Json& versions, const Json& project, const Json& instance,
                                                  const std::string& projectType) const;
    std::vector<std::string> CompatibilityReasons(const Json& version, const Json& project, const Json& instance,
                                                  const std::string& projectType) const;
    std::string SelectRelativePath(const std::string& projectType, const std::string& fileName) const;
    Json MakePlanItem(const Json& project, const Json& version, const std::string& projectType, bool required,
                      const std::string& reason, bool selected) const;
    static std::string NormalizeLoader(const std::string& loader);
    static std::string NormalizeProjectType(const std::string& type);
    static int LoaderFacetId(const std::string& loader);
    static int ClassIdForType(const std::string& projectType);
    static std::string ProjectTypeForClassId(int classId);
};

} // namespace hbc

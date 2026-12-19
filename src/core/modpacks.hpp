#pragma once

#include "errors.hpp"
#include "mods.hpp"
#include "resources.hpp"
#include "store.hpp"
#include "tasks.hpp"
#include "util.hpp"
#include "versions.hpp"

#include <memory>
#include <string>
#include <vector>

namespace hbc {

class Modpacks {
public:
    Modpacks(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, std::shared_ptr<Mods> mods,
             std::shared_ptr<Resources> resources, EventEmitter emitter = {});

    void SetEmitter(EventEmitter emitter);
    std::string DetectFormat(const fs::path& archive) const;
    void ImportTask(TaskContext& ctx, const fs::path& archive, const std::string& originalName,
                    const std::string& instanceIdHint);
    Json Export(const std::string& instanceId, const std::string& format, const std::string& path);

    static std::string LoaderKeyForMrpack(const std::string& loaderType);
    static std::string LoaderUidForMultiMc(const std::string& loaderType);

private:
    std::shared_ptr<Store> store_;
    std::shared_ptr<Versions> versions_;
    std::shared_ptr<Mods> mods_;
    std::shared_ptr<Resources> resources_;
    EventEmitter emitter_;
    std::mutex emitMutex_;

    void Emit(const std::string& event, const Json& data);
    std::string UniqueName(const std::string& base);
    std::vector<std::string> PayloadFiles(const fs::path& gameDir, bool excludeMods) const;
    static int ExtractPrefixFromZip(class ZipReader& reader, const std::string& prefix, const fs::path& destDir);
    fs::path WriteTempJar(const std::string& name, const std::vector<uint8_t>& bytes);
    void ImportMrpack(TaskContext& ctx, class ZipReader& reader, const std::string& originalName);
    void ImportCurseForge(TaskContext& ctx, class ZipReader& reader, const std::string& originalName);
    void ImportMultiMc(TaskContext& ctx, class ZipReader& reader, const std::string& originalName);
    void ImportGeneric(TaskContext& ctx, class ZipReader& reader, const std::string& originalName,
                       const std::string& instanceIdHint);
};

} // namespace hbc

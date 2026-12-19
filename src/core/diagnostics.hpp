#pragma once

#include "errors.hpp"
#include "mods.hpp"
#include "store.hpp"
#include "versions.hpp"

#include <memory>
#include <string>
#include <vector>

namespace hbc {

class Diagnostics {
public:
    Diagnostics(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, std::shared_ptr<Mods> mods);

    Json Analyze(const std::string& instanceId);
    Json History(const std::string& instanceId);
    Json Health(const std::string& instanceId);
    Json Logs(const std::string& instanceId, const std::string& file, int lines);
    Json ExportReport(const std::string& instanceId, const std::string& path);
    Json AnalyzeSingleInstance(const std::string& instanceId);

    static std::vector<Json> AnalyzeText(const std::string& text, const std::string& instanceId,
                                         const std::string& instanceName, const std::string& sourceFile,
                                         bool crashFile, int exitCode, const std::vector<Json>& mods);

private:
    std::shared_ptr<Store> store_;
    std::shared_ptr<Versions> versions_;
    std::shared_ptr<Mods> mods_;

    std::vector<std::string> CollectRelatedMods(const std::string& text, const std::vector<Json>& mods) const;
    std::vector<std::string> ExtractEvidence(const std::string& text, const std::vector<std::string>& patterns, int maxLines) const;
    Json MakeReport(const std::string& instanceId, const std::string& instanceName, const std::string& sourceFile,
                    const std::string& severity, const std::string& category, const std::string& title,
                    const std::string& summary, const std::vector<std::string>& evidence,
                    const std::vector<std::string>& solutions, const std::vector<std::string>& relatedMods,
                    int exitCode = 0) const;
    void AddReportsToHistory(const Json& reports);
};

} // namespace hbc

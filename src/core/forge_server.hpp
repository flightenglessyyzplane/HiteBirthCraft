#pragma once

#include "util.hpp"

namespace hbc {

class TaskContext;

// The caller supplies a fresh server directory and a matched, absolute java.exe.
// Keep the full Maven version (e.g. 1.20.1-47.4.32 or 21.1.268) as the build.
std::string InstallForgeServer(const std::string& engine, const std::string& version,
                               const fs::path& dir, const std::string& java, TaskContext& ctx);
fs::path ForgeServerArgs(const fs::path& dir, const std::string& engine, const std::string& build);

} // namespace hbc

#pragma once

#include "tasks.hpp"

namespace hbc {

struct ServerEngineFile {
    std::string sha1, build;
};

// Install the selected engine for exactly this Minecraft version. The destination
// is the final runnable JAR, not the server directory.
ServerEngineFile InstallServerEngine(const std::string& engine, const std::string& version,
                                     const fs::path& destination, TaskContext& ctx);

} // namespace hbc

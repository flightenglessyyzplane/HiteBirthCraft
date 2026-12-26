#pragma once

#include "errors.hpp"
#include "util.hpp"

namespace hbc {
class TaskContext;

Json ImportWorldZip(const fs::path& archive, const fs::path& gameDir,
                    const std::string& name, TaskContext* ctx = nullptr);
} // namespace hbc

#pragma once

#include "errors.hpp"
#include "util.hpp"

namespace hbc {
// Caller holds the stopped server lock, validates dir and supplies trusted port/lan.
// Read with {id}; save with {id, revision, changes: {key: string}}.
Json ServerProperties(const fs::path& dir, const Json& params);
} // namespace hbc

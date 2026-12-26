#pragma once

#include "errors.hpp"

namespace hbc {

// Only call in response to a user's request to translate a public project summary.
Json TranslateSummary(const Json& params);

} // namespace hbc

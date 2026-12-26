#pragma once

#include "errors.hpp"

namespace hbc {

// music.bridge: {action:"status"} or {player:"ceru"|"lx", action:"prev"|"toggle"|"next"|"search", query?}.
// Search is LX-only. Success means the OS accepted the handoff, not that audio is playing.
Json MusicBridge(const Json& params);

} // namespace hbc

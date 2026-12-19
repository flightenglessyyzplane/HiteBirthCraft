#pragma once

#include "java.hpp"
#include "tasks.hpp"
#include "util.hpp"

#include <string>
#include <vector>

namespace hbc {

std::string NormalizeJavaImageType(const std::string& imageType);

// Fetches the latest Eclipse Temurin JRE/JDK assets from the official Adoptium API.
// Returns { imageType, items: [{ major, imageType, version, versionLabel, filename,
// officialUrl, mirrorUrl, checksum, size, ... }] }. Per-major failures are returned
// as { available:false, error } instead of failing the whole catalog.
Json FetchJavaCatalog(const std::vector<int>& majors, const std::string& imageType = "jre");

// Task worker: downloads the selected Temurin asset (SHA-256 verified), extracts it
// under <dataDir>/java/temurin-<major>-<imageType> and returns the probed JavaInfo.
Json InstallJavaRuntime(int major, const std::string& imageType, const fs::path& dataDir, TaskContext& ctx);

} // namespace hbc

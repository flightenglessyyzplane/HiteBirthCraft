#pragma once

#include "errors.hpp"
#include "util.hpp"

#include <optional>
#include <functional>
#include <string>
#include <vector>

namespace hbc {

struct JavaInfo {
    std::string path;      // Path to java.exe (the window-mode switch is applied at launch).
    std::string version;
    int major = 0;
    std::string vendor;
    std::string arch;
    std::string source;
    bool isDefault = false;
};

class JavaDetector {
public:
    static std::optional<JavaInfo> Probe(const fs::path& executable);
    static std::vector<JavaInfo> Detect(const std::vector<std::string>& extraHints = {});
    static int MajorFromVersionString(const std::string& version);
    static bool IsValidJavaExe(const fs::path& path);

    // Resolve which java to use for an instance. Throws AppError with friendly codes.
    static fs::path ResolveExecutable(const fs::path& configuredOrEmpty, bool preferJavaw, const std::string& dataDir,
                                      JavaInfo* resolvedInfo = nullptr);
    static std::string WindowModeExecutable(const std::string& javaExePath, bool javaw);
};

struct CapturedProcess {
    bool started = false;
    bool timedOut = false;
    bool cancelled = false;
    DWORD exitCode = 0;
    std::string output;
    std::string error;
};

CapturedProcess RunAndCapture(const std::wstring& applicationName, const std::wstring& commandLine,
                              const fs::path& cwd, int timeoutMs, const std::function<bool()>& isCancelled = {});

} // namespace hbc

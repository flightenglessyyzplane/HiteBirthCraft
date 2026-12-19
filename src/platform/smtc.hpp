#pragma once

#include "core/errors.hpp"
#include "core/util.hpp"

#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace hbc {

class Smtc {
public:
    using ButtonCallback = std::function<void(const std::string&)>;
    using StateCallback = std::function<void(bool ok, bool enabled)>;

    Smtc();
    ~Smtc();

    bool Initialize(HWND hwnd, ButtonCallback onButton, StateCallback onState);
    void Update(const std::string& title, const std::string& artist, const std::string& album,
                const std::string& status, double durationSec, double positionSec);
    void Clear();
    void Shutdown();
    bool Available() const;
    std::string LastError() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbc

#pragma once

#include <stdexcept>
#include <string>
#include "nlohmann/json.hpp"

namespace hbc {

using Json = nlohmann::json;

class AppError : public std::runtime_error {
public:
    std::string code;
    Json details;

    AppError(std::string code_, std::string message, Json details_ = Json::object())
        : std::runtime_error(message), code(std::move(code_)), details(std::move(details_)) {}
};

inline std::string ErrorCode(const std::exception& e) {
    if (auto* app = dynamic_cast<const AppError*>(&e)) return app->code;
    return "INTERNAL_ERROR";
}

} // namespace hbc

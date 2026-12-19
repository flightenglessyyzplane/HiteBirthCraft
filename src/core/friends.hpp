#pragma once

#include "errors.hpp"
#include "store.hpp"
#include "util.hpp"

#include <memory>
#include <string>
#include <vector>

namespace hbc {

class Friends {
public:
    explicit Friends(std::shared_ptr<Store> store);

    Json Scan(int timeoutMs);
    Json CreateRoom(int port, const std::string& hostOverride);
    Json JoinRoom(const std::string& code, const std::string& instanceId);
    Json Add(const std::string& name, const std::string& address, const std::string& note);
    Json Remove(const std::string& id);
    Json Ping(const std::string& address);

    std::vector<std::pair<std::string, std::string>> LocalInterfaces() const;
    static std::pair<std::string, int> ParseAddress(const std::string& address, int defaultPort = 25565);
    static std::string EncodeRoomCode(const std::string& host, int port);
    static std::pair<std::string, int> DecodeRoomCode(const std::string& code);

private:
    std::shared_ptr<Store> store_;
};

} // namespace hbc

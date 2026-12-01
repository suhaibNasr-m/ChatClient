#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <string>

#include <QCoreApplication>

#include "protocol/Protocol.hpp"

namespace {

bool ParsePositiveU32(const char* envValue, std::uint32_t defaultValue, std::uint32_t& out) {
    if (envValue == nullptr || *envValue == '\0') {
        out = defaultValue;
        return true;
    }
    std::string s(envValue);
    for (char c : s) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    try {
        std::size_t idx = 0;
        unsigned long long parsed = std::stoull(s, &idx, 10);
        if (idx != s.size() || parsed == 0ull || parsed > static_cast<unsigned long long>(std::numeric_limits<std::uint32_t>::max())) {
            return false;
        }
        out = static_cast<std::uint32_t>(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool ParseReconnectAttempts(const char* envValue, int& out) {
    std::uint32_t parsed = 3u;
    if (!ParsePositiveU32(envValue, 3u, parsed)) {
        return false;
    }
    if (parsed < 1u || parsed > 3u) {
        return false;
    }
    out = static_cast<int>(parsed);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGPIPE, SIG_IGN);

    std::uint32_t maxFrameBytes = chatprotocol::kDefaultMaxFrameBytes;
    const char* maxFrameEnv = std::getenv("CHAT_MAX_FRAME_BYTES");
    if (!ParsePositiveU32(maxFrameEnv, chatprotocol::kDefaultMaxFrameBytes, maxFrameBytes)) {
        std::cerr << "Invalid CHAT_MAX_FRAME_BYTES value. Expected positive decimal integer in 1..4294967295." << std::endl;
        return 1;
    }

    int reconnectAttempts = 3;
    const char* reconnectEnv = std::getenv("CHAT_RECONNECT_MAX_ATTEMPTS");
    if (!ParseReconnectAttempts(reconnectEnv, reconnectAttempts)) {
        std::cerr << "Invalid CHAT_RECONNECT_MAX_ATTEMPTS value. Expected integer in 1..3." << std::endl;
        return 1;
    }

    QCoreApplication app(argc, argv);
    std::cout << "ChatClient startup initialized. Effective max frame payload bytes: " << maxFrameBytes
              << "; reconnect max attempts: " << reconnectAttempts << std::endl;
    std::cout << "Phase 2 foundation stub: networking/GUI not implemented yet." << std::endl;
    return 0;
}
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace chatprotocol {

constexpr std::uint32_t kDefaultMaxFrameBytes = 16u * 1024u * 1024u;  // 16 MiB, excludes 4-byte header

enum class FrameStatus {
    kOk,
    kLengthZero,
    kLengthTooLarge,
    kTruncated,
    kClosed,
    kSocketError,
    kProtocolError,
};

struct ReadResult {
    FrameStatus status{FrameStatus::kClosed};
    std::vector<char> payload;
    int socketError{0};
};

struct WriteResult {
    FrameStatus status{FrameStatus::kOk};
    int socketError{0};
};

struct JsonParseResult {
    bool ok{false};
    nlohmann::json object;
    std::string error;
};

// Validates the username according to FR-004/FR-027 server rules:
// - trim leading/trailing ASCII whitespace (space, tab, LF, CR, FF, VT)
// - non-empty after trim
// - no byte in 0x00-0x1F or 0x7F
// - <= 128 UTF-8 bytes after trim
bool ValidateUsernameServer(std::string_view raw, std::string& outTrimmed, std::string& outError);

// JSON helpers. Payload must be a UTF-8 JSON object.
JsonParseResult ParseJsonObject(const std::vector<char>& payload);
JsonParseResult ParseJsonObject(const std::string& payload);
std::string SerializeJson(const nlohmann::json& object);
std::optional<std::string> GetStringField(const nlohmann::json& object, const char* key);

// Frame I/O helpers. These operate on a blocking POSIX socket fd.
// msg_nosignal behavior is handled via MSG_NOSIGNAL where supported.
ReadResult ReadFrame(int fd, std::uint32_t maxFrameBytes);
WriteResult WriteFrame(int fd, const std::vector<char>& payload, std::uint32_t maxFrameBytes);
WriteResult WriteFrame(int fd, const std::string& payload, std::uint32_t maxFrameBytes);
WriteResult WriteJsonFrame(int fd, const nlohmann::json& object, std::uint32_t maxFrameBytes);

}  // namespace chatprotocol
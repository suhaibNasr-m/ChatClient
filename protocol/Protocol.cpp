#include "protocol/Protocol.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace chatprotocol {

namespace {

bool IsAsciiTrimChar(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string_view TrimAsciiWhitespace(std::string_view s) {
    std::size_t start = 0;
    while (start < s.size() && IsAsciiTrimChar(s[start])) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && IsAsciiTrimChar(s[end - 1])) {
        --end;
    }
    return s.substr(start, end - start);
}

bool ContainsControlCharacter(std::string_view s) {
    for (unsigned char c : s) {
        if (c <= 0x1Fu || c == 0x7Fu) {
            return true;
        }
    }
    return false;
}

ReadResult ReadExact(int fd, char* buffer, std::size_t total) {
    std::size_t offset = 0;
    while (offset < total) {
        const ssize_t n = ::recv(fd, buffer + offset, total - offset, 0);
        if (n > 0) {
            offset += static_cast<std::size_t>(n);
            continue;
        }
        if (n == 0) {
            if (offset == 0) {
                return {FrameStatus::kClosed, {}, 0};
            }
            return {FrameStatus::kTruncated, {}, 0};
        }
        if (errno == EINTR) {
            continue;
        }
        return {FrameStatus::kSocketError, {}, errno};
    }
    return {FrameStatus::kOk, {}, 0};
}

WriteResult WriteExact(int fd, const char* buffer, std::size_t total) {
    std::size_t offset = 0;
    while (offset < total) {
#ifdef MSG_NOSIGNAL
        const ssize_t n = ::send(fd, buffer + offset, total - offset, MSG_NOSIGNAL);
#else
        const ssize_t n = ::send(fd, buffer + offset, total - offset, 0);
#endif
        if (n > 0) {
            offset += static_cast<std::size_t>(n);
            continue;
        }
        if (n == 0) {
            return {FrameStatus::kClosed, errno};
        }
        if (errno == EINTR) {
            continue;
        }
        return {FrameStatus::kSocketError, errno};
    }
    return {FrameStatus::kOk, 0};
}

}  // namespace

bool ValidateUsernameServer(std::string_view raw, std::string& outTrimmed, std::string& outError) {
    const std::string_view trimmed = TrimAsciiWhitespace(raw);
    if (trimmed.empty()) {
        outError = "empty";
        return false;
    }
    if (ContainsControlCharacter(trimmed)) {
        outError = "control-character";
        return false;
    }
    if (trimmed.size() > 128u) {
        outError = "too-long";
        return false;
    }
    outTrimmed.assign(trimmed.begin(), trimmed.end());
    outError.clear();
    return true;
}

ReadResult ReadFrame(int fd, std::uint32_t maxFrameBytes) {
    std::uint32_t networkLength = 0;
    const ReadResult header = ReadExact(fd, reinterpret_cast<char*>(&networkLength), sizeof(networkLength));
    if (header.status != FrameStatus::kOk) {
        return header;
    }

    const std::uint32_t length = ntohl(networkLength);
    if (length == 0u) {
        return {FrameStatus::kLengthZero, {}, 0};
    }
    if (length > maxFrameBytes) {
        return {FrameStatus::kLengthTooLarge, {}, 0};
    }

    std::vector<char> payload(static_cast<std::size_t>(length));
    const ReadResult body = ReadExact(fd, payload.data(), payload.size());
    if (body.status != FrameStatus::kOk) {
        return body;
    }
    return {FrameStatus::kOk, std::move(payload), 0};
}

WriteResult WriteFrame(int fd, const std::vector<char>& payload, std::uint32_t maxFrameBytes) {
    return WriteFrame(fd, std::string(payload.begin(), payload.end()), maxFrameBytes);
}

WriteResult WriteFrame(int fd, const std::string& payload, std::uint32_t maxFrameBytes) {
    if (payload.empty()) {
        return {FrameStatus::kLengthZero, 0};
    }
    if (payload.size() > maxFrameBytes) {
        return {FrameStatus::kLengthTooLarge, 0};
    }
    if (payload.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        return {FrameStatus::kLengthTooLarge, 0};
    }

    const std::uint32_t networkLength = htonl(static_cast<std::uint32_t>(payload.size()));
    const WriteResult headerResult = WriteExact(fd, reinterpret_cast<const char*>(&networkLength), sizeof(networkLength));
    if (headerResult.status != FrameStatus::kOk) {
        return headerResult;
    }
    return WriteExact(fd, payload.data(), payload.size());
}

JsonParseResult ParseJsonObject(const std::vector<char>& payload) {
    return ParseJsonObject(std::string(payload.begin(), payload.end()));
}

JsonParseResult ParseJsonObject(const std::string& payload) {
    nlohmann::json parsed = nlohmann::json::parse(payload, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return {false, {}, "invalid-json-object"};
    }
    return {true, std::move(parsed), {}};
}

std::string SerializeJson(const nlohmann::json& object) {
    return object.dump();
}

std::optional<std::string> GetStringField(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || !object[key].is_string()) {
        return std::nullopt;
    }
    return object[key].get<std::string>();
}

WriteResult WriteJsonFrame(int fd, const nlohmann::json& object, std::uint32_t maxFrameBytes) {
    if (!object.is_object()) {
        return {FrameStatus::kProtocolError, 0};
    }
    return WriteFrame(fd, SerializeJson(object), maxFrameBytes);
}

}  // namespace chatprotocol
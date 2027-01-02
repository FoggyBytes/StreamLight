#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace SteamVdf {

constexpr size_t kMaxVdfBytes = 16 * 1024 * 1024;
constexpr int kMaxVdfDepth = 16;

struct Shortcut {
    bool hasAppId = false;
    uint32_t appId = 0;
    std::string exe;
};

inline bool equalsIgnoreCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + ('a' - 'A'));
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

inline bool readCString(const char* data, size_t size, size_t& pos, std::string_view& out)
{
    if (pos >= size) {
        return false;
    }
    const void* nul = std::memchr(data + pos, '\0', size - pos);
    if (nul == nullptr) {
        return false;
    }
    const size_t end = static_cast<size_t>(static_cast<const char*>(nul) - data);
    out = std::string_view(data + pos, end - pos);
    pos = end + 1;
    return true;
}

inline uint32_t readU32LE(const char* p)
{
    const auto* b = reinterpret_cast<const unsigned char*>(p);
    return static_cast<uint32_t>(b[0])
            | (static_cast<uint32_t>(b[1]) << 8)
            | (static_cast<uint32_t>(b[2]) << 16)
            | (static_cast<uint32_t>(b[3]) << 24);
}

inline bool readMap(const char* data, size_t size, size_t& pos, int depth,
                    Shortcut* current, std::vector<Shortcut>& out)
{
    if (depth > kMaxVdfDepth) {
        return false;
    }
    while (pos < size) {
        const uint8_t type = static_cast<uint8_t>(data[pos++]);
        if (type == 0x08) {
            return true;
        }

        std::string_view key;
        if (!readCString(data, size, pos, key)) {
            return false;
        }

        switch (type) {
        case 0x00:
            if (depth == 1) {
                Shortcut s;
                if (!readMap(data, size, pos, depth + 1, &s, out)) {
                    return false;
                }
                out.push_back(std::move(s));
            }
            else if (!readMap(data, size, pos, depth + 1, nullptr, out)) {
                return false;
            }
            break;
        case 0x01: {
            std::string_view value;
            if (!readCString(data, size, pos, value)) {
                return false;
            }
            if (current != nullptr && equalsIgnoreCase(key, "exe")) {
                current->exe.assign(value.data(), value.size());
            }
            break;
        }
        case 0x02:
        case 0x03:
        case 0x04:
        case 0x06:
            if (size - pos < 4) {
                return false;
            }
            if (current != nullptr && type == 0x02 && equalsIgnoreCase(key, "appid")) {
                current->appId = readU32LE(data + pos);
                current->hasAppId = true;
            }
            pos += 4;
            break;
        case 0x07:
        case 0x0a:
            if (size - pos < 8) {
                return false;
            }
            pos += 8;
            break;
        default:
            return false;
        }
    }
    // The file's own map may end at EOF without its 0x08.
    return depth == 0;
}

inline bool parseShortcuts(const char* data, size_t size, std::vector<Shortcut>& out)
{
    if (size > kMaxVdfBytes || (size > 0 && data == nullptr)) {
        return false;
    }
    size_t pos = 0;
    return readMap(data, size, pos, 0, nullptr, out);
}

inline std::string_view extractExecutablePath(std::string_view rawExe)
{
    while (!rawExe.empty() && (rawExe.front() == ' ' || rawExe.front() == '\t'
                               || rawExe.front() == '\r' || rawExe.front() == '\n')) {
        rawExe.remove_prefix(1);
    }
    while (!rawExe.empty() && (rawExe.back() == ' ' || rawExe.back() == '\t'
                               || rawExe.back() == '\r' || rawExe.back() == '\n')) {
        rawExe.remove_suffix(1);
    }
    if (!rawExe.empty() && rawExe.front() == '"') {
        const size_t closeQuote = rawExe.find('"', 1);
        if (closeQuote != std::string_view::npos) {
            return rawExe.substr(1, closeQuote - 1);
        }
        return rawExe.substr(1);
    }
    return rawExe;
}

} // namespace SteamVdf

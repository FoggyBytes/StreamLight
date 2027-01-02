#pragma once

#include <cstdint>
#include <string>

namespace up {

// Formats VS_FIXEDFILEINFO product version as "X.Y.Z" when revision == 0,
// or "X.Y.Z.W" when a 4th component is present.
inline std::string formatProductVersion(uint16_t major, uint16_t minor,
                                        uint16_t patch, uint16_t revision)
{
    std::string out = std::to_string(major) + '.'
            + std::to_string(minor) + '.'
            + std::to_string(patch);
    if (revision != 0) {
        out += '.' + std::to_string(revision);
    }
    return out;
}

} // namespace up

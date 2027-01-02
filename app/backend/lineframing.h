#pragma once

#include <cstddef>

namespace LineFraming {

// Returns true when the current line (delimited by newlineIndex when >= 0, or
// still unterminated when newlineIndex < 0) exceeds maxLineBytes.
inline bool isOversized(size_t bufferBytes, ptrdiff_t newlineIndex, size_t maxLineBytes)
{
    return newlineIndex >= 0
            ? static_cast<size_t>(newlineIndex) > maxLineBytes
            : bufferBytes > maxLineBytes;
}

} // namespace LineFraming

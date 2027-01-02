#pragma once

#include <cstddef>

namespace PasteText {

// Upper bound on pasted clipboard text sent through LiSendUtf8TextEvent.
constexpr size_t kMaxBytes = 64 * 1024;

// Single-pass in-place CRLF -> LF compaction capped to maxBytes without splitting
// a trailing multi-byte UTF-8 sequence. Returns the resulting byte length.
inline size_t normalizeInPlace(char* text, size_t maxBytes = kMaxBytes)
{
    if (text == nullptr || maxBytes == 0) {
        if (text != nullptr) {
            text[0] = '\0';
        }
        return 0;
    }

    size_t r = 0;
    size_t w = 0;
    while (text[r] != '\0' && w < maxBytes) {
        if (text[r] == '\r' && text[r + 1] == '\n') {
            r++;
            continue;
        }
        text[w++] = text[r++];
    }

    // If truncated mid-stream, drop any trailing incomplete UTF-8 sequence.
    if (text[r] != '\0' && w > 0 && (static_cast<unsigned char>(text[w - 1]) & 0x80) != 0) {
        size_t lead = w - 1;
        while (lead > 0 && (static_cast<unsigned char>(text[lead]) & 0xC0) == 0x80) {
            lead--;
        }
        const unsigned char b = static_cast<unsigned char>(text[lead]);
        size_t needed = 1;
        if ((b & 0xE0) == 0xC0) {
            needed = 2;
        }
        else if ((b & 0xF0) == 0xE0) {
            needed = 3;
        }
        else if ((b & 0xF8) == 0xF0) {
            needed = 4;
        }
        if ((b & 0xC0) == 0x80 || (w - lead) < needed) {
            w = lead;
        }
    }

    text[w] = '\0';
    return w;
}

} // namespace PasteText

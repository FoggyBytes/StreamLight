#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/**
 * One datagram of the microphone shared with StreamTweak (9.5.0, issue #68). Free of Qt and SDL,
 * like ClipboardCrypto, so tests/mic can compile this very file.
 *
 * Header, 16 bytes, authenticated but not encrypted: "SM", version, flags, session id (4),
 * counter (8, big endian, from 1). Then the sealed audio and the 16-byte AES-256-GCM tag. An
 * audio packet holds two 10 ms frames of 24 kHz mono 16-bit PCM, little endian: the one just
 * recorded and the one before it, so a lost packet is mended by the next. A muted one holds none.
 *
 * The nonce is session id + counter: the key is made for one MICSTART and the counter only goes
 * up, so no nonce is ever used twice under it.
 *
 * ⚠️ Mirrors StreamTweak.Core/Mic/MicPacket.cs. Change one side, change the other, and the
 * version with them: the host drops what does not open, without a word.
 */
namespace MicPacket
{
    constexpr int SampleRate   = 24000;
    constexpr int FrameMs      = 10;
    constexpr int FrameSamples = SampleRate * FrameMs / 1000;

    constexpr int KeyBytes    = 32;
    constexpr int SidBytes    = 4;
    constexpr int HeaderBytes = 16;
    constexpr int TagBytes    = 16;
    constexpr int AudioBytes  = FrameSamples * 2 * 2;
    constexpr int MaxBytes    = HeaderBytes + AudioBytes + TagBytes;

    /** Seals the packets of one session, counting them. Not thread-safe: its owner locks. */
    class Sealer
    {
    public:
        Sealer() = default;
        ~Sealer();
        Sealer(const Sealer&) = delete;
        Sealer& operator=(const Sealer&) = delete;

        /** False when the key or the session id has the wrong size. Restarts the counter. */
        bool begin(const std::vector<unsigned char>& key, const std::vector<unsigned char>& sid);

        /** Both return the packet's size in `out` (at least MaxBytes long), or 0 on failure. */
        size_t audio(const int16_t* now, const int16_t* before, unsigned char* out);
        size_t muted(unsigned char* out);

    private:
        size_t seal(unsigned char flags, const unsigned char* plain, int length, unsigned char* out);

        void*         m_Ctx = nullptr;      // EVP_CIPHER_CTX, holding the key
        unsigned char m_Sid[SidBytes] = {};
        uint64_t      m_Counter = 0;
    };
}

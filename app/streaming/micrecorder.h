#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

/**
 * A microphone of this PC, read straight from Windows (WASAPI) as 24 kHz mono 16-bit (9.5.0).
 *
 * ⚠️ Not through SDL, which plays the stream's sound: recording with it lost 4 to 20 % of the
 * audio, in 30 ms holes, whatever its buffer (measured on 02/01/2027, SDL 3.4.18 under sdl2-compat,
 * against this same reading of the same device, which lost nothing).
 *
 * Opened as the voice of a game ("GameChat"): the microphone's own echo cancellation and noise
 * suppression are used where its driver has them. ⚠️ Not as "Communications", for which Windows
 * turns every other sound down — here, the game.
 *
 * Every call from one thread, the one that waits on event(). Free of Qt, for tests/mic.
 */
class MicRecorder
{
public:
    struct Device { std::string id, name; };

    MicRecorder();
    ~MicRecorder();
    MicRecorder(const MicRecorder&) = delete;
    MicRecorder& operator=(const MicRecorder&) = delete;

    /** The id is what open() takes and Settings keeps; the name is Windows' own, UTF-8. */
    static std::vector<Device> devices();

    /** "" = Windows' default microphone for calls, followed when it changes. A chosen one that is
     *  not here now gives way to the default. False, with `why`, when none can be opened. */
    bool open(const std::string& id, std::string& why);
    void close();
    bool isOpen() const;

    /** Signalled when there is something to read. A HANDLE, null where there is no Windows. */
    void* event() const;

    /** Appends what has been recorded. False when the microphone is gone: close() it. */
    bool read(std::vector<int16_t>& into);

    /** What is open is no longer what open() would choose: the default changed, or the chosen one
     *  came back. Asks Windows, so not at every turn. */
    bool shouldReopen(const std::string& id) const;

    /** For the tests: as on a PC without a microphone. */
    static bool s_None;

private:
    struct Parts;
    std::unique_ptr<Parts> m;
};

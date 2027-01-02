#pragma once

#include "micpacket.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class MicRecorder;

/**
 * Records this device's microphone and sends it to the host (9.5.0, issue #68): the part that
 * knows nothing of StreamTweak, of Qt or of the session. MicShare decides when.
 *
 * It all happens on a thread of its own — finding the host, opening and closing the microphone,
 * which takes up to a few hundred milliseconds — because MicShare lives in the stream's event
 * loop, and a stall there is a stall of the controller. Every 10 ms recorded leaves at once.
 *
 * Muting CLOSES the microphone: nothing is recorded, and Windows stops showing it in use. A
 * muted packet then goes out once a second, which is how the host tells muted from gone. The
 * same packet covers a microphone that is unplugged or busy; it is tried again every two seconds.
 *
 * Every mute is a line nothing crosses, however short: what the microphone heard until the thread
 * closed it is dropped, also when the user has already unmuted, and it is opened again from there.
 *
 * ⚠️ Nothing here logs or keeps audio, at any level — counts and outcomes only.
 */
class MicSender
{
public:
    enum State {
        Opening,        // not recording yet
        Live,
        Muted,
        NoMicrophone,   // none here, or it cannot be opened; still trying
    };

    MicSender();
    ~MicSender();
    MicSender(const MicSender&) = delete;
    MicSender& operator=(const MicSender&) = delete;

    /** `device` as MicRecorder::open() takes it, empty for the default one. */
    bool start(const std::string& host, int port,
               const std::vector<unsigned char>& key, const std::vector<unsigned char>& sid,
               const std::string& device, bool muted);

    /** Takes effect before it returns, and waits for nothing: no more sound is sent, and the thread
     *  closes the microphone and ends. stop() or start() then waits for it. */
    void halt();

    /** Returns once the microphone is closed and nothing more will be sent. */
    void stop();

    /** Takes effect before it returns: not one more sound is sent. The microphone closes next. */
    void setMuted(bool muted);

    State state() const { return m_State; }

private:
    void run();
    void wait(void* recorded);
    bool connectToHost();
    void sendRecorded(const std::vector<int16_t>& samples);
    void sendMuted();
    void sendPacket(const unsigned char* packet, size_t size);

    std::string m_Host, m_Device;
    int m_Port = 0;

    std::thread m_Thread;
    void* m_Wake = nullptr;                     // HANDLE: muted, unmuted or stopping
    std::atomic<bool> m_Stop{false};
    std::atomic<State> m_State{Opening};

    std::mutex m_SendLock;                      // the two below and m_Stop, held while a packet leaves
    bool m_Muted = false;
    unsigned m_Mutes = 0;                       // how many times it was muted

    // The thread's own.
    unsigned m_MutesSeen = 0;                   // mutes the microphone has been closed for
    intptr_t m_Socket = -1;
    MicPacket::Sealer m_Sealer;
    uint64_t m_LastSentMs = 0;                  // 0 = nothing yet
    uint64_t m_Sent = 0, m_Failed = 0;
    int16_t m_Frame[MicPacket::FrameSamples];
    int16_t m_Before[MicPacket::FrameSamples];
    int m_Filled = 0;
};

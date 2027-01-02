#include "micsender.h"

#include "micrecorder.h"

#include "SDL_compat.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <avrt.h>
#else
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#define closesocket close
#endif

namespace
{
    constexpr uint64_t MutedEveryMs = 1000;
    constexpr uint64_t TryEveryMs = 2000;       // a missing microphone, or a better one
    // An open microphone that gives nothing is broken. Not sooner: a Bluetooth headset can take a few
    // seconds to wake up, and reopening it starts that over.
    constexpr uint64_t SilentTooLongMs = 6000;
    constexpr int LongestWaitMs = 200;

    // From 1: 0 stands for never.
    uint64_t nowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch()).count() + 1;
    }
}

MicSender::MicSender()
{
#ifdef _WIN32
    m_Wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
#endif
}

MicSender::~MicSender()
{
    stop();
#ifdef _WIN32
    CloseHandle(m_Wake);
#endif
}

bool MicSender::start(const std::string& host, int port,
                      const std::vector<unsigned char>& key, const std::vector<unsigned char>& sid,
                      const std::string& device, bool muted)
{
    stop();
    if (!m_Sealer.begin(key, sid))
        return false;
    m_Host = host;
    m_Port = port;
    m_Device = device;
    m_Stop = false;
    m_Muted = muted;
    m_Mutes = muted ? 1 : 0;
    m_MutesSeen = 0;
    m_State = Opening;
    m_Sent = m_Failed = m_LastSentMs = 0;
    m_Thread = std::thread(&MicSender::run, this);
    return true;
}

void MicSender::halt()
{
    {
        std::lock_guard<std::mutex> lock(m_SendLock);
        m_Stop = true;
    }
#ifdef _WIN32
    SetEvent(m_Wake);
#endif
}

void MicSender::stop()
{
    if (!m_Thread.joinable())
        return;
    halt();
    m_Thread.join();
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Microphone: closed, %llu packets sent, %llu not sent",
                (unsigned long long)m_Sent, (unsigned long long)m_Failed);
}

void MicSender::setMuted(bool muted)
{
    {
        std::lock_guard<std::mutex> lock(m_SendLock);
        if (muted && !m_Muted)
            m_Mutes++;
        m_Muted = muted;
    }
#ifdef _WIN32
    SetEvent(m_Wake);
#endif
}

void MicSender::wait(void* recorded)
{
#ifdef _WIN32
    HANDLE on[] = { m_Wake, recorded };
    WaitForMultipleObjects(recorded ? 2 : 1, on, FALSE, LongestWaitMs);
#else
    (void)recorded;
    std::this_thread::sleep_for(std::chrono::milliseconds(LongestWaitMs));
#endif
}

void MicSender::run()
{
#ifdef _WIN32
    WSADATA wsa;
    const bool wsaUp = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    DWORD task = 0;
    const HANDLE boost = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
#endif
    if (!connectToHost())
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Microphone: no way to the host");

    {
        MicRecorder recorder;
        std::vector<int16_t> samples;
        std::string lastWhy;
        uint64_t tryAt = 0, heardAt = 0;

        while (!m_Stop) {
            bool muted;
            unsigned mutes;
            {
                std::lock_guard<std::mutex> lock(m_SendLock);
                muted = m_Muted;
                mutes = m_Mutes;
            }

            // ⚠️ By the count and not by m_Muted: a mute pressed and taken back while this thread was
            // reading or opening has left no other trace, and what was heard meanwhile is in there.
            if (mutes != m_MutesSeen) {
                // Said before the closing, which is slow; sendRecorded() already holds the sound back.
                m_State = Muted;
                sendMuted();
                recorder.close();
                m_MutesSeen = mutes;
                tryAt = 0;
            }
            if (!muted) {
                if (recorder.isOpen()) {
                    samples.clear();
                    const bool there = recorder.read(samples);
                    sendRecorded(samples);
                    if (!samples.empty())
                        heardAt = nowMs();
                    if (!there || nowMs() - heardAt > SilentTooLongMs) {
                        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Microphone: it went away");
                        recorder.close();
                        m_State = NoMicrophone;
                        tryAt = 0;
                    }
                }
                if (nowMs() >= tryAt && (!recorder.isOpen() || recorder.shouldReopen(m_Device))) {
                    std::string why;
                    m_Filled = 0;
                    memset(m_Before, 0, sizeof(m_Before));
                    if (recorder.open(m_Device, why)) {
                        m_State = Live;
                        lastWhy.clear();
                        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Microphone: open");
                    }
                    else {
                        m_State = NoMicrophone;
                        if (why != lastWhy)
                            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Microphone: cannot be opened (%s)", why.c_str());
                        lastWhy = why;
                    }
                    heardAt = nowMs();
                }
                if (nowMs() >= tryAt)
                    tryAt = nowMs() + TryEveryMs;
            }

            if (m_LastSentMs == 0 || nowMs() >= m_LastSentMs + MutedEveryMs)
                sendMuted();
            wait(recorder.isOpen() ? recorder.event() : nullptr);
        }
    }

    if (m_Socket != -1) {
        closesocket(m_Socket);
        m_Socket = -1;
    }
#ifdef _WIN32
    if (boost)
        AvRevertMmThreadCharacteristics(boost);
    if (wsaUp)
        WSACleanup();
#endif
}

bool MicSender::connectToHost()
{
    // IPv4, as the bridge: StreamTweak listens on nothing else.
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(m_Host.c_str(), std::to_string(m_Port).c_str(), &hints, &found) != 0 || !found)
        return false;

    m_Socket = static_cast<intptr_t>(socket(found->ai_family, found->ai_socktype, IPPROTO_UDP));
    const bool ok = m_Socket != -1 &&
                    connect(m_Socket, found->ai_addr, static_cast<int>(found->ai_addrlen)) == 0;
    freeaddrinfo(found);
    return ok;
}

void MicSender::sendRecorded(const std::vector<int16_t>& samples)
{
    size_t at = 0;
    while (at < samples.size()) {
        const int take = (std::min)(static_cast<int>(samples.size() - at), MicPacket::FrameSamples - m_Filled);
        memcpy(m_Frame + m_Filled, samples.data() + at, take * sizeof(int16_t));
        m_Filled += take;
        at += take;
        if (m_Filled < MicPacket::FrameSamples)
            return;
        m_Filled = 0;

        unsigned char packet[MicPacket::MaxBytes];
        std::lock_guard<std::mutex> lock(m_SendLock);
        if (m_Muted || m_Mutes != m_MutesSeen || m_Stop)
            return;
        sendPacket(packet, m_Sealer.audio(m_Frame, m_Before, packet));
        memcpy(m_Before, m_Frame, sizeof(m_Before));
    }
}

void MicSender::sendMuted()
{
    unsigned char packet[MicPacket::MaxBytes];
    sendPacket(packet, m_Sealer.muted(packet));
}

void MicSender::sendPacket(const unsigned char* packet, size_t size)
{
    m_LastSentMs = nowMs();
    if (size > 0 && m_Socket != -1 &&
        send(m_Socket, reinterpret_cast<const char*>(packet), static_cast<int>(size), 0) == static_cast<int>(size))
        m_Sent++;
    else
        m_Failed++;
}

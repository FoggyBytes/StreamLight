// MicSender on a microphone this file makes up: what is recorded, when a read comes back, how often
// it is closed. It replaces MicRecorder by its own header, so no microphone of this PC is touched.
#include "streaming/input/padcombo.h"
#include "streaming/micpacket.h"
#include "streaming/micrecorder.h"
#include "streaming/micsender.h"

#include <openssl/evp.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

using Bytes = std::vector<unsigned char>;
using Samples = std::vector<int16_t>;

static int s_Failed = 0;
static void check(bool ok, const char* what)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        s_Failed++;
}

static void pause(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

template<typename F> static bool until(F met, int ms = 2000)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (met())
            return true;
        pause(5);
    }
    return met();
}

// ── The microphone ──────────────────────────────────────────────────────────

static std::mutex s_Lock;
static std::condition_variable s_Changed;
static Samples s_Recorded;              // what the next read gives
static bool s_HoldReads = false;        // a read under way does not come back
static bool s_Reading = false;
static std::atomic<int> s_Opens{0}, s_Closes{0};

struct MicRecorder::Parts
{
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool open = false;
    ~Parts() { CloseHandle(ready); }
};

bool MicRecorder::s_None = false;
static std::atomic<HANDLE> s_Ready{nullptr};

MicRecorder::MicRecorder() : m(new Parts) { s_Ready = m->ready; }
MicRecorder::~MicRecorder() { s_Ready = nullptr; close(); }
std::vector<MicRecorder::Device> MicRecorder::devices() { return {}; }
bool MicRecorder::isOpen() const { return m->open; }
void* MicRecorder::event() const { return m->ready; }
bool MicRecorder::shouldReopen(const std::string&) const { return false; }

bool MicRecorder::open(const std::string&, std::string&)
{
    close();
    // As WASAPI: a microphone opened again starts from now.
    std::lock_guard<std::mutex> lock(s_Lock);
    s_Recorded.clear();
    m->open = true;
    s_Opens++;
    return true;
}

void MicRecorder::close()
{
    if (m->open)
        s_Closes++;
    m->open = false;
}

bool MicRecorder::read(std::vector<int16_t>& into)
{
    std::unique_lock<std::mutex> lock(s_Lock);
    s_Reading = true;
    s_Changed.notify_all();
    s_Changed.wait(lock, [] { return !s_HoldReads; });
    s_Reading = false;
    into.insert(into.end(), s_Recorded.begin(), s_Recorded.end());
    s_Recorded.clear();
    return true;
}

static void record(int samples, int16_t value)
{
    std::lock_guard<std::mutex> lock(s_Lock);
    s_Recorded.insert(s_Recorded.end(), samples, value);
    if (HANDLE ready = s_Ready)
        SetEvent(ready);
}

// From here the sender is inside a read, until letGo().
static bool holdARead()
{
    std::unique_lock<std::mutex> lock(s_Lock);
    s_HoldReads = true;
    if (HANDLE ready = s_Ready)
        SetEvent(ready);
    return s_Changed.wait_for(lock, std::chrono::seconds(2), [] { return s_Reading; });
}

static void letGo()
{
    std::lock_guard<std::mutex> lock(s_Lock);
    s_HoldReads = false;
    s_Changed.notify_all();
}

// ── The host ────────────────────────────────────────────────────────────────

struct Heard { bool muted; Samples now, before; };

struct Host
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int port = 0;
    Bytes key = Bytes(32, 7), sid = { 1, 2, 3, 4 };

    Host()
    {
        sockaddr_in a = {};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        int len = sizeof(a);
        getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        u_long on = 1;
        ioctlsocket(s, FIONBIO, &on);
    }
    ~Host() { closesocket(s); }

    Heard open(const unsigned char* p, int size) const
    {
        Heard h{ p[3] == 1, {}, {} };
        if (h.muted)
            return h;
        unsigned char nonce[12], plain[MicPacket::MaxBytes];
        memcpy(nonce, p + 4, 12);       // the session, then the counter
        int n = 0;
        EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
        EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), nullptr, key.data(), nonce);
        EVP_DecryptUpdate(c, nullptr, &n, p, 16);
        EVP_DecryptUpdate(c, plain, &n, p + 16, size - 32);
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, const_cast<unsigned char*>(p + size - 16));
        check(EVP_DecryptFinal_ex(c, plain + n, &n) == 1, "  a packet opens with the session's key");
        EVP_CIPHER_CTX_free(c);
        const int16_t* samples = reinterpret_cast<const int16_t*>(plain);
        h.now.assign(samples, samples + MicPacket::FrameSamples);
        h.before.assign(samples + MicPacket::FrameSamples, samples + 2 * MicPacket::FrameSamples);
        return h;
    }

    // Everything that arrives in so many milliseconds.
    std::vector<Heard> listen(int ms)
    {
        std::vector<Heard> got;
        pause(ms);
        char b[2048];
        for (int n; (n = recv(s, b, sizeof(b), 0)) > 0; )
            got.push_back(open(reinterpret_cast<unsigned char*>(b), n));
        return got;
    }
    bool start(MicSender& m, bool muted = false) const { return m.start("127.0.0.1", port, key, sid, "", muted); }
};

static Samples voice(const std::vector<Heard>& got)
{
    Samples all;
    for (const Heard& h : got)
        all.insert(all.end(), h.now.begin(), h.now.end());
    return all;
}

static size_t packetsOfVoice(const std::vector<Heard>& got)
{
    size_t n = 0;
    for (const Heard& h : got)
        n += !h.muted;
    return n;
}

static const int F = MicPacket::FrameSamples;
static bool is(const Samples& x, int16_t value)
{
    for (int16_t v : x)
        if (v != value)
            return false;
    return static_cast<int>(x.size()) == F;
}

// ── What is checked ─────────────────────────────────────────────────────────

static void acrossAMute()
{
    Host host;
    MicSender m;
    host.start(m);
    check(until([&] { return m.state() == MicSender::Live; }), "opens");
    record(F, 100);
    check(packetsOfVoice(host.listen(100)) == 1, "one frame recorded, one packet");

    const int closes = s_Closes, opens = s_Opens;
    check(holdARead(), "a read is under way");
    m.setMuted(true);
    record(F, 666);                     // said while muted
    m.setMuted(false);
    letGo();
    std::vector<Heard> got = host.listen(300);
    check(packetsOfVoice(got) == 0, "muted and unmuted during a read: what was said meanwhile is never sent");
    check(s_Closes == closes + 1 && s_Opens == opens + 1, "and the microphone was closed and opened again");
    check(m.state() == MicSender::Live, "it is live again");

    record(F, 200);
    record(F, 201);
    got = host.listen(150);
    check(packetsOfVoice(got) == 2, "what is said after is sent");
    check(got.size() >= 2 && is(got[0].now, 200) && is(got[0].before, 0), "the first packet carries nothing from before the mute");
    check(got.size() >= 2 && is(got[1].now, 201) && is(got[1].before, 200), "the second carries the first again");
    m.stop();
}

static void halfAFrame()
{
    Host host;
    MicSender m;
    host.start(m);
    until([&] { return m.state() == MicSender::Live; });
    record(100, 666);                   // less than a frame: kept, waiting for the rest
    pause(50);
    const int opens = s_Opens;
    for (int i = 0; i < 20; i++)        // quick presses, the last one unmutes
        m.setMuted(i % 2 == 0);
    check(until([&] { return s_Opens > opens && m.state() == MicSender::Live; }), "quick presses end open, on a microphone opened again");
    pause(50);
    host.listen(0);
    record(F, 300);
    const Samples got = voice(host.listen(150));
    check(is(got, 300), "half a frame from before the mute is not joined to what comes after");
    m.stop();
}

static void stopInARead()
{
    Host host;
    MicSender m;
    host.start(m);
    until([&] { return m.state() == MicSender::Live; });
    host.listen(50);
    check(holdARead(), "a read is under way");
    std::thread stopping([&] { m.stop(); });
    pause(50);
    record(3 * F, 666);
    letGo();
    stopping.join();
    check(packetsOfVoice(host.listen(200)) == 0, "stopped during a read: what it brings is not sent");
    check(s_Opens == s_Closes, "and the microphone is closed");
}

static void haltedWithoutWaiting()
{
    Host host;
    MicSender m;
    host.start(m);
    until([&] { return m.state() == MicSender::Live; });
    host.listen(50);
    check(holdARead(), "a read is under way");
    const auto before = std::chrono::steady_clock::now();
    m.halt();                           // the end of a stream, on the thread of its events
    const auto took = std::chrono::steady_clock::now() - before;
    record(3 * F, 666);
    letGo();
    check(took < std::chrono::milliseconds(50), "halt() does not wait for the microphone");
    check(until([&] { return s_Opens == s_Closes; }), "which is closed all the same");
    check(packetsOfVoice(host.listen(200)) == 0, "and nothing more is sent");
    m.stop();
    host.start(m);
    check(until([&] { return m.state() == MicSender::Live; }), "and it can start again");
    record(F, 400);
    check(is(voice(host.listen(150)), 400), "with the new sound only");
    m.stop();
}

static void mutedFromTheStart()
{
    Host host;
    MicSender m;
    const int opens = s_Opens;
    host.start(m, true);
    const std::vector<Heard> got = host.listen(1200);
    check(s_Opens == opens && packetsOfVoice(got) == 0 && got.size() == 2, "muted from the start: never opened, a small packet a second");
    m.setMuted(true);
    check(host.listen(200).empty(), "muting twice changes nothing");
    m.stop();
}

// A pad's buttons as SdlInputHandler keeps them: one bit each, one event each.
static int presses(const std::vector<int>& events, int mask)
{
    int held = 0, completed = 0;
    for (int e : events) {              // > 0 pressed, < 0 released
        const int before = held;
        held = e > 0 ? held | e : held & ~-e;
        completed += PadCombo::completed(before, held, mask);
    }
    return completed;
}

static void thePad()
{
    const int LB = 1, RB = 2, X = 4, B = 8, M = LB | RB | X;
    check(presses({ LB, RB, X }, M) == 1, "pad: the press that completes the combination counts");
    check(presses({ X, RB, LB }, M) == 1, "  in any order");
    check(presses({ LB, RB, X, B, -B }, M) == 1, "  another button pressed and released over it does not repeat it");
    check(presses({ LB, RB, X, -X, X }, M) == 2, "  released and pressed again does");
    check(presses({ B, LB, RB, X, -B }, M) == 0, "  reached only by releasing another button: nothing");
    check(presses({ LB, RB, X, -X, -RB, -LB }, M) == 1, "  letting go does nothing");
    check(presses({ LB, RB, X, B, -X }, LB | RB | B) == 0, "  one combination let go into another does not set that one off");
    check(presses({ LB, B }, LB | B) == 1, "  a combination of the user's own works the same");
    check(presses({ LB, -LB }, 0) == 0, "  one switched off never counts");
}

int main()
{
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    thePad();
    acrossAMute();
    halfAFrame();
    stopInARead();
    haltedWithoutWaiting();
    mutedFromTheStart();
    printf("\n%d failed\n", s_Failed);
    return s_Failed ? 1 : 0;
}

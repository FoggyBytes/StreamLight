#include "streaming/micpacket.h"
#include "streaming/micrecorder.h"
#include "streaming/micsender.h"

#include <openssl/evp.h>

#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using Bytes = std::vector<unsigned char>;

static int s_Failed = 0;

static void check(bool ok, const char* what)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        s_Failed++;
}

static Bytes fromHex(const std::string& hex)
{
    Bytes out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        out.push_back(static_cast<unsigned char>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    return out;
}

static std::string toHex(const unsigned char* p, size_t n)
{
    std::string s;
    char b[3];
    for (size_t i = 0; i < n; i++) {
        snprintf(b, sizeof(b), "%02x", p[i]);
        s += b;
    }
    return s;
}

static std::string sha256(const unsigned char* p, size_t n)
{
    unsigned char d[32];
    unsigned int len = 0;
    EVP_Digest(p, n, d, &len, EVP_sha256(), nullptr);
    return toHex(d, len);
}

static uint64_t counterOf(const unsigned char* p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++)
        v = v << 8 | p[8 + i];
    return v;
}

static Bytes testKey()
{
    Bytes key(32);
    for (int i = 0; i < 32; i++)
        key[i] = static_cast<unsigned char>(i);
    return key;
}

static void packets()
{
    // Node's crypto: key 00..1f, session a1b2c3d4, samples i*64-15360 (the second frame goes on).
    int16_t pcm[480];
    for (int i = 0; i < 480; i++)
        pcm[i] = static_cast<int16_t>(i * 64 - 15360);
    unsigned char out[MicPacket::MaxBytes];

    MicPacket::Sealer s;
    check(s.audio(pcm, pcm, out) == 0 && s.muted(out) == 0, "nothing is sealed before there is a key");
    check(!s.begin(Bytes(31), fromHex("a1b2c3d4")) && !s.begin(testKey(), Bytes(3)), "keys and ids of the wrong size are refused");
    check(s.begin(testKey(), fromHex("a1b2c3d4")), "begins");

    size_t n = s.audio(pcm, pcm + 240, out);
    check(n == 992, "audio packet: 992 bytes");
    check(sha256(out, n) == "c56900e2c26328c7f47865ac597406ace67ae0b9b7a430a2b70beabd612e4439", "audio packet 1 is byte for byte the reference");
    for (int i = 2; i < 7; i++)
        s.muted(out);
    n = s.muted(out);
    check(toHex(out, n) == "534d0101a1b2c3d4000000000000000727027f86f6b3ba7bc8338dc479da55f0", "muted packet 7 is StreamTweak's reference");
    n = s.audio(pcm, pcm + 240, out);
    check(counterOf(out) == 8 && out[3] == 0, "audio and muted share one counter");
    check(s.begin(testKey(), fromHex("a1b2c3d4")) && s.muted(out) == 32 && counterOf(out) == 1, "a new session counts from 1");
}

static SOCKET listenHere(int& port)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    int len = sizeof(a);
    getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
    port = ntohs(a.sin_port);
    DWORD wait = 50;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&wait), sizeof(wait));
    return s;
}

static std::vector<Bytes> receiveFor(SOCKET s, int ms)
{
    std::vector<Bytes> got;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < until) {
        char b[2048];
        const int n = recv(s, b, sizeof(b), 0);
        if (n > 0)
            got.emplace_back(b, b + n);
    }
    return got;
}

// On Steam's virtual microphone, which records silence unless something plays into it: never on a
// real one.
static void sender(const std::string& device)
{
    int port = 0;
    SOCKET s = listenHere(port);
    MicSender m;
    check(!m.start("127.0.0.1", port, Bytes(5), fromHex("01020304"), device, true), "does not start with a bad key");
    check(m.start("127.0.0.1", port, testKey(), fromHex("01020304"), device, true), "starts muted");

    std::vector<Bytes> got = receiveFor(s, 2600);
    bool allMuted = true;
    for (const Bytes& p : got)
        allMuted = allMuted && p.size() == 32 && p[3] == 1;
    printf("      %zu muted packets in 2.6 s\n", got.size());
    check(allMuted && got.size() == 3, "muted: one small packet at once, then one a second, no audio");
    check(m.state() == MicSender::Muted, "and says so");

    m.setMuted(false);
    got = receiveFor(s, 1500);
    size_t audio = 0;
    uint64_t last = 0;
    bool rising = true;
    for (const Bytes& p : got) {
        audio += p.size() == 992 && p[3] == 0;
        rising = rising && counterOf(p.data()) > last;
        last = counterOf(p.data());
    }
    printf("      %zu audio packets in 1.5 s\n", audio);
    check(m.state() == MicSender::Live && audio > 90 && audio < 160, "unmuted: about a hundred packets a second");
    check(rising, "the counter only goes up");

    m.setMuted(true);
    receiveFor(s, 1);               // what was sent before the press
    for (u_long waiting = 1; waiting; ) {
        ioctlsocket(s, FIONREAD, &waiting);
        if (waiting)
            receiveFor(s, 1);
    }
    got = receiveFor(s, 1500);
    audio = 0;
    for (const Bytes& p : got)
        audio += p.size() != 32;
    check(audio == 0 && !got.empty(), "muted again: not one audio packet from that moment on");

    for (int i = 0; i < 40; i++)
        m.setMuted(i % 2 == 0);
    receiveFor(s, 600);
    check(m.state() == MicSender::Live, "many presses at once end on the last one");

    m.stop();
    receiveFor(s, 100);
    check(receiveFor(s, 1300).empty(), "nothing after stop");
    check(m.start("127.0.0.1", port, testKey(), fromHex("05060708"), device, false), "starts again");
    got = receiveFor(s, 800);
    check(!got.empty() && got[0][4] == 5 && counterOf(got[0].data()) == 1, "as a new session");
    m.stop();
    closesocket(s);
}

static void withoutMicrophone()
{
    MicRecorder::s_None = true;
    int port = 0;
    SOCKET s = listenHere(port);
    MicSender m;
    check(m.start("127.0.0.1", port, testKey(), fromHex("01020304"), "", false), "starts with no microphone at all");
    std::vector<Bytes> got = receiveFor(s, 1500);
    check(m.state() == MicSender::NoMicrophone, "says there is none");
    bool quiet = !got.empty();
    for (const Bytes& p : got)
        quiet = quiet && p.size() == 32;
    check(quiet, "and keeps the host from giving it up, without audio");
    m.stop();
    closesocket(s);
}

int main(int argc, char** argv)
{
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    if (argc > 1 && !strcmp(argv[1], "--list")) {
        for (const MicRecorder::Device& d : MicRecorder::devices())
            printf("%s  %s\n", d.id.c_str(), d.name.c_str());
        return 0;
    }
    if (argc > 6 && !strcmp(argv[1], "--send")) {
        // MicSender falls back on the default microphone; a test must not, it may be someone's own.
        bool here = false;
        for (const MicRecorder::Device& d : MicRecorder::devices())
            here = here || d.id == argv[6];
        if (!here) {
            printf("no such microphone\n");
            return 1;
        }
        MicSender m;
        if (!m.start("127.0.0.1", atoi(argv[2]), fromHex(argv[3]), fromHex(argv[4]), argv[6], false))
            return 1;
        std::this_thread::sleep_for(std::chrono::seconds(atoi(argv[5])));
        printf("state %d\n", (int)m.state());
        m.stop();
        return 0;
    }

    packets();
    std::string device;
    for (const MicRecorder::Device& d : MicRecorder::devices())
        if (d.name.find("Steam Streaming Microphone") != std::string::npos)
            device = d.id;
    if (argc > 1 && !strcmp(argv[1], "--no-device"))
        printf("SKIP  the sender: no device asked for\n");
    else if (device.empty())
        printf("SKIP  the sender: no Steam Streaming Microphone here\n");
    else
        sender(device);
    withoutMicrophone();
    printf("\n%d failed\n", s_Failed);
    return s_Failed ? 1 : 0;
}

#include "backend/lineframing.h"
#include "backend/steamvdf.h"
#include "streaming/clipboardcrypto.h"
#include "streaming/input/padmouse.h"
#include "streaming/input/pastetext.h"
#include "versionformat.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>

namespace {

int g_Failures = 0;

#define CHECK(expr)                                                                     \
    do {                                                                                \
        if (!(expr)) {                                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++g_Failures;                                                               \
        }                                                                               \
    } while (0)

void appendCString(std::vector<char>& buf, const char* s)
{
    buf.insert(buf.end(), s, s + std::strlen(s) + 1);
}

void appendU32LE(std::vector<char>& buf, uint32_t v)
{
    buf.push_back(static_cast<char>(v & 0xFF));
    buf.push_back(static_cast<char>((v >> 8) & 0xFF));
    buf.push_back(static_cast<char>((v >> 16) & 0xFF));
    buf.push_back(static_cast<char>((v >> 24) & 0xFF));
}

void testLineFraming()
{
    constexpr size_t kMax = 16;
    CHECK(!LineFraming::isOversized(0, -1, kMax));
    CHECK(!LineFraming::isOversized(kMax, -1, kMax));
    CHECK(LineFraming::isOversized(kMax + 1, -1, kMax));
    CHECK(!LineFraming::isOversized(kMax + 1, static_cast<ptrdiff_t>(kMax), kMax));
    // Regression: newline arriving in the same chunk must NOT bypass the line cap.
    CHECK(LineFraming::isOversized(kMax + 2, static_cast<ptrdiff_t>(kMax + 1), kMax));
    CHECK(LineFraming::isOversized(64, static_cast<ptrdiff_t>(32), kMax));
    // First line within limit while a second line follows in the same chunk.
    CHECK(!LineFraming::isOversized(64, static_cast<ptrdiff_t>(8), kMax));
}

void testSteamVdf()
{
    std::vector<char> vdf;
    // depth 0: "shortcuts" map
    vdf.push_back(0x00);
    appendCString(vdf, "shortcuts");
    // depth 1: shortcut "0"
    vdf.push_back(0x00);
    appendCString(vdf, "0");
    vdf.push_back(0x02);
    appendCString(vdf, "appid");
    appendU32LE(vdf, 0xDEADBEEFU);
    vdf.push_back(0x01);
    appendCString(vdf, "Exe");
    appendCString(vdf, "\"C:\\Program Files\\StreamLight\\StreamLight.exe\" --flag");
    vdf.push_back(0x07);
    appendCString(vdf, "unused64");
    appendU32LE(vdf, 1);
    appendU32LE(vdf, 2);
    vdf.push_back(0x00);
    appendCString(vdf, "tags");
    vdf.push_back(0x08); // end tags
    vdf.push_back(0x08); // end shortcut "0"
    // depth 1: shortcut "1" with lowercase key
    vdf.push_back(0x00);
    appendCString(vdf, "1");
    vdf.push_back(0x01);
    appendCString(vdf, "exe");
    appendCString(vdf, "D:\\Games\\Other.exe");
    vdf.push_back(0x08); // end shortcut "1"
    vdf.push_back(0x08); // end "shortcuts"
    // Deliberately omit depth-0 trailing 0x08 (valid EOF per parser contract).

    std::vector<SteamVdf::Shortcut> out;
    CHECK(SteamVdf::parseShortcuts(vdf.data(), vdf.size(), out));
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(out[0].hasAppId);
        CHECK(out[0].appId == 0xDEADBEEFU);
        CHECK(SteamVdf::extractExecutablePath(out[0].exe) == "C:\\Program Files\\StreamLight\\StreamLight.exe");
        CHECK(!out[1].hasAppId);
        CHECK(SteamVdf::extractExecutablePath(out[1].exe) == "D:\\Games\\Other.exe");
    }

    // Quoted executable with no args, whitespace, and unquoted executable.
    CHECK(SteamVdf::extractExecutablePath("  \"C:\\App\\StreamLight.exe\"  ") == "C:\\App\\StreamLight.exe");
    CHECK(SteamVdf::extractExecutablePath("  C:\\App\\StreamLight.exe  ") == "C:\\App\\StreamLight.exe");
    CHECK(SteamVdf::extractExecutablePath("\"C:\\App\\StreamLight.exe") == "C:\\App\\StreamLight.exe");

    // Inner unclosed map must fail.
    std::vector<char> unclosed;
    unclosed.push_back(0x00);
    appendCString(unclosed, "shortcuts");
    std::vector<SteamVdf::Shortcut> bad;
    CHECK(!SteamVdf::parseShortcuts(unclosed.data(), unclosed.size(), bad));

    // Truncated int32 must fail.
    std::vector<char> truncInt;
    truncInt.push_back(0x02);
    appendCString(truncInt, "k");
    truncInt.push_back(0x01);
    CHECK(!SteamVdf::parseShortcuts(truncInt.data(), truncInt.size(), bad));

    // Truncated string must fail.
    std::vector<char> truncStr;
    truncStr.push_back(0x01);
    appendCString(truncStr, "k");
    truncStr.push_back('x');
    CHECK(!SteamVdf::parseShortcuts(truncStr.data(), truncStr.size(), bad));

    // Deep nesting beyond kMaxVdfDepth must fail without stack overflow.
    std::vector<char> deep;
    for (int i = 0; i < SteamVdf::kMaxVdfDepth + 5; ++i) {
        deep.push_back(0x00);
        appendCString(deep, "m");
    }
    CHECK(!SteamVdf::parseShortcuts(deep.data(), deep.size(), bad));

    // Size above kMaxVdfBytes must fail without touching data pointer.
    CHECK(!SteamVdf::parseShortcuts(nullptr, SteamVdf::kMaxVdfBytes + 1, bad));
}

void testPasteText()
{
    {
        char buf[] = "";
        CHECK(PasteText::normalizeInPlace(buf) == 0);
        CHECK(buf[0] == '\0');
    }
    {
        char buf[] = "a\r\nb\r\n\r\nc\rd\ne\r";
        const size_t n = PasteText::normalizeInPlace(buf);
        CHECK(n == 11);
        CHECK(std::string(buf, n) == "a\nb\n\nc\rd\ne\r");
    }
    {
        // UTF-8 cap must never split 4-byte emoji ("a" + U+1F600 = 5 bytes).
        char buf[] = "a\xF0\x9F\x98\x80z";
        const size_t n = PasteText::normalizeInPlace(buf, 3);
        CHECK(n == 1);
        CHECK(std::string(buf, n) == "a");
    }
    {
        // Exact boundary keeps full multi-byte character ("a" + U+00E9 = 3 bytes).
        char buf[] = "a\xC3\xA9" "b";
        const size_t n = PasteText::normalizeInPlace(buf, 3);
        CHECK(n == 3);
        CHECK(std::string(buf, n) == "a\xC3\xA9");
    }
    {
        // 128 KB of CRLF pairs must run in linear time and respect kMaxBytes.
        std::string large;
        large.reserve(128 * 1024);
        for (int i = 0; i < 64 * 1024; ++i) {
            large += "\r\n";
        }
        const auto start = std::chrono::steady_clock::now();
        const size_t n = PasteText::normalizeInPlace(large.data());
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count();
        CHECK(n == PasteText::kMaxBytes);
        CHECK(elapsedMs < 50);
    }
}

void testVersionFormat()
{
    CHECK(up::formatProductVersion(9, 4, 0, 0) == "9.4.0");
    CHECK(up::formatProductVersion(9, 4, 0, 2) == "9.4.0.2");
    CHECK(up::formatProductVersion(10, 0, 1, 15) == "10.0.1.15");
}

bool generateRsaKeyPair(std::string& privPemOut, EVP_PKEY*& pkeyOut)
{
    pkeyOut = EVP_RSA_gen(2048);
    if (pkeyOut == nullptr) {
        return false;
    }
    BIO* bio = BIO_new(BIO_s_mem());
    if (bio == nullptr) {
        EVP_PKEY_free(pkeyOut);
        pkeyOut = nullptr;
        return false;
    }
    const bool ok = PEM_write_bio_PrivateKey(bio, pkeyOut, nullptr, nullptr, 0, nullptr, nullptr) == 1;
    if (ok) {
        char* ptr = nullptr;
        const long len = BIO_get_mem_data(bio, &ptr);
        if (ptr != nullptr && len > 0) {
            privPemOut.assign(ptr, static_cast<size_t>(len));
        }
    }
    BIO_free(bio);
    return ok && !privPemOut.empty();
}

bool wrapKeyOaepSha256(EVP_PKEY* pkey, const std::vector<unsigned char>& key,
                       std::vector<unsigned char>& wrappedOut)
{
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new(pkey, nullptr);
    if (ctx == nullptr) {
        return false;
    }
    size_t outLen = 0;
    const bool ok = EVP_PKEY_encrypt_init(ctx) > 0
            && EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_OAEP_PADDING) > 0
            && EVP_PKEY_CTX_set_rsa_oaep_md(ctx, EVP_sha256()) > 0
            && EVP_PKEY_CTX_set_rsa_mgf1_md(ctx, EVP_sha256()) > 0
            && EVP_PKEY_encrypt(ctx, nullptr, &outLen, key.data(), key.size()) > 0
            && [&]() {
                wrappedOut.resize(outLen);
                return EVP_PKEY_encrypt(ctx, wrappedOut.data(), &outLen, key.data(), key.size()) > 0;
            }();
    if (ok) {
        wrappedOut.resize(outLen);
    }
    EVP_PKEY_CTX_free(ctx);
    return ok;
}

void testClipboardCrypto()
{
    std::string privPem1;
    std::string privPem2;
    EVP_PKEY* pkey1 = nullptr;
    EVP_PKEY* pkey2 = nullptr;
    CHECK(generateRsaKeyPair(privPem1, pkey1));
    CHECK(generateRsaKeyPair(privPem2, pkey2));
    if (pkey1 == nullptr || pkey2 == nullptr) {
        EVP_PKEY_free(pkey1);
        EVP_PKEY_free(pkey2);
        return;
    }

    std::vector<unsigned char> key(ClipboardCrypto::KeyBytes);
    CHECK(RAND_bytes(key.data(), static_cast<int>(key.size())) == 1);

    std::vector<unsigned char> wrapped;
    CHECK(wrapKeyOaepSha256(pkey1, key, wrapped));

    std::vector<unsigned char> unwrapped;
    CHECK(ClipboardCrypto::unwrapKey(privPem1, wrapped, unwrapped));
    CHECK(unwrapped == key);

    std::vector<unsigned char> wrongUnwrap;
    CHECK(!ClipboardCrypto::unwrapKey(privPem2, wrapped, wrongUnwrap));
    CHECK(wrongUnwrap.empty());

    const std::string aadC2H = ClipboardCrypto::aad(true, "uid-123");
    const std::string aadH2C = ClipboardCrypto::aad(false, "uid-123");
    const std::string aadOtherUid = ClipboardCrypto::aad(true, "uid-999");

    std::vector<unsigned char> sealed;
    CHECK(ClipboardCrypto::seal(key, "Привет StreamLight", true, aadC2H, sealed));
    std::string plain;
    bool sensitive = false;
    CHECK(ClipboardCrypto::open(key, sealed, aadC2H, plain, sensitive));
    CHECK(plain == "Привет StreamLight");
    CHECK(sensitive);

    CHECK(ClipboardCrypto::seal(key, "normal", false, aadH2C, sealed));
    CHECK(ClipboardCrypto::open(key, sealed, aadH2C, plain, sensitive));
    CHECK(plain == "normal");
    CHECK(!sensitive);

    // Direction swap, UID mismatch, and ciphertext tamper must all fail.
    CHECK(!ClipboardCrypto::open(key, sealed, aadC2H, plain, sensitive));
    CHECK(!ClipboardCrypto::open(key, sealed, aadOtherUid, plain, sensitive));
    sealed[sealed.size() - 1] ^= 0x01;
    CHECK(!ClipboardCrypto::open(key, sealed, aadH2C, plain, sensitive));

    // Short / invalid payload must fail.
    std::vector<unsigned char> tiny(10, 0);
    CHECK(!ClipboardCrypto::open(key, tiny, aadH2C, plain, sensitive));

    EVP_PKEY_free(pkey1);
    EVP_PKEY_free(pkey2);
}

void testPadMouse()
{
    float x = 0.0f;
    float y = 0.0f;

    // Inside circular dead zone.
    PadMouse::stick(3000, -3000, x, y);
    CHECK(x == 0.0f && y == 0.0f);

    // Full tilt along +X reaches magnitude 1.
    PadMouse::stick(32767, 0, x, y);
    CHECK(std::fabs(x - 1.0f) < 1e-4f && std::fabs(y) < 1e-4f);

    // Diagonal direction preserved without axis bending.
    PadMouse::stick(20000, 20000, x, y);
    CHECK(x > 0.0f && std::fabs(x - y) < 1e-4f);

    // Curve endpoints and monotonicity.
    CHECK(std::fabs(PadMouse::curve(0.0f)) < 1e-5f);
    CHECK(std::fabs(PadMouse::curve(1.0f) - 1.0f) < 1e-5f);
    CHECK(PadMouse::curve(0.5f) < 0.35f && PadMouse::curve(0.5f) > 0.1f);

    // Sub-pixel carry accumulation.
    float carry = 0.0f;
    CHECK(PadMouse::take(carry, 0.4f) == 0);
    CHECK(PadMouse::take(carry, 0.4f) == 0);
    CHECK(PadMouse::take(carry, 0.4f) == 1);
    CHECK(std::fabs(carry - 0.2f) < 1e-4f);

    // Scroll quantization in steps of ScrollStep (30).
    float scrollCarry = 0.0f;
    CHECK(PadMouse::take(scrollCarry, 20.0f, PadMouse::ScrollStep) == 0);
    CHECK(PadMouse::take(scrollCarry, 25.0f, PadMouse::ScrollStep) == 30);
    CHECK(std::fabs(scrollCarry - 15.0f) < 1e-4f);
}

} // namespace

int main()
{
    testLineFraming();
    testSteamVdf();
    testPasteText();
    testVersionFormat();
    testClipboardCrypto();
    testPadMouse();
    if (g_Failures != 0) {
        std::fprintf(stderr, "Audit tests FAILED: %d failure(s)\n", g_Failures);
        return 1;
    }
    std::printf("All StreamLight audit tests PASSED (6/6 suites).\n");
    return 0;
}

#include "micpacket.h"

#include <openssl/evp.h>

#include <cstring>

namespace
{
    constexpr int NonceBytes = 12;
    constexpr unsigned char WireVersion = 1;
    constexpr unsigned char FlagMuted = 0x01;
}

namespace MicPacket
{

Sealer::~Sealer()
{
    // Wipes the key schedule it holds.
    EVP_CIPHER_CTX_free(static_cast<EVP_CIPHER_CTX*>(m_Ctx));
}

bool Sealer::begin(const std::vector<unsigned char>& key, const std::vector<unsigned char>& sid)
{
    EVP_CIPHER_CTX_free(static_cast<EVP_CIPHER_CTX*>(m_Ctx));
    m_Ctx = nullptr;
    m_Counter = 0;
    if (key.size() != KeyBytes || sid.size() != SidBytes)
        return false;

    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    if (!ctx ||
        EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, NonceBytes, nullptr) != 1 ||
        EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), nullptr) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        return false;
    }
    memcpy(m_Sid, sid.data(), SidBytes);
    m_Ctx = ctx;
    return true;
}

size_t Sealer::audio(const int16_t* now, const int16_t* before, unsigned char* out)
{
    // Little endian on the wire, as every machine StreamLight runs on.
    unsigned char plain[AudioBytes];
    memcpy(plain, now, FrameSamples * 2);
    memcpy(plain + FrameSamples * 2, before, FrameSamples * 2);
    const size_t size = seal(0, plain, AudioBytes, out);
    OPENSSL_cleanse(plain, sizeof(plain));
    return size;
}

size_t Sealer::muted(unsigned char* out)
{
    return seal(FlagMuted, nullptr, 0, out);
}

size_t Sealer::seal(unsigned char flags, const unsigned char* plain, int length, unsigned char* out)
{
    EVP_CIPHER_CTX* ctx = static_cast<EVP_CIPHER_CTX*>(m_Ctx);
    if (!ctx)
        return 0;

    const uint64_t counter = ++m_Counter;
    out[0] = 'S';
    out[1] = 'M';
    out[2] = WireVersion;
    out[3] = flags;
    memcpy(out + 4, m_Sid, SidBytes);
    for (int i = 0; i < 8; i++)
        out[8 + i] = static_cast<unsigned char>(counter >> (56 - 8 * i));

    unsigned char* body = out + HeaderBytes;
    int len = 0;
    if (EVP_EncryptInit_ex(ctx, nullptr, nullptr, nullptr, out + 4) != 1 ||
        EVP_EncryptUpdate(ctx, nullptr, &len, out, HeaderBytes) != 1 ||
        (length > 0 && EVP_EncryptUpdate(ctx, body, &len, plain, length) != 1) ||
        EVP_EncryptFinal_ex(ctx, body + length, &len) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, TagBytes, body + length) != 1) {
        return 0;
    }
    return HeaderBytes + static_cast<size_t>(length) + TagBytes;
}

}

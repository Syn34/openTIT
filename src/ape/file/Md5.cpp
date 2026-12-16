// openTIT - MD5 digest (RFC 1321), used to match PSARC table-of-contents entries to names.
#include "ape/file/Md5.h"

#include <cmath>
#include <cstring>

namespace ape::file {

namespace {

// Per-step left rotation amounts, four per round.
constexpr int kShift[4][4] = { { 7, 12, 17, 22 }, { 5, 9, 14, 20 }, { 4, 11, 16, 23 }, { 6, 10, 15, 21 } };

struct Constants {
    uint32_t k[64];
    Constants()
    {
        // K[i] = floor(|sin(i + 1)| * 2^32), as defined by the RFC.
        for (int i = 0; i < 64; ++i)
            k[i] = (uint32_t)(std::fabs(std::sin((double)(i + 1))) * 4294967296.0);
    }
};

uint32_t Rotl(uint32_t v, int s) { return (v << s) | (v >> (32 - s)); }

// @func 0x0060B7C8 fios::md5::Encode
// Words to little-endian bytes (`length` is a multiple of 4).
void EncodeWords(uint8_t* out, const uint32_t* in, size_t length)
{
    for (size_t i = 0; i < length; i += 4) {
        const uint32_t v = in[i / 4];
        out[i] = uint8_t(v);
        out[i + 1] = uint8_t(v >> 8);
        out[i + 2] = uint8_t(v >> 16);
        out[i + 3] = uint8_t(v >> 24);
    }
}

// @func 0x0060B818 fios::md5::Decode
// Little-endian bytes to words.
void DecodeWords(uint32_t* out, const uint8_t* in, size_t length)
{
    for (size_t i = 0; i < length; i += 4)
        out[i / 4] = uint32_t(in[i]) | (uint32_t(in[i + 1]) << 8) | (uint32_t(in[i + 2]) << 16) |
                     (uint32_t(in[i + 3]) << 24);
}

} // namespace

// @func 0x0060B870 fios::md5::Transform
void Md5Context::Transform(const uint8_t block[64])
{
    static const Constants constants;
    uint32_t m[16];
    DecodeWords(m, block, 64);

    uint32_t a = m_state[0], b = m_state[1], c = m_state[2], d = m_state[3];
    for (int i = 0; i < 64; ++i) {
        const int round = i / 16;
        uint32_t f;
        int g;
        switch (round) {
        case 0: f = (b & c) | (~b & d); g = i; break;
        case 1: f = (d & b) | (~d & c); g = (5 * i + 1) & 15; break;
        case 2: f = b ^ c ^ d; g = (3 * i + 5) & 15; break;
        default: f = c ^ (b | ~d); g = (7 * i) & 15; break;
        }
        uint32_t next = b + Rotl(a + f + constants.k[i] + m[g], kShift[round][i & 3]);
        a = d;
        d = c;
        c = b;
        b = next;
    }
    m_state[0] += a;
    m_state[1] += b;
    m_state[2] += c;
    m_state[3] += d;
}

// @func 0x0060C3BC fios::md5::Init
void Md5Context::Init()
{
    m_state[0] = 0x67452301u;
    m_state[1] = 0xEFCDAB89u;
    m_state[2] = 0x98BADCFEu;
    m_state[3] = 0x10325476u;
    m_bitCount[0] = m_bitCount[1] = 0;
    std::memset(m_digest.bytes, 0, sizeof(m_digest.bytes));
    m_finished = false;
}

// @func 0x0060C448 fios::md5::Update
void Md5Context::Update(const void* data, size_t length)
{
    if (m_finished)
        return;
    const uint8_t* input = static_cast<const uint8_t*>(data);
    size_t index = (m_bitCount[0] >> 3) & 0x3F;
    const uint32_t bits = uint32_t(length << 3);
    m_bitCount[0] += bits;
    if (m_bitCount[0] < bits)
        ++m_bitCount[1];
    m_bitCount[1] += uint32_t(length >> 29);

    const size_t room = 64 - index;
    size_t i = 0;
    if (length >= room) {
        std::memcpy(m_buffer + index, input, room);
        Transform(m_buffer);
        for (i = room; i + 63 < length; i += 64)
            Transform(input + i);
        index = 0;
    }
    std::memcpy(m_buffer + index, input + i, length - i);
}

// @func 0x0060C5B8 fios::md5::Final
void Md5Context::Final()
{
    if (m_finished)
        return;
    static const uint8_t kPadding[64] = { 0x80 };
    uint8_t lengthBytes[8];
    EncodeWords(lengthBytes, m_bitCount, 8);
    const size_t index = (m_bitCount[0] >> 3) & 0x3F;
    const size_t padLength = index < 56 ? 56 - index : 120 - index;
    Update(kPadding, padLength);
    Update(lengthBytes, 8);
    EncodeWords(m_digest.bytes, m_state, 16);
    m_finished = true;
}

// @func 0x0060C698 fios::md5::HashPath
void Md5Context::HashPath(const char* path, bool upperCase)
{
    if (!upperCase) {
        Update(path, std::strlen(path));
    } else {
        for (const char* p = path; *p; ++p) {
            char c = *p;
            if (c >= 'a' && c <= 'z')
                c = char(c - 'a' + 'A');
            Update(&c, 1);
        }
    }
    Final();
}

// @func 0x0060C778 fios::md5::DigestPath
Md5Digest Md5Path(const char* path, bool upperCase)
{
    Md5Context context;
    context.HashPath(path, upperCase);
    context.Final();
    return context.Digest();
}

Md5Digest Md5(const void* data, size_t length)
{
    Md5Context context;
    context.Update(data, length);
    context.Final();
    return context.Digest();
}

} // namespace ape::file

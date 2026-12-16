// openTIT - MD5 digest (RFC 1321), used to match PSARC table-of-contents entries to names.
// The incremental context is the one FIOS's PSARC dearchiver hashes archive paths with.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ape::file {

struct Md5Digest {
    uint8_t bytes[16];
};

// Incremental MD5 (the RFC 1321 MD5_CTX).
class Md5Context {
public:
    Md5Context() { Init(); }
    void Init();
    void Update(const void* data, size_t length);
    // Pads, appends the bit length and stores the digest; further updates are
    // ignored until Init.
    void Final();
    const Md5Digest& Digest() const { return m_digest; }

    // Hashes a terminated path. With `upperCase`, a-z are hashed as A-Z
    // (archives built case-insensitive), then finalises.
    void HashPath(const char* path, bool upperCase);

private:
    void Transform(const uint8_t block[64]);

    uint32_t m_state[4];
    uint32_t m_bitCount[2];   // low word, high word
    uint8_t m_buffer[64];
    Md5Digest m_digest;
    bool m_finished;
};

// Digest of `path` as a PSARC stores it (see Md5Context::HashPath).
Md5Digest Md5Path(const char* path, bool upperCase);

Md5Digest Md5(const void* data, size_t length);

} // namespace ape::file

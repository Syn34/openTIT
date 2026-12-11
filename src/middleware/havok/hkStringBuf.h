// hkStringBuf: a growable, always null-terminated character buffer (an hkInplaceArray of
// 128 characters on the console; a std::vector here).
#pragma once
#include <vector>

namespace hk {

class StringBuf {
public:
    StringBuf();
    explicit StringBuf(const char* s);

    StringBuf(const StringBuf&) = default;
    StringBuf& operator=(const char* s);
    StringBuf& operator=(const StringBuf& other);
    const char* cString() const { return m_chars.data(); }
    int getLength() const { return int(m_chars.size()) - 1; }

    void clear();
    // len < 0: up to the terminator of s. A null s changes nothing.
    void append(const char* s, int len = -1);
    void prepend(const char* s, int len = -1);
    // Replaces the contents with the formatted text.
    void printf(const char* fmt, ...);
    bool startsWith(const char* prefix) const;
    // Drops the first n characters (all of them when n is longer than the string).
    void chompStart(int n);

private:
    std::vector<char> m_chars;   // contents plus the terminator
};

} // namespace hk

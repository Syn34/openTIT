// hkStringBuf (see hkStringBuf.h).
#include "middleware/havok/hkStringBuf.h"

#include <cstdarg>
#include <cstring>

#include "middleware/havok/hkString.h"

namespace hk {

StringBuf::StringBuf() : m_chars(1, '\0') {}

// @func 0x007EF76C hkStringBuf::hkStringBuf(const char*)
StringBuf::StringBuf(const char* s) : m_chars(1, '\0')
{
    *this = s;
}

// @func 0x007EF604 hkStringBuf::operator=(const char*)
StringBuf& StringBuf::operator=(const char* s)
{
    if (!s) {
        clear();
        return *this;
    }
    const int len = String::strLen(s);
    m_chars.assign(s, s + len);
    m_chars.push_back('\0');
    return *this;
}

// @func 0x007EF568 hkStringBuf::clear
void StringBuf::clear()
{
    m_chars.assign(1, '\0');
}

// @func 0x007EF1E0 hkStringBuf::append
void StringBuf::append(const char* s, int len)
{
    if (!s)
        return;
    if (len < 0)
        len = String::strLen(s);
    m_chars.insert(m_chars.end() - 1, s, s + len);
}

// @func 0x007EF0A8 hkStringBuf::prepend
void StringBuf::prepend(const char* s, int len)
{
    if (!s)
        return;
    if (len < 0)
        len = String::strLen(s);
    m_chars.insert(m_chars.begin(), s, s + len);
}

// Formats into the current buffer, growing it until the text fits.
// @func 0x007EF308 hkStringBuf::printf
void StringBuf::printf(const char* fmt, ...)
{
    if (m_chars.size() < 256)
        m_chars.resize(256);
    for (;;) {
        std::va_list args;
        va_start(args, fmt);
        const int n = String::vsnprintf(m_chars.data(), int(m_chars.size()), fmt, args);
        va_end(args);
        if (n >= 0 && n < int(m_chars.size())) {
            m_chars.resize(std::size_t(n) + 1);
            m_chars[std::size_t(n)] = '\0';
            return;
        }
        // Too small (or no size reported): grow and retry.
        m_chars.resize(n >= 0 ? std::size_t(n) + 1 : m_chars.size() * 2);
    }
}

// @func 0x007EEF70 hkStringBuf::operator=(const hkStringBuf&)
StringBuf& StringBuf::operator=(const StringBuf& other)
{
    if (this != &other)
        m_chars.assign(other.m_chars.begin(), other.m_chars.end());
    return *this;
}

// @func 0x007EEEC0 hkStringBuf::startsWith
bool StringBuf::startsWith(const char* prefix) const
{
    const char* s = cString();
    while (*prefix) {
        if (*s != *prefix)
            return false;
        ++s;
        ++prefix;
    }
    return true;
}

// @func 0x007EEE50 hkStringBuf::chompStart
void StringBuf::chompStart(int n)
{
    const int count = n < getLength() ? n : getLength();
    if (count <= 0)
        return;
    m_chars.erase(m_chars.begin(), m_chars.begin() + count);
}

} // namespace hk

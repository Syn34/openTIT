#include "middleware/havok/hkString.h"

#include "crt/libc/Libc.h"
#include "middleware/havok/hkMemory.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace hk {

// @func 0x007CE1A4 hkString::memCpy
// @func 0x007D40F8 hkMemUtil::memCpy (identical copy)
void String::memCpy(void* dst, const void* src, int numBytes)
{
    std::memcpy(dst, src, std::size_t(numBytes));
}

// @func 0x007CE100 hkString::strLen
int String::strLen(const char* s) { return static_cast<int>(std::strlen(s)); }

// @func 0x007CE37C hkString::strCpy
char* String::strCpy(char* dst, const char* src) { return std::strcpy(dst, src); }

// @func 0x007CE128 hkString::memCmp
int String::memCmp(const void* a, const void* b, int numBytes) { return crt::MemCmp(a, b, std::size_t(numBytes)); }

// @func 0x007CE154 hkString::memSet
// @func 0x007D40D0 hkMemUtil::memSet (identical copy)
void String::memSet(void* dst, int value, int numBytes) { std::memset(dst, value, std::size_t(numBytes)); }

// memmove covers both hkMemUtil copies: the backwards copy (word-wise when the
// pointers and size allow) and memMove, which picks the copy direction.
// @func 0x007CE17C hkString::memMove
// @func 0x007D4120 hkMemUtil::memMove
// @func 0x007D3F08 hkMemUtil::memCpyBackwards
void String::memMove(void* dst, const void* src, int numBytes) { std::memmove(dst, src, std::size_t(numBytes)); }

// @func 0x007CE1FC hkString::strChr
const char* String::strChr(const char* s, int c) { return std::strchr(s, c); }

// @func 0x007CE224 hkString::strStr
const char* String::strStr(const char* haystack, const char* needle) { return std::strstr(haystack, needle); }

// @func 0x007CE27C hkString::atoll
long long String::atoll(const char* s, int base) { return std::strtoll(s, nullptr, base); }

// @func 0x007CE3A0 hkString::strNcmp
int String::strNcmp(const char* a, const char* b, int n) { return crt::StrNCmp(a, b, std::size_t(n)); }

// @func 0x007CE478 hkString::strCasecmp
int String::strCasecmp(const char* a, const char* b)
{
    // Characters compare as signed bytes here, unlike strCmp.
    auto lower = [](signed char c) { return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : int(c); };
    for (;; ++a, ++b) {
        const int ca = lower(static_cast<signed char>(*a));
        const int cb = lower(static_cast<signed char>(*b));
        if (ca < cb)
            return -1;
        if (ca > cb)
            return 1;
        if (ca == 0)
            return 0;
    }
}

// @func 0x007CE3CC hkString::strCmp
int String::strCmp(const char* a, const char* b) { return crt::StrCmp(a, b); }

// @func 0x007CE24C hkString::atof
float String::atof(const char* s) { return float(std::strtod(s, nullptr)); }

// @func 0x007CE2A8 hkString::atoi (unsigned parse)
unsigned long String::strToUl(const char* s, int base) { return crt::StrToUL(s, nullptr, base); }

// @func 0x007CE2D8 hkString::strNcpy
void String::strNcpy(char* dst, const char* src, int n)
{
    if (n != 0)
        std::strncpy(dst, src, std::size_t(n));
}

// @func 0x007CE3F4 hkString::snprintf
int String::snprintf(char* buf, int bufSize, const char* fmt, ...)
{
    std::va_list args;
    va_start(args, fmt);
    const int written = std::vsnprintf(buf, std::size_t(bufSize), fmt, args);
    va_end(args);
    return written;
}

// @func 0x007CE440 hkString::vsnprintf
int String::vsnprintf(char* buf, int bufSize, const char* fmt, std::va_list args)
{
    return std::vsnprintf(buf, std::size_t(bufSize), fmt, args);
}

// @func 0x007CE314 hkString::strDup(const char*, hkMemoryAllocator&)
char* String::strDup(const char* s, MemoryAllocator& alloc)
{
    const int len = strLen(s);
    auto* copy = static_cast<char*>(easyAlloc(alloc, len + 1));
    strCpy(copy, s);
    return copy;
}

// @func 0x007CE1CC hkString::strFree(char*, hkMemoryAllocator&)
void String::strFree(char* s, MemoryAllocator& alloc) { easyFree(alloc, s); }

// @func 0x007CE5D8 hkString::strDup(const char*)
char* String::strDup(const char* s) { return strDup(s, MemoryRouter::getInstance().heap()); }

// @func 0x007CE5A0 hkString::strFree(char*)
void String::strFree(char* s) { strFree(s, MemoryRouter::getInstance().heap()); }

// @func 0x007CEA58 hkStringPtr::~hkStringPtr
StringPtr::~StringPtr()
{
    if (m_stringAndFlag & kOwnedFlag)
        String::strFree(reinterpret_cast<char*>(m_stringAndFlag & ~kOwnedFlag));
    m_stringAndFlag = 0;
}

// Assigning a new string frees an owned old one and keeps a private copy of the new one.
// @func 0x007CE950 hkStringPtr::operator=
StringPtr& StringPtr::operator=(const char* s)
{
    if (reinterpret_cast<const char*>(m_stringAndFlag & ~kOwnedFlag) == s)
        return *this;
    if (m_stringAndFlag & kOwnedFlag)
        String::strFree(reinterpret_cast<char*>(m_stringAndFlag & ~kOwnedFlag));
    m_stringAndFlag = s ? reinterpret_cast<std::uintptr_t>(String::strDup(s)) | kOwnedFlag : 0;
    return *this;
}

// @func 0x007CEAD8 hkStringPtr::hkStringPtr(const char*)
StringPtr::StringPtr(const char* s) { *this = s; }

// @func 0x007CE848 hkStringPtr::operator=(const hkStringPtr&)
StringPtr& StringPtr::operator=(const StringPtr& other) { return *this = other.cString(); }

// @func 0x007CE6A0 hkStringPtr::set
void StringPtr::set(const char* s, int len)
{
    if (cString() == s)
        return;
    if (m_stringAndFlag & kOwnedFlag)
        String::strFree(reinterpret_cast<char*>(m_stringAndFlag & ~kOwnedFlag));
    m_stringAndFlag = 0;
    if (!s)
        return;
    if (len == -1) {
        m_stringAndFlag = reinterpret_cast<std::uintptr_t>(String::strDup(s)) | kOwnedFlag;
        return;
    }
    const int full = String::strLen(s);
    if (len > full)
        len = full;
    auto* copy = static_cast<char*>(easyAlloc(MemoryRouter::getInstance().heap(), len + 1));
    String::strNcpy(copy, s, len);
    copy[len] = '\0';
    m_stringAndFlag = reinterpret_cast<std::uintptr_t>(copy) | kOwnedFlag;
}

// @func 0x007CE658 hkStringPtr::getLength
int StringPtr::getLength() const
{
    const char* s = cString();
    return s ? String::strLen(s) : 0;
}

const char* StringPtr::cString() const
{
    return reinterpret_cast<const char*>(m_stringAndFlag & ~kOwnedFlag);
}

// Every reflected class has a static hkClass built from these values at start-up.
// The implemented-interfaces list itself is not kept, only its count.
// @func 0x007D5AB4 hkClass::hkClass
Class::Class(const char* name, const Class* parent, int objectSize,
             const Class**, int numImplementedInterfaces,
             const ClassEnum* declaredEnums, int numDeclaredEnums,
             const ClassMember* declaredMembers, int numDeclaredMembers,
             const void* defaults, const CustomAttributes* attributes,
             std::uint32_t flags, int describedVersion)
    : m_name(name), m_parent(parent), m_objectSize(objectSize),
      m_numImplementedInterfaces(numImplementedInterfaces),
      m_declaredEnums(declaredEnums), m_numDeclaredEnums(numDeclaredEnums),
      m_declaredMembers(declaredMembers), m_numDeclaredMembers(numDeclaredMembers),
      m_defaults(defaults), m_attributes(attributes), m_flags(flags),
      m_describedVersion(describedVersion)
{
}

// @func 0x007CD280 hkMap<hkUint32,hkUint32>::getWithDefault
std::uint32_t UintMap::getWithDefault(std::uint32_t key, std::uint32_t defaultValue) const
{
    if (m_hashMod <= 0)
        return defaultValue;
    std::uint32_t slot = ((key >> 4) * 0x9E3779B1u) & std::uint32_t(m_hashMod);
    while (m_elem[slot].key != kEmptyKey) {
        if (m_elem[slot].key == key)
            return m_elem[slot].value;
        slot = (slot + 1) & std::uint32_t(m_hashMod);
    }
    return defaultValue;
}

} // namespace hk

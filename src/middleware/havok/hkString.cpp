#include "middleware/havok/hkString.h"

#include "middleware/havok/hkMemory.h"

#include <cstring>

namespace hk {

// @func 0x007CE1A4 hkString::memCpy
void String::memCpy(void* dst, const void* src, int numBytes)
{
    std::memcpy(dst, src, std::size_t(numBytes));
}

// @func 0x007CE100 hkString::strLen
int String::strLen(const char* s) { return static_cast<int>(std::strlen(s)); }

// @func 0x007CE37C hkString::strCpy
char* String::strCpy(char* dst, const char* src) { return std::strcpy(dst, src); }

char* String::strDup(const char* s)
{
    const int len = strLen(s);
    auto* copy = static_cast<char*>(easyAlloc(MemoryRouter::getInstance().heap(), len + 1));
    strCpy(copy, s);
    return copy;
}

void String::strFree(char* s) { easyFree(MemoryRouter::getInstance().heap(), s); }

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

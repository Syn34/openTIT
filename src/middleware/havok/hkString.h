// hkString helpers, hkStringPtr (a string pointer that may own its characters) and
// hkClass (reflection record) for the Havok compat layer.
#pragma once
#include <cstdint>

namespace hk {

namespace String {
void memCpy(void* dst, const void* src, int numBytes);
int strLen(const char* s);
char* strCpy(char* dst, const char* src);
// Copies a string onto the router's heap (hkString::strDup).
char* strDup(const char* s);
void strFree(char* s);
} // namespace String

// Owned strings are tagged by setting bit 0 of the stored pointer; strings that point
// into loaded packfile data are borrowed.
class StringPtr {
public:
    StringPtr() = default;
    ~StringPtr();
    StringPtr(const StringPtr&) = delete;
    StringPtr& operator=(const StringPtr&) = delete;

    StringPtr& operator=(const char* s);
    const char* cString() const;

private:
    static constexpr std::uintptr_t kOwnedFlag = 1;
    std::uintptr_t m_stringAndFlag = 0;
};

class ClassEnum;
class ClassMember;
class CustomAttributes;

// hkClass: the reflection description of one class.
class Class {
public:
    Class(const char* name, const Class* parent, int objectSize,
          const Class** implementedInterfaces, int numImplementedInterfaces,
          const ClassEnum* declaredEnums, int numDeclaredEnums,
          const ClassMember* declaredMembers, int numDeclaredMembers,
          const void* defaults, const CustomAttributes* attributes,
          std::uint32_t flags, int describedVersion);

    const char* name() const { return m_name; }
    const Class* parent() const { return m_parent; }
    int objectSize() const { return m_objectSize; }

private:
    const char* m_name;
    const Class* m_parent;
    int m_objectSize;
    int m_numImplementedInterfaces;
    const ClassEnum* m_declaredEnums;
    int m_numDeclaredEnums;
    const ClassMember* m_declaredMembers;
    int m_numDeclaredMembers;
    const void* m_defaults;
    const CustomAttributes* m_attributes;
    std::uint32_t m_flags;
    int m_describedVersion;
};

// hkPointerMap<hkUlong, hkUlong> / hkMap<hkUint32, hkUint32>: open-addressing hash map
// with linear probing. Empty slots hold the key 0xFFFFFFFF.
class UintMap {
public:
    struct Pair {
        std::uint32_t key;
        std::uint32_t value;
    };
    static constexpr std::uint32_t kEmptyKey = 0xFFFFFFFFu;

    std::uint32_t getWithDefault(std::uint32_t key, std::uint32_t defaultValue) const;

private:
    Pair* m_elem = nullptr;
    int m_numElems = 0;
    int m_hashMod = -1; // capacity - 1
};

} // namespace hk

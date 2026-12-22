// hkString helpers, hkStringPtr (a string pointer that may own its characters) and
// hkClass (reflection record) for the Havok compat layer.
#pragma once
#include <cstdarg>
#include <cstdint>

namespace hk {

class MemoryAllocator;

namespace String {
void memCpy(void* dst, const void* src, int numBytes);
int strLen(const char* s);
char* strCpy(char* dst, const char* src);
// Copies a string onto the router's heap (hkString::strDup).
char* strDup(const char* s);
void strFree(char* s);
// Same, on an explicit allocator.
char* strDup(const char* s, MemoryAllocator& alloc);
void strFree(char* s, MemoryAllocator& alloc);
int memCmp(const void* a, const void* b, int numBytes);
void memSet(void* dst, int value, int numBytes);
void memMove(void* dst, const void* src, int numBytes);
const char* strChr(const char* s, int c);
const char* strStr(const char* haystack, const char* needle);
long long atoll(const char* s, int base);
int strNcmp(const char* a, const char* b, int n);
int strCmp(const char* a, const char* b);
// ASCII case-insensitive comparison (-1, 0, 1).
int strCasecmp(const char* a, const char* b);
float atof(const char* s);
unsigned long strToUl(const char* s, int base);
// Copies at most n characters (no-op for n == 0).
void strNcpy(char* dst, const char* src, int n);
int snprintf(char* buf, int bufSize, const char* fmt, ...);
int vsnprintf(char* buf, int bufSize, const char* fmt, std::va_list args);
} // namespace String

// Owned strings are tagged by setting bit 0 of the stored pointer; strings that point
// into loaded packfile data are borrowed.
class StringPtr {
public:
    // A null string.
    // @func 0x007CE648 hkStringPtr::hkStringPtr
    StringPtr() = default;
    explicit StringPtr(const char* s);
    ~StringPtr();
    StringPtr(const StringPtr&) = delete;
    StringPtr& operator=(const StringPtr& other);

    StringPtr& operator=(const char* s);
    // Keeps a private copy of at most len characters of s (all of it for len == -1).
    void set(const char* s, int len = -1);
    const char* cString() const;
    int getLength() const;

private:
    static constexpr std::uintptr_t kOwnedFlag = 1;
    std::uintptr_t m_stringAndFlag = 0;
};

class ClassEnum;
class ClassMember;
class CustomAttributes;
class StreamWriter;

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

    // Reflection queries (hkClass.cpp). Member and interface counts include the
    // parent chain; member indices run from the root class's first member.
    const char* getName() const;
    const Class* getParent() const;
    int getObjectSize() const;
    void setObjectSize(int size);
    int getDescribedVersion() const;
    int getNumInterfaces() const;
    int getNumDeclaredInterfaces() const;
    bool hasVtable() const;
    int getNumMembers() const;
    int getNumDeclaredMembers() const;
    const ClassMember& getMember(int index) const;
    const ClassMember& getDeclaredMember(int index) const;
    const ClassMember* getMemberByName(const char* name) const;
    // Whether this class is `other` or one of its ancestors (compared by name).
    bool isSuperClass(const Class& other) const;
    bool hasDeclaredDefault(int index) const;
    const void* getDeclaredDefault(int index) const;
    // The value of the named custom attribute (an hkVariant), or null.
    const void* getAttribute(const char* name) const;

    // hkClass::SignatureFlags.
    static constexpr int kSignatureLocal = 1;   // leave the parent classes out
    // A CRC over everything that affects the class's data: names, types and flags of its
    // members, its enums, and the same for the classes it uses.
    std::uint32_t getSignature(int flags = 0) const;
    // This class's part of a signature (without its parents).
    void writeSignature(StreamWriter& writer) const;
    // Havok 3.0 class data keeps a "has vtable" flag where the defaults pointer is now; a
    // flagged root class gets its interface count instead.
    void upgradeVtableFlag();
    ClassMember& getDeclaredMemberForUpdate(int index);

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

// hkClassMember / hkClassEnum / hkCustomAttributes: the records an hkClass points at.
#pragma once
#include <cstdint>
#include "middleware/havok/hkString.h"

namespace hk {

struct ClassMemberTypeProperties;

// One reflected member (hkClassMember, 0x18 bytes).
class ClassMember {
public:
    // hkClassMember::Type (subset used here).
    enum Type : std::uint8_t {
        TYPE_VOID = 0, TYPE_BOOL, TYPE_CHAR, TYPE_INT8, TYPE_UINT8, TYPE_INT16, TYPE_UINT16,
        TYPE_INT32, TYPE_UINT32, TYPE_INT64, TYPE_UINT64,
        TYPE_POINTER = 20, TYPE_ENUM = 24, TYPE_STRUCT = 25, TYPE_CSTRING = 29, TYPE_ULONG = 30,
        TYPE_FLAGS = 31,
    };

    const char* getName() const { return m_name; }
    Type getType() const { return Type(m_type); }
    // Byte offset of the member in its object.
    int getOffset() const { return m_offset; }
    const Class* getClass() const;
    const Class* getStructClass() const;
    const ClassEnum* getEnumClass() const;
    int getCstyleArraySize() const;
    static const ClassMemberTypeProperties& getClassMemberTypeProperties(int type);

    // Writes an integer value to a member of the given type. Enums and flags are
    // stored in their storage type (subType); other non-integer types are ignored.
    static void setIntegerValue(int type, int subType, void* address, std::int64_t value);
    // Writes an enum member's value in its storage type.
    void setEnumValue(void* object, int value) const;
    // Bytes the member occupies in its object (-1 for types without a fixed size).
    int getSizeInBytes() const;
    // Element size of an array / pointer member (-1 for enum and flags elements).
    int getArrayMemberSize() const;
    // Class data written before c-strings were their own member type describes them as
    // pointers to char; this turns such a member into a TYPE_CSTRING one.
    void upgradeCharPointerToCString();

private:
    const char* m_name;
    const Class* m_class;
    const ClassEnum* m_enum;
    std::uint8_t m_type;
    std::uint8_t m_subtype;
    std::int16_t m_cArraySize;
    std::uint16_t m_flags;
    std::uint16_t m_offset;
    const CustomAttributes* m_attributes;
};
static_assert(sizeof(void*) != 4 || sizeof(ClassMember) == 0x18, "hkClassMember size");

// One named custom attribute and its value (an hkVariant: object + class).
struct CustomAttribute {
    const char* name;
    const void* object;
    const Class* objectClass;
};

class CustomAttributes {
public:
    const void* find(const char* name) const;

private:
    const CustomAttribute* m_attributes;
    int m_numAttributes;
};

} // namespace hk

namespace hk {
// hkCrc32StreamWriter: a stream writer that only accumulates a CRC of what it is given.
class Crc32Writer {
public:
    explicit Crc32Writer(std::uint32_t initial = 0) : m_crc(initial) {}
    int write(const void* data, int numBytes);
    std::uint32_t getCrc() const { return m_crc; }

private:
    std::uint32_t m_crc;
};
// hkVariant: an object and the class that describes it.
struct Variant {
    void* object;
    const Class* objectClass;
};

// hkClassMemberAccessor: one member of a reflected object, by address.
class ClassMemberAccessor {
public:
    ClassMemberAccessor(void* object, const ClassMember* member);
    // The named member of the variant's object; null (address and member) when the
    // class has no such member.
    ClassMemberAccessor(const Variant& variant, const char* memberName);

    // @func 0x00A7C9A8 hkClassMemberAccessor::getClassMember
    const ClassMember& getClassMember() const { return *m_member; }
    // Address of element `index` of a member made of 4-byte values (int32 / pointer
    // C arrays). NOTE: the console has two identical copies (asInt32 / asPointer).
    void* elementAddress32(int index) const;

    void* m_address = nullptr;
    const ClassMember* m_member = nullptr;
};

} // namespace hk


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
        TYPE_ENUM = 24, TYPE_STRUCT = 25, TYPE_ULONG = 30, TYPE_FLAGS = 31,
    };

    const char* getName() const { return m_name; }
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
} // namespace hk

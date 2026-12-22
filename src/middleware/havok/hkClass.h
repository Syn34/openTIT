// hkClassMember / hkClassEnum / hkCustomAttributes: the records an hkClass points at.
#pragma once
#include <cstdint>
#include "middleware/havok/hkString.h"

namespace hk {

struct ClassMemberTypeProperties;
class StreamWriter;

// hkClassEnum: a named list of (value, name) pairs.
class ClassEnum {
public:
    struct Item {
        int value;
        const char* name;
    };
    ClassEnum(const char* name, const Item* items, int numItems) : m_name(name), m_items(items), m_numItems(numItems) {}

    const char* getName() const { return m_name; }
    int getNumItems() const { return m_numItems; }
    const Item& getItem(int index) const { return m_items[index]; }
    void writeSignature(StreamWriter& writer) const;

private:
    const char* m_name;
    const Item* m_items;
    int m_numItems;
    const CustomAttributes* m_attributes = nullptr;
    std::uint32_t m_flags = 0;
};

// One reflected member (hkClassMember, 0x18 bytes).
class ClassMember {
public:
    // hkClassMember::Type (subset used here).
    enum Type : std::uint8_t {
        TYPE_VOID = 0, TYPE_BOOL, TYPE_CHAR, TYPE_INT8, TYPE_UINT8, TYPE_INT16, TYPE_UINT16,
        TYPE_INT32, TYPE_UINT32, TYPE_INT64, TYPE_UINT64, TYPE_REAL,
        TYPE_VECTOR4, TYPE_QUATERNION, TYPE_MATRIX3, TYPE_ROTATION, TYPE_QSTRANSFORM, TYPE_MATRIX4,
        TYPE_TRANSFORM, TYPE_ZERO, TYPE_POINTER, TYPE_FUNCTIONPOINTER, TYPE_ARRAY, TYPE_INPLACEARRAY,
        TYPE_ENUM, TYPE_STRUCT, TYPE_SIMPLEARRAY, TYPE_HOMOGENEOUSARRAY, TYPE_VARIANT, TYPE_CSTRING,
        TYPE_ULONG, TYPE_FLAGS, TYPE_HALF, TYPE_STRINGPTR, TYPE_RELARRAY, TYPE_MAX,
    };
    // hkClassMember::FlagValues.
    enum Flag : std::uint16_t {
        DEPRECATED_SIZE_8 = 8, DEPRECATED_ENUM_8 = 8, DEPRECATED_SIZE_16 = 16, DEPRECATED_ENUM_16 = 16,
        DEPRECATED_SIZE_32 = 32, DEPRECATED_ENUM_32 = 32,
        ALIGN_8 = 128, ALIGN_16 = 256, NOT_OWNED = 512, SERIALIZE_IGNORED = 1024,
    };

    ClassMember() = default;
    // The member described by the generated reflection tables.
    ClassMember(const char* name, const Class* klass, const ClassEnum* enumClass, Type type, Type subType,
                int cArraySize, int flags, int offset)
        : m_name(name), m_class(klass), m_enum(enumClass), m_type(type), m_subtype(subType),
          m_cArraySize(std::int16_t(cArraySize)), m_flags(std::uint16_t(flags)), m_offset(std::uint16_t(offset))
    {
    }

    const char* getName() const { return m_name; }
    Type getType() const { return Type(m_type); }
    Type getSubType() const { return Type(m_subtype); }
    // Byte offset of the member in its object.
    int getOffset() const { return m_offset; }
    void setOffset(int offset);
    int getFlags() const { return m_flags; }
    // The value of the named custom attribute (an hkVariant), or null.
    const void* getAttribute(const char* name) const;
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
    // Alignment of the member in its object on the console, with the alignment flags
    // applied; a struct is aligned as its most strictly aligned member.
    int getAlignment() const;
    // The minimum alignment the ALIGN_8 / ALIGN_16 flags ask for (0 without them).
    int getAlignmentFromFlags() const;
    // Feeds the member's description (with those of the classes and enums it uses) to a
    // class signature.
    void writeSignature(StreamWriter& writer) const;
    // Old class data marks members left out of serialisation with the type "zero" and
    // gives an enum's storage size by flags; this turns both into their current form.
    void upgradeZeroTypeAndEnumFlags();
    // Overrides the element type (a fix-up for one class of the first packfile version).
    void setSubType(Type type) { m_subtype = type; }
    // Class data written before c-strings were their own member type describes them as
    // pointers to char; this turns such a member into a TYPE_CSTRING one.
    void upgradeCharPointerToCString();

private:
    const char* m_name = nullptr;
    const Class* m_class = nullptr;
    const ClassEnum* m_enum = nullptr;
    std::uint8_t m_type = TYPE_VOID;
    std::uint8_t m_subtype = TYPE_VOID;
    std::int16_t m_cArraySize = 0;
    std::uint16_t m_flags = 0;
    std::uint16_t m_offset = 0;
    const CustomAttributes* m_attributes = nullptr;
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


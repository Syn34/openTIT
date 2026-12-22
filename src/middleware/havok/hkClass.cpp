// hkClass / hkClassMember reflection queries.
#include <algorithm>
#include <cstring>
#include "middleware/havok/hkClass.h"
#include "middleware/havok/hkOstream.h"
#include "middleware/havok/hkStaticInit.h"
#include "middleware/havok/hkStaticState.h"

namespace hk {

namespace {
// Shared default storage for members whose declared default is "all zero".
alignas(16) const std::uint8_t kZeroDefault[64] = {};

constexpr int kNoDefault = -1;
constexpr int kZeroDefaultOffset = -2;

// The class in the parent chain that declares the member with the given global
// index, and the index within that class's declared members.
const Class* findDeclaringClass(const Class* cls, int& index)
{
    index = index - cls->getNumMembers() + cls->getNumDeclaredMembers();
    while (index < 0) {
        cls = cls->getParent();
        if (!cls)
            return nullptr;
        index += cls->getNumDeclaredMembers();
    }
    return cls;
}
} // namespace

// @func 0x007D53AC hkClass::getName
const char* Class::getName() const { return m_name; }

// NOTE: two identical copies; one may be another class's +4 getter.
// @func 0x007D53B4 hkClass::getParent
// @func 0x007D53BC hkClass::getParent
const Class* Class::getParent() const { return m_parent; }

// @func 0x007D5B00 hkClass::isSuperClass
bool Class::isSuperClass(const Class& other) const
{
    for (const Class* c = &other; c; c = c->m_parent)
        if (std::strcmp(c->m_name, m_name) == 0)
            return true;
    return false;
}

// @func 0x007D54E8 hkClass::getObjectSize
int Class::getObjectSize() const { return m_objectSize; }

// @func 0x007D54F4 hkClass::setObjectSize
void Class::setObjectSize(int size) { m_objectSize = size; }

// @func 0x007D54FC hkClass::getDescribedVersion
int Class::getDescribedVersion() const { return m_describedVersion; }

// @func 0x007D53C8 hkClass::getNumInterfaces
int Class::getNumInterfaces() const
{
    int count = 0;
    for (const Class* c = this; c; c = c->m_parent)
        count += c->m_numImplementedInterfaces;
    return count;
}

// @func 0x007D53F8 hkClass::getNumDeclaredInterfaces
int Class::getNumDeclaredInterfaces() const { return m_numImplementedInterfaces; }

// A class has a vtable when its root class implements an interface.
// @func 0x007D5A7C hkClass::hasVtable
bool Class::hasVtable() const
{
    const Class* root = this;
    while (root->m_parent)
        root = root->m_parent;
    return root->m_numImplementedInterfaces != 0;
}

// @func 0x007D5410 hkClass::getNumMembers
int Class::getNumMembers() const
{
    int count = 0;
    for (const Class* c = this; c; c = c->m_parent)
        count += c->m_numDeclaredMembers;
    return count;
}

// @func 0x007D54C0 hkClass::getNumDeclaredMembers
int Class::getNumDeclaredMembers() const { return m_numDeclaredMembers; }

// NOTE: const and non-const copies.
// @func 0x007D5440 hkClass::getMember
// @func 0x007D5CE0 hkClass::getMember
const ClassMember& Class::getMember(int index) const
{
    const Class* owner = findDeclaringClass(this, index);
    if (!owner) // out of range: the original falls back to the first declared member
        return m_declaredMembers[0];
    return owner->m_declaredMembers[index];
}

// @func 0x007D54CC hkClass::getDeclaredMember
const ClassMember& Class::getDeclaredMember(int index) const { return m_declaredMembers[index]; }

// @func 0x007D5BB0 hkClass::getMemberByName
const ClassMember* Class::getMemberByName(const char* name) const
{
    int numMembers = getNumMembers();
    for (int i = 0; i < numMembers; ++i) {
        const ClassMember& member = getMember(i);
        if (String::strCmp(member.getName(), name) == 0)
            return &member;
    }
    return nullptr;
}

// m_defaults is a table of byte offsets into the class's default block, one per
// declared member: -1 means no default, -2 means "all zero".
// @func 0x007D5508 hkClass::hasDeclaredDefault
bool Class::hasDeclaredDefault(int index) const
{
    if (!m_defaults)
        return false;
    int offset = static_cast<const int*>(m_defaults)[index];
    return offset >= 0 || offset == kZeroDefaultOffset;
}

// @func 0x007D5560 hkClass::getDeclaredDefault
const void* Class::getDeclaredDefault(int index) const
{
    if (!m_defaults)
        return nullptr;
    int offset = static_cast<const int*>(m_defaults)[index];
    if (offset >= 0)
        return static_cast<const std::uint8_t*>(m_defaults) + offset;
    return offset == kZeroDefaultOffset ? kZeroDefault : nullptr;
}

// @func 0x007D56A0 hkClass::getAttribute
const void* Class::getAttribute(const char* name) const
{
    return m_attributes ? m_attributes->find(name) : nullptr;
}

// @func 0x007D6358 hkCustomAttributes::getAttribute (the member type table's static initialiser follows it)
const void* CustomAttributes::find(const char* name) const
{
    for (int i = 0; i < m_numAttributes; ++i) {
        if (String::strCmp(m_attributes[i].name, name) == 0)
            return &m_attributes[i].object;
    }
    return nullptr;
}

const void* ClassMember::getAttribute(const char* name) const
{
    return m_attributes ? m_attributes->find(name) : nullptr;
}

// @func 0x007D6334 hkClassMember::getClass
const Class* ClassMember::getClass() const { return m_class; }

// @func 0x007D633C hkClassMember::getStructClass
const Class* ClassMember::getStructClass() const { return m_class; }

// @func 0x007D6344 hkClassMember::getEnumClass
const ClassEnum* ClassMember::getEnumClass() const { return m_enum; }

// @func 0x007D634C hkClassMember::getCstyleArraySize
int ClassMember::getCstyleArraySize() const { return m_cArraySize; }

// @func 0x007D6318 hkClassMember::getClassMemberTypeProperties
const ClassMemberTypeProperties& ClassMember::getClassMemberTypeProperties(int type)
{
    return classMemberTypeProperties(type);
}

// @func 0x007D6F88 hkClassMember::setIntegerValue (enum/flags storage writer)
void ClassMember::setIntegerValue(int type, int subType, void* address, std::int64_t value)
{
    if (type == TYPE_ENUM || type == TYPE_FLAGS)
        type = subType;
    switch (type) {
    case TYPE_BOOL:
        *static_cast<std::uint8_t*>(address) = value != 0;
        break;
    case TYPE_CHAR: case TYPE_INT8: case TYPE_UINT8:
        *static_cast<std::uint8_t*>(address) = static_cast<std::uint8_t>(value);
        break;
    case TYPE_INT16: case TYPE_UINT16:
        *static_cast<std::uint16_t*>(address) = static_cast<std::uint16_t>(value);
        break;
    case TYPE_INT32: case TYPE_UINT32: case TYPE_ULONG:
        *static_cast<std::uint32_t*>(address) = static_cast<std::uint32_t>(value);
        break;
    case TYPE_INT64: case TYPE_UINT64:
        *static_cast<std::uint64_t*>(address) = static_cast<std::uint64_t>(value);
        break;
    default:
        break;
    }
}

// @func 0x007D6830 hkClassMember::setEnumValue
void ClassMember::setEnumValue(void* object, int value) const
{
    setIntegerValue(m_type, m_subtype, object, value);
}

// Plain types take their table size, enums and flags the size of their storage type,
// embedded structs the class size; each multiplied by the C-style array length.
// @func 0x007D6864 hkClassMember::getSizeInBytes
int ClassMember::getSizeInBytes() const
{
    constexpr std::uint64_t kFixedSizeTypes = 0x77C77FFFEull;   // one bit per hkClassMember::Type
    const int count = m_cArraySize != 0 ? m_cArraySize : 1;
    if (m_type > 34)
        return -1;
    const std::uint64_t bit = std::uint64_t(1) << m_type;
    if (bit & kFixedSizeTypes)
        return count * classMemberTypeProperties(m_type).size;
    if (m_type == TYPE_ENUM || m_type == TYPE_FLAGS)
        return count * classMemberTypeProperties(m_subtype).size;
    if (m_type == TYPE_STRUCT)
        return count * m_class->getObjectSize();
    return -1;
}

// @func 0x00A7CB6C hkVersionUtil member fix-up (char pointer -> c-string)
void ClassMember::upgradeCharPointerToCString()
{
    if (m_type == TYPE_POINTER && m_subtype == TYPE_CHAR) {
        m_type = TYPE_CSTRING;
        m_subtype = TYPE_VOID;
    }
}

// @func 0x007D69E4 hkClassMember::getArrayMemberSize
int ClassMember::getArrayMemberSize() const
{
    if (m_subtype == TYPE_ENUM || m_subtype == TYPE_FLAGS)
        return -1;
    if (m_subtype == TYPE_STRUCT)
        return m_class->getObjectSize();
    return classMemberTypeProperties(m_subtype).size;
}

// Running CRC-32 (reflected, polynomial 0xEDB88320, no final inversion) used to
// build class signatures; the writer keeps the CRC in its third word.
// @func 0x007D55A8 hkCrc32StreamWriter::write
int Crc32StreamWriter::write(const void* data, int numBytes)
{
    const std::uint8_t* bytes = static_cast<const std::uint8_t*>(data);
    std::uint32_t crc = m_crc;
    for (int i = 0; i < numBytes; ++i) {
        std::uint32_t x = (crc ^ bytes[i]) & 0xFF;
        for (int bit = 0; bit < 8; ++bit)
            x = (x & 1) ? (x >> 1) ^ 0xEDB88320u : x >> 1;
        crc = x ^ (crc >> 8);
    }
    m_crc = crc;
    return numBytes;
}

// @func 0x00A7C9B0 hkClassMemberAccessor::hkClassMemberAccessor
ClassMemberAccessor::ClassMemberAccessor(void* object, const ClassMember* member)
    : m_address(static_cast<std::uint8_t*>(object) + member->getOffset()), m_member(member)
{
}

// @func 0x00A7C9C4 hkClassMemberAccessor::hkClassMemberAccessor (by name)
ClassMemberAccessor::ClassMemberAccessor(const Variant& variant, const char* memberName)
    : m_member(variant.objectClass->getMemberByName(memberName))
{
    if (m_member)
        m_address = static_cast<std::uint8_t*>(variant.object) + m_member->getOffset();
}

// @func 0x00A7C980 hkClassMemberAccessor::asInt32 (element address)
// @func 0x00A7C994 hkClassMemberAccessor::asPointer (element address)
void* ClassMemberAccessor::elementAddress32(int index) const
{
    return static_cast<std::uint8_t*>(m_address) + 4 * index;
}

// --- member layout -----------------------------------------------------------------------

// @func 0x008062C8 hkClassMember::setOffset
void ClassMember::setOffset(int offset) { m_offset = std::uint16_t(offset); }

int ClassMember::getAlignmentFromFlags() const
{
    if (m_flags & ALIGN_16)
        return 16;
    return (m_flags & ALIGN_8) ? 8 : 0;
}

// @func 0x007D6A58 hkClassMember::getAlignment
int ClassMember::getAlignment() const
{
    const int type = (m_type == TYPE_ENUM || m_type == TYPE_FLAGS) ? m_subtype : m_type;
    int align = 1;
    if (type == TYPE_STRUCT) {
        for (int i = 0; i < m_class->getNumMembers(); ++i)
            align = std::max(align, m_class->getMember(i).getAlignment());
    } else {
        align = classMemberTypeProperties(type).align;
    }
    return std::max(align, getAlignmentFromFlags());
}

// --- signatures --------------------------------------------------------------------------

namespace {
// Signature data is little endian whatever the machine.
bool signatureNeedsSwap() { return HostLayoutRules.littleEndian == 0; }
} // namespace

// @func 0x007D61F8 hkClassEnum::writeSignature
void ClassEnum::writeSignature(StreamWriter& writer) const
{
    OArchive out(&writer, signatureNeedsSwap());
    writer.write(m_name, String::strLen(m_name));
    for (int i = 0; i < m_numItems; ++i) {
        writer.write(m_items[i].name, String::strLen(m_items[i].name));
        out.write32(std::uint32_t(m_items[i].value));
    }
    out.write32(std::uint32_t(m_numItems));
}

// Members left out of serialisation count as the type "zero" of their real type, and the
// storage type of an enum as a size flag, so that classes keep the signature they had in
// the older class format.
void ClassMember::writeSignature(StreamWriter& writer) const
{
    int type = m_type;
    int subType = m_subtype;
    int flags = m_flags;
    int ignoredSubType = 0;
    if (type == TYPE_ENUM || type == TYPE_FLAGS) {
        flags ^= getClassMemberTypeProperties(subType).size << 3;
        subType = TYPE_VOID;
    }
    if (flags & SERIALIZE_IGNORED) {
        ignoredSubType = subType;
        flags ^= SERIALIZE_IGNORED;
        subType = type;
        type = TYPE_ZERO;
    }
    if (m_class && m_type != TYPE_POINTER && m_subtype != TYPE_POINTER)
        for (const Class* c = getStructClass(); c; c = c->getParent())
            c->writeSignature(writer);
    if (m_enum)
        getEnumClass()->writeSignature(writer);

    OArchive out(&writer, signatureNeedsSwap());
    writer.write(m_name, String::strLen(m_name));
    out.write16(std::uint16_t(type));
    out.write16(std::uint16_t(subType));
    if (ignoredSubType != 0)
        out.write16(std::uint16_t(ignoredSubType));
    out.write16(std::uint16_t(m_cArraySize));
    out.write16(std::uint16_t(flags));
}

// @func 0x007D5778 hkClass::writeSignature
void Class::writeSignature(StreamWriter& writer) const
{
    OArchive out(&writer, signatureNeedsSwap());
    out.write32(std::uint32_t(m_numImplementedInterfaces));
    for (int i = 0; i < m_numDeclaredEnums; ++i)
        m_declaredEnums[i].writeSignature(writer);
    out.write32(std::uint32_t(m_numDeclaredEnums));
    for (int i = 0; i < m_numDeclaredMembers; ++i)
        m_declaredMembers[i].writeSignature(writer);
    out.write32(std::uint32_t(m_numDeclaredMembers));
}

// @func 0x007D5EA8 hkClass::getSignature
std::uint32_t Class::getSignature(int flags) const
{
    Crc32StreamWriter writer(0xFFFFFFFFu);
    for (const Class* c = this; c; c = c->m_parent) {
        c->writeSignature(writer);
        if (flags & kSignatureLocal)
            break;
    }
    return ~writer.getCrc();
}

// --- fix-ups for old class data (used by hkVersionUtil) -----------------------------------

// @func 0x00A7CA30 hkVersionUtil member fix-up (zero type, enum size flags)
void ClassMember::upgradeZeroTypeAndEnumFlags()
{
    if (m_type == TYPE_ZERO) {
        m_type = m_subtype;
        m_subtype = TYPE_VOID;
        m_flags |= SERIALIZE_IGNORED;
    }
    if (m_type != TYPE_ENUM && m_type != TYPE_FLAGS)
        return;
    constexpr struct {
        Flag flag;
        Type storage;
    } kSizes[] = {{DEPRECATED_SIZE_8, TYPE_UINT8}, {DEPRECATED_SIZE_16, TYPE_UINT16}, {DEPRECATED_SIZE_32, TYPE_UINT32}};
    for (const auto& size : kSizes) {
        if (m_flags & size.flag) {
            m_subtype = size.storage;
            m_flags = std::uint16_t(m_flags & ~size.flag);
        }
    }
}

void Class::upgradeVtableFlag()
{
    const bool hasVtableFlag = *reinterpret_cast<const std::uint8_t*>(&m_defaults) != 0;
    if (!m_parent && hasVtableFlag)
        ++m_numImplementedInterfaces;
    m_defaults = nullptr;
}

// The records in read-only class data are described as const; updating is only meant for
// class data loaded from a file.
ClassMember& Class::getDeclaredMemberForUpdate(int index)
{
    return const_cast<ClassMember&>(m_declaredMembers[index]);
}

} // namespace hk

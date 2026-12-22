// hkBinaryTagfileReader; see hkBinaryTagfileReader.h.
#include "middleware/havok/hkBinaryTagfileReader.h"

#include <cstdio>
#include <cstring>

namespace hk {

namespace {

using TM = TypeManager;

// Real tuples of these sizes are stored as vectors, not as arrays of reals.
bool isVec(const data::Type* type)
{
    if (type->subType != TM::Tuple || type->parent->subType != TM::Real)
        return false;
    const int size = type->getTupleSize();
    return size == 4 || size == 8 || size == 12 || size == 16;
}

// More elements than this only occur in damaged files.
constexpr int kMaxCount = 1 << 24;
constexpr int kNullStringIndex = 1;

} // namespace

// ---------------------------------------------------------------------------
// Primitives

void BinaryTagfileReader::readRaw(void* to, int numBytes)
{
    if (m_ok && m_archive.readRaw(to, numBytes) == numBytes)
        return;
    m_ok = false;
    std::memset(to, 0, std::size_t(numBytes));
}

std::int64_t BinaryTagfileReader::readInt64()
{
    std::uint8_t byte;
    readRaw(&byte, 1);
    const bool negative = byte & 1;
    std::uint64_t value = (byte >> 1) & 0x3F;
    for (int shift = 6; (byte & 0x80) && shift < 64; shift += 7) {
        readRaw(&byte, 1);
        value |= std::uint64_t(byte & 0x7F) << shift;
    }
    return negative ? -std::int64_t(value) : std::int64_t(value);
}

int BinaryTagfileReader::readCount()
{
    const int count = readInt();
    if (count >= 0 && count <= kMaxCount)
        return count;
    m_ok = false;
    return 0;
}

float BinaryTagfileReader::readReal()
{
    std::uint8_t bytes[4];
    readRaw(bytes, 4);
    const std::uint32_t bits = std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8 |
                               std::uint32_t(bytes[2]) << 16 | std::uint32_t(bytes[3]) << 24;
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

// The view stays valid until the next string is read.
std::string_view BinaryTagfileReader::readString(bool& isNull)
{
    const int length = readInt();
    isNull = false;
    if (length > 0) {
        if (length > kMaxCount) {
            m_ok = false;
            return {};
        }
        std::string text(std::size_t(length), '\0');
        readRaw(text.data(), length);
        m_strings.push_back(std::move(text));
        return m_strings.back();
    }
    if (std::size_t(-std::int64_t(length)) >= m_strings.size()) {
        m_ok = false;
        return {};
    }
    isNull = -length == kNullStringIndex;
    return m_strings[std::size_t(-length)];
}

std::vector<bool> BinaryTagfileReader::readBitField(int numBits)
{
    std::vector<bool> bits(std::size_t(numBits), false);
    std::uint8_t byte = 0;
    for (int i = 0; i < numBits; ++i) {
        if (i % 8 == 0)
            readRaw(&byte, 1);
        bits[std::size_t(i)] = (byte >> (i % 8)) & 1;
    }
    return bits;
}

const data::ClassDict* BinaryTagfileReader::readClassIndex()
{
    const int index = readInt();
    if (index >= 0 && std::size_t(index) < m_classes.size())
        return m_classes[std::size_t(index)];
    m_ok = false;
    return nullptr;
}

// ---------------------------------------------------------------------------
// References

void BinaryTagfileReader::store(const Reference& to, data::ObjectImpl* object)
{
    if (to.array)
        to.array->setObject(to.index, object);
    else
        to.object->setObject(to.member, object);
}

BinaryTagfileReader::~BinaryTagfileReader()
{
    for (const auto& waiting : m_pending)
        if (waiting.second.array)
            waiting.second.array->removeReference();
}

void BinaryTagfileReader::rememberObject(data::ObjectDict* object)
{
    const int index = int(m_objects.size());
    m_objects.push_back(object);
    const auto waiting = m_pending.equal_range(index);
    for (auto it = waiting.first; it != waiting.second; ++it) {
        store(it->second, object);
        if (it->second.array)
            it->second.array->removeReference();
    }
    m_pending.erase(waiting.first, waiting.second);
}

bool BinaryTagfileReader::readReference(const Reference& to)
{
    if (m_version <= 1) {
        bool ok = true;
        data::ObjectDict* object = readObject(readInt(), ok);
        if (!ok)
            return false;
        store(to, object);
        return true;
    }
    const int index = readInt();
    if (index < 0)
        return false;
    if (std::size_t(index) < m_objects.size()) {
        store(to, m_objects[std::size_t(index)]);
    } else {
        m_pending.emplace(index, to);
        // The array may be a passing view of a tuple.
        if (to.array)
            to.array->addReference();
    }
    return m_ok;
}

// ---------------------------------------------------------------------------
// Arrays

// The elements' members one after the other: for each stored member its values in all
// the elements.
bool BinaryTagfileReader::readStructArray(data::ArrayImpl& array, int count)
{
    const data::ClassDict* cls = array.getClass();
    if (!cls)
        return false;
    const int numMembers = cls->getNumMembers();
    const std::vector<bool> stored = readBitField(numMembers);
    for (int m = 0; m < numMembers && m_ok; ++m) {
        if (!stored[std::size_t(m)])
            continue;
        data::MemberInfo info;
        cls->getMemberInfo(m, info);
        data::ArrayImpl* column = array.getMemberArray(cls->getMemberHandle(m)->nameString);
        if (!column)
            return false;
        column->addReference();
        bool ok = true;
        if (info.type->subType == TM::Tuple && !isVec(info.type)) {
            for (int i = 0; i < count && ok; ++i) {
                data::ArrayImpl* tuple = column->asArray(i);
                ok = tuple != nullptr;
                if (ok) {
                    tuple->addReference();
                    ok = readArray(*tuple, info.type->parent, info.type->getTupleSize());
                    tuple->removeReference();
                }
            }
        } else {
            ok = readArray(*column, info.type, count);
        }
        column->removeReference();
        if (!ok)
            return false;
    }
    return m_ok;
}

// @func 0x00832218 hkBinaryTagfileReader readArray (recursive)
bool BinaryTagfileReader::readArray(data::ArrayImpl& array, const Type* elementType, int count)
{
    switch (elementType->subType) {
    case TM::Byte:
        for (int i = 0; i < count && m_ok; ++i) {
            std::uint8_t value;
            readRaw(&value, 1);
            array.setInt(i, value);
        }
        return m_ok;
    case TM::Real:
        for (int i = 0; i < count && m_ok; ++i)
            array.setReal(i, readReal());
        return m_ok;
    case TM::Int:
        // The integer size (4 or 8 bytes) only says how to keep them; all are packed.
        if (m_version > 2)
            readInt();
        for (int i = 0; i < count && m_ok; ++i)
            array.setInt64(i, readInt64());
        return m_ok;
    case TM::CString:
        for (int i = 0; i < count && m_ok; ++i) {
            bool isNull;
            const std::string text(readString(isNull));
            array.setString(i, isNull ? nullptr : text.c_str());
        }
        return m_ok;
    case TM::Class:
        return readStructArray(array, count);
    case TM::Pointer:
        for (int i = 0; i < count; ++i)
            if (!readReference({nullptr, nullptr, &array, i}))
                return false;
        return true;
    case TM::Array:
        for (int i = 0; i < count && m_ok; ++i) {
            const int size = readCount();
            data::ArrayImpl* inner = array.asArray(i);
            if (!m_ok || !inner)
                return false;
            inner->addReference();
            inner->setSize(size);
            const bool ok = readArray(*inner, elementType->parent, size);
            inner->removeReference();
            if (!ok)
                return false;
        }
        return m_ok;
    case TM::Tuple: {
        // NOTE: as on the console, only vectors can be the elements of an array.
        if (!isVec(elementType))
            return false;
        const int size = elementType->getTupleSize();
        // 4-vectors may leave out their last component.
        const int stored = size == 4 ? readInt() : size;
        if (stored < 0 || stored > size)
            return false;
        for (int i = 0; i < count && m_ok; ++i) {
            float values[16] = {};
            for (int c = 0; c < stored; ++c)
                values[c] = readReal();
            array.setVec(i, values);
        }
        return m_ok;
    }
    default:
        return false;
    }
}

// ---------------------------------------------------------------------------
// Objects

bool BinaryTagfileReader::readMember(data::ObjectImpl& object, const data::ClassDict& cls, int memberIndex)
{
    data::MemberInfo info;
    cls.getMemberInfo(memberIndex, info);
    const data::MemberDecl* member = cls.getMemberHandle(memberIndex);
    switch (info.type->subType) {
    case TM::Byte: {
        std::uint8_t value;
        readRaw(&value, 1);
        object.setInt(member, value);
        return m_ok;
    }
    case TM::Real:
        object.setReal(member, readReal());
        return m_ok;
    case TM::Int:
        object.setInt64(member, readInt64());
        return m_ok;
    case TM::CString: {
        bool isNull;
        const std::string text(readString(isNull));
        object.setString(member, isNull ? nullptr : text.c_str());
        return m_ok;
    }
    case TM::Pointer:
        return readReference({&object, member, nullptr, 0});
    case TM::Class: {
        // An embedded object; its class is known from version 2 on.
        bool ok = true;
        data::ObjectDict* embedded = nullptr;
        if (m_version <= 1) {
            embedded = readObject(readInt(), ok);
        } else if (const data::ClassDict* embeddedClass = m_world.findClass(info.type->getTypeName())) {
            embedded = m_world.newObject(embeddedClass, false);
            ok = readMembers(*embedded, *embeddedClass);
        } else {
            ok = false;
        }
        object.setObject(member, embedded);
        return ok && m_ok;
    }
    case TM::Tuple:
        if (isVec(info.type)) {
            float values[16];
            const int size = info.type->getTupleSize();
            for (int c = 0; c < size; ++c)
                values[c] = readReal();
            object.setVec(member, values, size);
            return m_ok;
        } else {
            data::ArrayImpl* array = m_world.newArray(object, member, info);
            if (!array)
                return false;
            const int size = info.type->getTupleSize();
            array->setSize(size);
            return readArray(*array, info.type->parent, size);
        }
    case TM::Array: {
        const int size = readCount();
        const Type* terminal = info.type->findTerminal();
        if (terminal->subType == TM::Class && !terminal->getTypeName() && info.type->parent == terminal) {
            // The member leaves the class of its structs open; the file names it here.
            const data::ClassDict* elementClass = readClassIndex();
            if (!elementClass)
                return false;
            TM& types = m_world.typeManager();
            info.type = types.makeArray(types.addClass(elementClass->getName()));
        }
        data::ArrayImpl* array = m_ok ? m_world.newArray(object, member, info) : nullptr;
        if (!array)
            return false;
        array->setSize(size);
        return readArray(*array, info.type->parent, size);
    }
    default:
        return false;
    }
}

bool BinaryTagfileReader::readMembers(data::ObjectImpl& object, const data::ClassDict& cls)
{
    const std::vector<bool> stored = readBitField(cls.getNumMembers());
    for (std::size_t m = 0; m < stored.size(); ++m)
        if (stored[m] && (!m_ok || !readMember(object, cls, int(m))))
            return false;
    return m_ok;
}

// @func 0x0082AB90 hkBinaryTagfileReader readObject (recursive)
data::ObjectDict* BinaryTagfileReader::readObject(int tag, bool& ok)
{
    ok = false;
    switch (tag) {
    case kTagNull:
        ok = m_ok;
        return nullptr;
    case kTagBackReference: {
        const int index = readInt();
        if (index < 0 || std::size_t(index) >= m_objects.size())
            return nullptr;
        ok = m_ok;
        return m_objects[std::size_t(index)];
    }
    case kTagObject:
    case kTagRememberedObject: {
        const data::ClassDict* cls = readClassIndex();
        if (!cls)
            return nullptr;
        data::ObjectDict* object = m_world.newObject(cls, false);
        // Before the members are read, so they can refer back to it.
        if (tag == kTagRememberedObject)
            rememberObject(object);
        ok = readMembers(*object, *cls);
        return object;
    }
    default:
        std::fprintf(stderr, "corrupt file\n");
        return nullptr;
    }
}

// ---------------------------------------------------------------------------
// The file

bool BinaryTagfileReader::readFileInfo()
{
    m_version = readInt();
    switch (m_version) {
    case 0:
        return m_ok;
    case 1: {
        // The string table that comes with the reader, by its own version.
        if (readInt() != 1)
            return false;
        m_strings.assign({"", ""});
        m_strings.insert(m_strings.end(), kVersion1Strings, kVersion1Strings + kNumVersion1Strings);
        return m_ok;
    }
    case 2:
    case 3:
        m_objects.push_back(nullptr); // object 0 is null
        return m_ok;
    default:
        std::fprintf(stderr, "Unrecognised tagfile version %d\n", m_version);
        return false;
    }
}

bool BinaryTagfileReader::readClass()
{
    bool isNull;
    const std::string name(readString(isNull));
    data::ClassCinfo cinfo;
    cinfo.name = name.c_str();
    cinfo.version = readInt();
    const data::ClassDict* parent = readClassIndex();
    cinfo.parent = parent ? parent->getName() : nullptr;
    const int numMembers = readCount();

    std::vector<std::string> memberNames;
    std::vector<const Type*> memberTypes;
    for (int i = 0; i < numMembers; ++i) {
        memberNames.emplace_back(readString(isNull));
        const int legacyType = readInt();
        const int tupleSize = (legacyType & TM::LEGACY_TUPLE) ? readCount() : 0;
        std::string className;
        bool hasClass = false;
        const int basicType = legacyType & TM::LEGACY_BASIC_MASK;
        if (basicType == TM::LEGACY_OBJECT || basicType == TM::LEGACY_STRUCT) {
            className = readString(isNull);
            hasClass = !isNull;
        }
        const Type* type = m_ok ? m_world.typeManager().getType(legacyType, hasClass ? className.c_str() : nullptr,
                                                                tupleSize)
                                : nullptr;
        if (!type)
            return false;
        memberTypes.push_back(type);
    }
    for (std::size_t i = 0; i < memberNames.size(); ++i)
        cinfo.members.push_back({memberNames[i].c_str(), memberTypes[i], nullptr});
    if (!m_ok || name.empty() || !cinfo.hasUniqueMemberNames(m_world))
        return false;
    m_classes.push_back(m_world.newClass(cinfo));
    return m_classes.back() != nullptr;
}

data::ObjectDict* BinaryTagfileReader::readFile()
{
    std::uint8_t magic[8];
    readRaw(magic, 8);
    const auto word = [&](int at) {
        return std::uint32_t(magic[at]) | std::uint32_t(magic[at + 1]) << 8 | std::uint32_t(magic[at + 2]) << 16 |
               std::uint32_t(magic[at + 3]) << 24;
    };
    if (!m_ok || word(0) != kMagic0 || word(4) != kMagic1) {
        std::fprintf(stderr, "This does not look like a binary tagfile (magic number mismatch)\n");
        return nullptr;
    }
    while (m_ok) {
        const int tag = readInt();
        switch (tag) {
        case kTagFileInfo:
            if (!readFileInfo())
                return nullptr;
            break;
        case kTagClass:
            if (!readClass())
                return nullptr;
            break;
        case kTagObject:
        case kTagRememberedObject:
        case kTagNull: {
            bool ok = true;
            data::ObjectDict* object = readObject(tag, ok);
            if (!ok)
                return nullptr;
            if (m_version <= 1)
                return object; // the one object everything else is in
            break;
        }
        case kTagEndOfFile:
            return m_ok && m_objects.size() > 1 ? m_objects[1] : nullptr;
        default:
            return nullptr;
        }
    }
    return nullptr;
}

// @func 0x00835328 hkBinaryTagfileReader::read
data::ObjectDict* BinaryTagfileReader::read(StreamReader* stream, data::WorldDict& world)
{
    return BinaryTagfileReader(stream, world).readFile();
}

} // namespace hk

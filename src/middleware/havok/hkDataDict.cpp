// Tagfile data-world dictionary implementation; see hkDataDict.h.
#include "middleware/havok/hkDataDict.h"

#include "middleware/havok/hkDataArray.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkCachedHashMap.h"
#include "middleware/havok/hkString.h"
#include "middleware/havok/hkBaseSystem.h"

#include <cstdio>
#include <cstring>

namespace hk::data {

namespace {
constexpr int kSuccess = 0;

void fillStorage(Storage& out, StorageType type, void* data, int size, int stride)
{
    out.type = type;
    out.tupleCount = 1;
    out.data = data;
    out.size = size;
    out.stride = stride;
}

// The id a member name is stored under (see ClassDict::ClassDict).
std::uint32_t memberId(const char* name) { return std::uint32_t(hk::CachedStringMap::hash(name)); }
} // namespace

// --- classes -------------------------------------------------------------------------

// @func 0x00810678 hkDataClassDict::getNumMembers
int ClassDict::getNumMembers() const
{
    int count = 0;
    for (const ClassDict* cls = this; cls; cls = cls->m_parent)
        count += cls->m_numMembers;
    return count;
}

// @func 0x00810B1C hkDataClassDict::getDeclaredMemberInfo
void ClassDict::getDeclaredMemberInfo(int index, MemberInfo& infoOut) const
{
    const MemberDecl& decl = m_members[index];
    infoOut.name = decl.name;
    infoOut.owner = this;
    infoOut.type = decl.type;
    infoOut.defaultValue = decl.defaultValue;
}

// @func 0x0084CE88 hkDataClass::getAllDeclaredMemberInfo
void ClassDict::getAllDeclaredMemberInfo(OutRange<MemberInfo> out) const
{
    for (int i = 0; i < getNumDeclaredMembers() && i < out.size; ++i)
        getDeclaredMemberInfo(i, out.data[i]);
}

// Walk from the most derived class towards the base: the index lands in the first
// class whose members cover it once the members after it are discounted.
// @func 0x008109C0 hkDataClassDict::getMemberInfo
void ClassDict::getMemberInfo(int index, MemberInfo& infoOut) const
{
    int local = index - getNumMembers();
    for (const ClassDict* cls = this; cls; cls = cls->m_parent) {
        local += cls->m_numMembers;
        if (local >= 0) {
            cls->getDeclaredMemberInfo(local, infoOut);
            return;
        }
    }
}

// @func 0x00810920 hkDataClassDict::getAllMemberInfo
void ClassDict::getAllMemberInfo(OutRange<MemberInfo> out) const
{
    MemberInfo* end = out.data + out.size;
    for (const ClassDict* cls = this; cls; cls = cls->m_parent) {
        end -= cls->m_numMembers;
        for (int i = 0; i < cls->m_numMembers; ++i)
            cls->getDeclaredMemberInfo(i, end[i]);
    }
}

void ClassDict::getAllMemberHandles(OutRange<const MemberDecl*> out) const
{
    const MemberDecl** end = out.data + out.size;
    for (const ClassDict* cls = this; cls; cls = cls->m_parent) {
        end -= cls->m_numMembers;
        for (int i = 0; i < cls->m_numMembers; ++i)
            end[i] = &cls->m_members[i];
    }
}

const MemberDecl* ClassDict::getMemberHandle(int index) const
{
    int local = index - getNumMembers();
    for (const ClassDict* cls = this; cls; cls = cls->m_parent) {
        local += cls->m_numMembers;
        if (local >= 0)
            return &cls->m_members[local];
    }
    return nullptr;
}

// @func 0x0080FBB0 hkDataObjectDict::getAllMemberHandles
void ObjectDict::getAllMemberHandles(OutRange<const MemberDecl*> out) const
{
    if (m_class)
        m_class->getAllMemberHandles(out);
}

// --- element arrays ------------------------------------------------------------------

template <typename T>
hk::MemoryAllocator& StoredArray<T>::allocator() const
{
    return m_world->allocator();
}

template <typename T>
StoredArray<T>::~StoredArray()
{
    m_elements.setSizeUnchecked(0);
    if (m_elements.ownsStorage())
        allocator().bufFree(m_elements.data(), int(m_elements.capacity() * sizeof(T)));
    m_elements.forget();
}

// @func 0x0080FEE8 ByteArrayImplementation::getType
// @func 0x0080FED0 RealArrayImplementation::getType
// @func 0x0080FE7C CstringArrayImplementation::getType
// @func 0x0080FEA0 PointerArrayImplementation::getType
// @func 0x0080FE58 ArrayArrayImplementation::getType
// @func 0x0080FA94 VecArrayImplementation::getType
template <typename T>
const Type* StoredArray<T>::getType() const
{
    return m_type;
}

// @func 0x0080FEF0 ByteArrayImplementation::clear
// @func 0x00810D50 RealArrayImplementation::clear
// @func 0x0080FE84 CstringArrayImplementation::clear
// @func 0x0080FEA8 PointerArrayImplementation::clear
// @func 0x0080FE70 BasicArrayImplementation<hkDataArrayImpl*>::clear
// @func 0x0080FE08 VecArrayImplementation::clear
template <typename T>
void StoredArray<T>::clear()
{
    m_elements.setSizeUnchecked(0);
}

// @func 0x00810C6C ByteArrayImplementation::getSize
// @func 0x008107EC RealArrayImplementation::getSize
// @func 0x00810BCC CstringArrayImplementation::getSize
// @func 0x0080FEB4 PointerArrayImplementation::getSize
// @func 0x008107B0 ArrayArrayImplementation::getSize
template <typename T>
int StoredArray<T>::getSize() const
{
    return m_elements.size();
}

// @func 0x0080FF04 ByteArrayImplementation::getWorld
// @func 0x0080FEE0 RealArrayImplementation::getWorld
// @func 0x0080FE98 CstringArrayImplementation::getWorld
// @func 0x0080FEC8 PointerArrayImplementation::getWorld
// @func 0x0080FE68 ArrayArrayImplementation::getWorld
// @func 0x0080FA9C VecArrayImplementation::getWorld
template <typename T>
WorldDict* StoredArray<T>::getWorld() const
{
    return m_world;
}

// @func 0x008106A8 ByteArrayImplementation::reserve
// @func 0x008123D0 RealArrayImplementation::reserve
// @func 0x0080FF0C CstringArrayImplementation::reserve
// @func 0x00811384 PointerArrayImplementation::reserve
// @func 0x00810B54 BasicArrayImplementation<hkDataArrayImpl*>::reserve
template <typename T>
void StoredArray<T>::reserve(int n)
{
    const int capacity = m_elements.capacity();
    if (capacity < n)
        m_elements.reserve(allocator(), n > 2 * capacity ? n : 2 * capacity, int(sizeof(T)));
}

// @func 0x00812158 ByteArrayImplementation::setSize
// @func 0x00812BE0 RealArrayImplementation::setSize
// @func 0x008114F8 CstringArrayImplementation::setSize
// @func 0x008107F8 PointerArrayImplementation::setSize
// @func 0x00812078 BasicArrayImplementation<hkDataArrayImpl*>::setSize
template <typename T>
void StoredArray<T>::setSize(int n)
{
    reserve(n);
    T* data = m_elements.data();
    for (int i = m_elements.size(); i < n; ++i)
        data[i] = T{};
    m_elements.setSizeUnchecked(n);
}

// Each destructor has a complete and a deleting (memory-returning) entry point.
// @func 0x008139D0 ArrayArrayImplementation::clear
void ArrayArray::clear()
{
    DataRefCounted** data = m_elements.data();
    for (int i = 0; i < m_elements.size(); ++i) {
        if (data[i])
            data[i]->removeReference();
    }
}

// @func 0x00813768 ArrayArrayImplementation::setSize
void ArrayArray::setSize(int n)
{
    DataRefCounted** data = m_elements.data();
    for (int i = n; i < m_elements.size(); ++i) {
        if (data[i])
            data[i]->removeReference();
    }
    BasicArrayOfArrays::setSize(n);
}

// @func 0x0081AFC4 ByteArrayImplementation::~ByteArrayImplementation
// @func 0x0081AEDC ByteArrayImplementation::~ByteArrayImplementation (deleting)
ByteArray::~ByteArray() = default;

// @func 0x0081AD8C RealArrayImplementation::~RealArrayImplementation
// @func 0x0081ACA0 RealArrayImplementation::~RealArrayImplementation (deleting)
RealArray::~RealArray() = default;

// @func 0x0081A8C8 CstringArrayImplementation::~CstringArrayImplementation (0x0081A824 / 0x0081A738 are its base's)
// @func 0x0081CC60 CstringArrayImplementation::~CstringArrayImplementation (deleting)
// @func 0x0081A824 CstringArrayImplementation::~CstringArrayImplementation
// @func 0x0081A738 CstringArrayImplementation::~CstringArrayImplementation (deleting)
CstringArray::~CstringArray()
{
    for (int i = 0; i < m_elements.size(); ++i)
        hk::String::strFree(m_elements.data()[i]);
}

// @func 0x0081AAB4 BasicArrayImplementation<hkDataObjectImpl*>::~BasicArrayImplementation
// @func 0x0081A9C8 BasicArrayImplementation<hkDataObjectImpl*>::~BasicArrayImplementation (deleting)
BasicArrayOfObjects::~BasicArrayOfObjects() = default;

// @func 0x0081AB58 PointerArrayImplementation::~PointerArrayImplementation
// @func 0x00813D10 PointerArrayImplementation::~PointerArrayImplementation (deleting)
PointerArray::~PointerArray()
{
    DataRefCounted** data = m_elements.data();
    for (int i = 0; i < m_elements.size(); ++i) {
        if (data[i])
            data[i]->removeReference();
    }
}

// @func 0x0081A548 BasicArrayImplementation<hkDataArrayImpl*>::~BasicArrayImplementation
// @func 0x0081A45C BasicArrayImplementation<hkDataArrayImpl*>::~BasicArrayImplementation (deleting)
BasicArrayOfArrays::~BasicArrayOfArrays() = default;

// @func 0x0081A5F0 ArrayArrayImplementation::~ArrayArrayImplementation
// @func 0x0081CAD8 ArrayArrayImplementation::~ArrayArrayImplementation (deleting)
ArrayArray::~ArrayArray()
{
    ArrayArray::clear();
}

namespace {
void replaceReferenced(DataRefCounted*& slot, DataRefCounted* value)
{
    if (value)
        value->addReference();
    if (slot)
        slot->removeReference();
    slot = value;
}
} // namespace

// @func 0x008138E8 ArrayArrayImplementation::setArray
void ArrayArray::setArray(int index, ArrayImpl* array)
{
    replaceReferenced(m_elements.data()[index], array);
}

// Elements are created when first asked for.
// @func 0x008229A0 ArrayArrayImplementation::asArray
ArrayImpl* ArrayArray::asArray(int index) const
{
    DataRefCounted*& slot = m_elements.data()[index];
    if (!slot) {
        slot = m_world->newArray(m_type->parent, 0);
        if (slot)
            slot->addReference();
    }
    return static_cast<ArrayImpl*>(slot);
}

// @func 0x0080FE14 PointerArrayImplementation::asObject
ObjectImpl* PointerArray::asObject(int index) const
{
    return static_cast<ObjectImpl*>(m_elements.data()[index]);
}

// @func 0x00813A90 PointerArrayImplementation::setObject
void PointerArray::setObject(int index, ObjectImpl* object)
{
    replaceReferenced(m_elements.data()[index], object);
}

// @func 0x0080FD98 ByteArrayImplementation::asInt
int ByteArray::asInt(int index) const
{
    return m_elements.data()[index];
}

// Bytes keep the low 8 bits of what is stored.
// @func 0x0080FDAC ByteArrayImplementation::setInt
void ByteArray::setInt(int index, int value)
{
    m_elements.data()[index] = std::uint8_t(value);
}

// @func 0x00810C58 ByteArrayImplementation::setInt64
void ByteArray::setInt64(int index, std::int64_t value)
{
    m_elements.data()[index] = std::uint8_t(value);
}

// @func 0x0080FDF0 RealArrayImplementation::asReal
float RealArray::asReal(int index) const
{
    return m_elements.data()[index];
}

// @func 0x00810CD8 RealArrayImplementation::setReal
void RealArray::setReal(int index, float value)
{
    m_elements.data()[index] = value;
}

// @func 0x0080FE2C CstringArrayImplementation::asString
const char* CstringArray::asString(int index) const
{
    return m_elements.data()[index];
}

// @func 0x00810A98 CstringArrayImplementation::setString
void CstringArray::setString(int index, const char* value)
{
    char*& slot = m_elements.data()[index];
    hk::String::strFree(slot);
    slot = value ? hk::String::strDup(value) : nullptr;
}

// @func 0x0081B9BC VecArrayImplementation::~VecArrayImplementation
// @func 0x0081B568 VecArrayImplementation::~VecArrayImplementation (deleting)
VecArray::~VecArray() = default;

// @func 0x00810EFC VecArrayImplementation::reserve
void VecArray::reserve(int n)
{
    StoredArray::reserve(n * tupleSize());
}

// @func 0x00812448 VecArrayImplementation::setSize
void VecArray::setSize(int n)
{
    StoredArray::setSize(n * tupleSize());
}

// @func 0x00810DD8 VecArrayImplementation::getSize
int VecArray::getSize() const
{
    return m_elements.size() / tupleSize();
}

// @func 0x00810E18 VecArrayImplementation::getUnderlyingStorage
int VecArray::getUnderlyingStorage(Storage& out) const
{
    out.type = StorageType::Real;
    out.tupleCount = tupleSize();
    out.data = m_elements.data();
    out.size = getSize();
    out.stride = tupleSize() * int(sizeof(float));
    return 0;
}

// @func 0x00810EA8 VecArrayImplementation::asVec
const float* VecArray::asVec(int index) const
{
    return m_elements.data() + index * tupleSize();
}

// @func 0x0080FF88 VecArrayImplementation::setVec
void VecArray::setVec(int index, const float* value)
{
    float* tuple = m_elements.data() + index * tupleSize();
    for (int i = 0; i < tupleSize(); ++i)
        tuple[i] = value[i];
}

// @func 0x00812E70 VecArrayImplementation::asArray
ArrayImpl* VecArray::asArray(int index) const
{
    return new RealArrayView(m_world, m_elements.data() + index * tupleSize(), tupleSize());
}

// @func 0x0081AE30 RealArrayImplementation-derived array destructor
// @func 0x0081C8D8 RealArrayImplementation-derived array destructor (deleting)
DerivedRealArray::~DerivedRealArray() = default;

// @func 0x0081B064 ByteArrayImplementation-derived array destructor
// @func 0x0081C7E8 ByteArrayImplementation-derived array destructor (deleting)
DerivedByteArray::~DerivedByteArray() = default;

template class StoredArray<std::uint8_t>;
template class StoredArray<float>;
template class StoredArray<char*>;
template class StoredArray<DataRefCounted*>;

// @func 0x0080FDC0 ByteArrayImplementation::getUnderlyingStorage
int ByteArray::getUnderlyingStorage(Storage& out) const
{
    fillStorage(out, StorageType::UInt8, m_elements.data(), m_elements.size(), 1);
    return kSuccess;
}

// @func 0x008107BC RealArrayImplementation::getUnderlyingStorage
int RealArray::getUnderlyingStorage(Storage& out) const
{
    fillStorage(out, StorageType::Real, m_elements.data(), m_elements.size(), sizeof(float));
    return kSuccess;
}

// --- real array views ----------------------------------------------------------------

// @func 0x0080F9EC RealArrayView::getType
const Type* RealArrayView::getType() const { return m_world->realType(); }

// @func 0x0080FA40 RealArrayView::getSize
int RealArrayView::getSize() const { return m_size; }

// @func 0x0080FA38 RealArrayView::getWorld
WorldDict* RealArrayView::getWorld() const { return m_world; }

// @func 0x0080F9BC RealArrayView::asReal
float RealArrayView::asReal(int index) const { return m_data[index]; }

// @func 0x0080F9D4 RealArrayView::setReal
void RealArrayView::setReal(int index, float value) { m_data[index] = value; }

// @func 0x0080FA60 RealArrayView::getUnderlyingStorage
int RealArrayView::getUnderlyingStorage(Storage& out) const
{
    fillStorage(out, StorageType::Real, m_data, m_size, sizeof(float));
    return kSuccess;
}

// @func 0x0081006C RealArrayView::setAll
void RealArrayView::setAll(const float* values, int n)
{
    std::memcpy(m_data, values, std::size_t(n) * sizeof(float));
}

// --- variable-width integers ---------------------------------------------------------

hk::MemoryAllocator& VariableIntArray::allocator() const
{
    return m_world->allocator();
}

// @func 0x0081B654 VariableIntArrayImplementation::~VariableIntArrayImplementation
// @func 0x0081B860 VariableIntArrayImplementation::~VariableIntArrayImplementation (deleting)
VariableIntArray::~VariableIntArray()
{
    m_ints.release(allocator());
    m_wideInts.release(allocator());
}

// @func 0x00810C44 VariableIntArrayImplementation::getType
const Type* VariableIntArray::getType() const { return m_world->intType(); }

// @func 0x0080F034 VariableIntArrayImplementation::getWorld
WorldDict* VariableIntArray::getWorld() const { return m_world; }

// @func 0x0080F110 VariableIntArrayImplementation::getUnderlyingIntegerType
VariableIntArray::Width VariableIntArray::width() const { return m_width; }

// @func 0x0080F014 VariableIntArrayImplementation::getUnderlyingIntegerSize
int VariableIntArray::getUnderlyingIntegerSize() const { return m_width == kWide ? 8 : 4; }

// @func 0x008127D8 VariableIntArrayImplementation::clear
void VariableIntArray::clear()
{
    m_ints.setSizeUnchecked(0);
    m_wideInts.release(allocator());
    m_modified = false;
    m_width = kNarrow;
}

// @func 0x00810C78 VariableIntArrayImplementation::getSize
int VariableIntArray::getSize() const
{
    return m_width == kWide ? m_wideInts.size() : m_ints.size();
}

// A 64-bit value read as an int keeps its low word.
// @func 0x0080FCA4 VariableIntArrayImplementation::asInt
int VariableIntArray::asInt(int index) const
{
    if (m_width == kWide)
        return int(std::int32_t(std::uint32_t(m_wideInts.data()[index])));
    return m_ints.data()[index];
}

// @func 0x00810CF0 VariableIntArrayImplementation::asInt64
std::int64_t VariableIntArray::asInt64(int index) const
{
    if (m_width == kWide)
        return m_wideInts.data()[index];
    return m_ints.data()[index];
}

// @func 0x0080FC30 VariableIntArrayImplementation::getUnderlyingStorage
int VariableIntArray::getUnderlyingStorage(Storage& out) const
{
    if (m_width == kNarrow)
        fillStorage(out, StorageType::Int32, m_ints.data(), m_ints.size(), sizeof(std::int32_t));
    else
        fillStorage(out, StorageType::Int64, m_wideInts.data(), m_wideInts.size(), sizeof(std::int64_t));
    return kSuccess;
}

// @func 0x0080FD00 VariableIntArrayImplementation::setInt
void VariableIntArray::setInt(int index, int value)
{
    if (m_width == kNarrow)
        m_ints.data()[index] = value;
    else
        setInt64(index, value);
    m_modified = true;
}

// Widening copies every 32-bit value into the 64-bit storage and frees the 32-bit
// one. Widening an array that already holds written values is reported, since files
// written from it change format.
// @func 0x008130A8 VariableIntArrayImplementation::setInt64
void VariableIntArray::setInt64(int index, std::int64_t value)
{
    if (m_width != kWide) {
        if (m_modified)
            std::fprintf(stderr, "Converting DataObjectArray from 32-bit to 64-bit. If this is intended, always use 64-bit values\n");
        const int n = m_ints.size();
        m_wideInts.reserve(allocator(), n);
        m_wideInts.setSizeUnchecked(n);
        for (int i = 0; i < n; ++i)
            m_wideInts.data()[i] = m_ints.data()[i];
        m_ints.release(allocator());
        m_width = kWide;
    }
    m_wideInts.data()[index] = value;
    m_modified = true;
}

// @func 0x008113FC VariableIntArrayImplementation::reserve
void VariableIntArray::reserve(int n)
{
    if (m_width == kNarrow)
        m_ints.reserve(allocator(), n);
    else if (m_width == kWide)
        m_wideInts.reserve(allocator(), n);
}

// @func 0x00812230 VariableIntArrayImplementation::setSize
void VariableIntArray::setSize(int n)
{
    if (m_width == kNarrow)
        m_ints.setSize(allocator(), n);
    else if (m_width == kWide)
        m_wideInts.setSize(allocator(), n);
    if (n == 0)
        m_modified = false;
}

// --- struct arrays -------------------------------------------------------------------

StructArray::StructArray(WorldDict* world, const Type* type, ClassDict* cls, int size)
    : m_class(cls), m_type(type), m_size(size), m_world(world)
{
    if (m_class)
        m_class->addReference();
}

// @func 0x0081B340 StructArrayImplementation::~StructArrayImplementation
// @func 0x0081B110 StructArrayImplementation::~StructArrayImplementation (deleting)
StructArray::~StructArray()
{
    m_world->untrackStructArray(this);
    for (int i = 0; i < m_columns.size(); ++i) {
        if (m_columns[i].array)
            m_columns[i].array->removeReference();
    }
    if (m_class)
        m_class->removeReference();
}

// @func 0x0081D2A4 StructArrayImplementation::getMemberArray
ArrayImpl* StructArray::getMemberArray(const char* name)
{
    const MemberDecl* member = m_class->findMemberByName(memberId(name));
    for (int i = 0; i < m_columns.size(); ++i)
        if (m_columns[i].member == member)
            return m_columns[i].array;
    return nullptr;
}

// @func 0x0080FB7C StructArrayImplementation::getType
const Type* StructArray::getType() const { return m_type; }

// @func 0x0080FB8C StructArrayImplementation::getSize
int StructArray::getSize() const { return m_size; }

// @func 0x0080FC28 StructArrayImplementation::getClass
const ClassDict* StructArray::getClass() const { return m_class; }

// @func 0x0080FB84 StructArrayImplementation::getWorld
WorldDict* StructArray::getWorld() const { return m_world; }

// @func 0x00821EF8 StructArrayImplementation::findOrAddColumn
int StructArray::findOrAddColumn(const MemberDecl* const& member)
{
    for (int i = 0; i < m_columns.size(); ++i) {
        if (m_columns[i].member == member)
            return i;
    }
    return addColumn(member, getSize());
}

namespace {
// Stores a member's default value in every element of its new column.
void fillWithDefault(ArrayImpl& column, const Type* type, const void* value, int size)
{
    for (int i = 0; i < size; ++i) {
        switch (type->subType) {
        case hk::TypeManager::Byte:
        case hk::TypeManager::Int:
            column.setInt64(i, *static_cast<const std::int64_t*>(value));
            break;
        case hk::TypeManager::Real:
            column.setReal(i, *static_cast<const float*>(value));
            break;
        case hk::TypeManager::CString:
            column.setString(i, static_cast<const char*>(value));
            break;
        case hk::TypeManager::Tuple:
            if (type->parent->subType == hk::TypeManager::Real)
                column.setVec(i, static_cast<const float*>(value));
            break;
        default:
            break;
        }
    }
}
} // namespace

namespace {
// The column of a member whose elements cannot be made (its class is not in the world, as
// in a damaged file): holds nothing and ignores what is stored.
class EmptyColumn : public ArrayImpl {
public:
    explicit EmptyColumn(WorldDict* world) : m_world(world) {}
    const Type* getType() const override { return m_world->typeManager().getSubType(hk::TypeManager::Void); }
    void clear() override {}
    void reserve(int) override {}
    void setSize(int) override {}
    int getSize() const override { return 0; }
    WorldDict* getWorld() const override { return m_world; }

private:
    WorldDict* m_world;
};
} // namespace

// NOTE: for members of a class type the console also fills every element with a new
// object of that class (hkDataWorldDict::newObject, then the struct column's setObject);
// the port does not create data objects, so those elements stay empty.
// @func 0x00820B10 StructArrayImplementation::addColumn
int StructArray::addColumn(const MemberDecl* member, int size)
{
    if (member->type->subType == hk::TypeManager::Void)
        return -1;

    m_columns.pushBack(Column{member, nullptr});
    const int index = m_columns.size() - 1;
    ArrayImpl* array = m_world->newArray(member->type, 0);
    if (!array)
        array = new EmptyColumn(m_world);
    m_columns[index].array = array;
    array->addReference();
    array->setSize(size);
    if (member->defaultValue && array->getSize() == size)
        fillWithDefault(*array, member->type, member->defaultValue, size);
    return index;
}

// @func 0x00810278 StructArrayImplementation::clear
void StructArray::clear()
{
    for (int i = 0; i < m_columns.size(); ++i)
        m_columns[i].array->clear();
    m_size = 0;
}

// @func 0x008101E0 StructArrayImplementation::reserve
void StructArray::reserve(int n)
{
    for (int i = 0; i < m_columns.size(); ++i)
        m_columns[i].array->reserve(n);
}

// @func 0x00810140 StructArrayImplementation::setSize
void StructArray::setSize(int n)
{
    m_size = n;
    for (int i = 0; i < m_columns.size(); ++i)
        m_columns[i].array->setSize(n);
}

// @func 0x00812DD8 StructArrayImplementation::asObject
StructArray::Object* StructArray::asObject(int index) const
{
    // The element object writes through to this array's columns.
    return new Object(const_cast<StructArray*>(this), index);
}

// @func 0x00813630 StructArrayImplementation::setObject
void StructArray::setObject(int index, ObjectImpl* object)
{
    object->addReference();
    for (int i = 0; i < m_columns.size(); ++i)
        copyValue(*m_columns[i].array, index, MemberValue{object, m_columns[i].member});
    object->removeReference();
}

// @func 0x0081053C StructArrayImplementation::Object::hasMember
bool StructArray::Object::hasMember(const MemberDecl* const& member) const
{
    for (int i = 0; i < m_array->m_columns.size(); ++i) {
        if (m_array->m_columns[i].member == member)
            return true;
    }
    return false;
}

// @func 0x008105AC StructArrayImplementation::Object::hasMember(const char*)
bool StructArray::Object::hasMember(const char* name) const
{
    const MemberDecl* handle = getMemberHandle(name);
    return hasMember(handle);
}

// @func 0x0081A324 StructArrayImplementation::Object::getMemberHandle(const char*)
const MemberDecl* StructArray::Object::getMemberHandle(const char* name) const
{
    return name ? m_array->m_class->findMemberByName(memberId(name)) : nullptr;
}

// Member iterators of a struct element are column indices.
// @func 0x00810318 StructArrayImplementation::Object::isValid
bool StructArray::Object::isValid(int iterator) const
{
    return iterator < m_array->m_columns.size();
}

// @func 0x00810390 StructArrayImplementation::Object::getMemberHandle
const MemberDecl* StructArray::Object::getMemberHandle(int iterator) const
{
    return m_array->m_columns[iterator].member;
}

// @func 0x00810510 StructArrayImplementation::Object::getMemberValue
StructArray::Object::Value StructArray::Object::getMemberValue(int iterator) const
{
    return Value{this, m_array->m_columns[iterator].member};
}

// @func 0x0081CD98 StructArrayImplementation::Object::getMemberValue(const char*)
StructArray::Object::Value StructArray::Object::getMemberValue(const char* name) const
{
    const MemberDecl* member = getMemberHandle(name);
    return member ? Value{this, member} : Value{nullptr, nullptr};
}

// @func 0x008108D8 StructArrayImplementation::Object::getMemberInfo
void StructArray::Object::getMemberInfo(const MemberDecl* member, MemberInfo& infoOut)
{
    infoOut.name = member->name;
    infoOut.owner = nullptr;
    infoOut.type = member->type;
    infoOut.defaultValue = member->defaultValue;
}

// @func 0x00810D60 StructArrayImplementation::Object::getAllMemberHandles
void StructArray::Object::getAllMemberHandles(OutRange<const MemberDecl*> out) const
{
    if (m_array->m_class)
        m_array->m_class->getAllMemberHandles(out);
}

// --- struct element member access ------------------------------------------------------

ArrayImpl& StructArray::Object::column(const MemberDecl* const& member) const
{
    const int index = m_array->findOrAddColumn(member);
    return *m_array->m_columns[index].array;
}

// @func 0x00822920 StructArrayImplementation::Object::asVec
const float* StructArray::Object::asVec(const MemberDecl* const& member) const { return column(member).asVec(m_index); }

// @func 0x008228A4 StructArrayImplementation::Object::asString
const char* StructArray::Object::asString(const MemberDecl* const& member) const { return column(member).asString(m_index); }

// @func 0x008226BC StructArrayImplementation::Object::asReal
float StructArray::Object::asReal(const MemberDecl* const& member) const { return column(member).asReal(m_index); }

// @func 0x00822624 StructArrayImplementation::Object::asHalf
Half StructArray::Object::asHalf(const MemberDecl* const& member) const { return column(member).asHalf(m_index); }

// @func 0x008227AC StructArrayImplementation::Object::asInt
int StructArray::Object::asInt(const MemberDecl* const& member) const { return column(member).asInt(m_index); }

// @func 0x00822734 StructArrayImplementation::Object::asInt64
std::int64_t StructArray::Object::asInt64(const MemberDecl* const& member) const { return column(member).asInt64(m_index); }

// @func 0x008225A8 StructArrayImplementation::Object::asObject
ObjectImpl* StructArray::Object::asObject(const MemberDecl* const& member) const { return column(member).asObject(m_index); }

// @func 0x00822828 StructArrayImplementation::Object::asArray
ArrayImpl* StructArray::Object::asArray(const MemberDecl* const& member) const { return column(member).asArray(m_index); }

// @func 0x0082220C StructArrayImplementation::Object::assign(MemberHandle, const hkReal*, int)
void StructArray::Object::setVec(const MemberDecl* member, const float* values, int) { column(member).setVec(m_index, values); }

// @func 0x008223A4 StructArrayImplementation::Object::assign(MemberHandle, const char*)
void StructArray::Object::setString(const MemberDecl* member, const char* value) { column(member).setString(m_index, value); }

// @func 0x0082231C StructArrayImplementation::Object::assign(MemberHandle, hkReal)
void StructArray::Object::setReal(const MemberDecl* member, float value) { column(member).setReal(m_index, value); }

// @func 0x00822294 StructArrayImplementation::Object::assign(MemberHandle, hkHalf)
void StructArray::Object::setHalf(const MemberDecl* const& member, Half value) { column(member).setHalf(m_index, value); }

// @func 0x00822074 StructArrayImplementation::Object::assign(MemberHandle, int)
void StructArray::Object::setInt(const MemberDecl* member, int value) { column(member).setInt(m_index, value); }

// @func 0x008220FC StructArrayImplementation::Object::assign(MemberHandle, hkInt16)
void StructArray::Object::setInt(const MemberDecl* member, std::int16_t value) { column(member).setInt(m_index, value); }

// @func 0x00822184 StructArrayImplementation::Object::assign(MemberHandle, hkInt8)
void StructArray::Object::setInt(const MemberDecl* member, std::int8_t value) { column(member).setInt(m_index, value); }

// @func 0x00821FEC StructArrayImplementation::Object::assign(MemberHandle, hkInt64)
void StructArray::Object::setInt64(const MemberDecl* member, std::int64_t value) { column(member).setInt64(m_index, value); }

// @func 0x008224B4 StructArrayImplementation::Object::assign(MemberHandle, hkDataObjectImpl*)
void StructArray::Object::setObject(const MemberDecl* member, ObjectImpl* value) { column(member).setObject(m_index, value); }

// @func 0x0082242C StructArrayImplementation::Object::assign(MemberHandle, hkDataArrayImpl*)
void StructArray::Object::setArray(const MemberDecl* member, ArrayImpl* value) { column(member).setArray(m_index, value); }

// @func 0x0082253C StructArrayImplementation::Object::assign(MemberHandle, const hkDataObject::Value&)
void StructArray::Object::setValue(const MemberDecl* const& member, const MemberValue& value)
{
    copyValue(column(member), m_index, value);
}

namespace {

// Holds an external reference on a data object or array while it is stored, so a
// value whose only owner is the source survives the copy.
template <class T>
void storeHeld(T* value, void (*store)(ArrayImpl&, int, T*), ArrayImpl& dest, int index)
{
    if (!value) {
        store(dest, index, nullptr);
        return;
    }
    value->addExternalReference();
    store(dest, index, value);
    value->removeExternalReference();
}

} // namespace

// @func 0x0084CF70 hkDataObject::Value::getType
const Type* MemberValue::getType() const { return member->type; }

// @func 0x0084D040 hkDataArray_setValue (generic value copy into an array element)
void copyValue(ArrayImpl& dest, int index, const MemberValue& source)
{
    const Type* type = dest.getType();
    const ObjectImpl& from = *source.object;
    const MemberDecl* const& member = source.member;

    // Tuples of reals are vectors; any other tuple is copied as an array.
    if (type->subType == hk::TypeManager::Tuple && type->parent->subType != hk::TypeManager::Real) {
        storeHeld<ArrayImpl>(from.asArray(member),
            [](ArrayImpl& d, int i, ArrayImpl* a) { d.setArray(i, a); }, dest, index);
        return;
    }

    switch (type->subType) {
    case hk::TypeManager::Byte:
    case hk::TypeManager::Int:
        dest.setInt(index, from.asInt(member));
        break;
    case hk::TypeManager::Real:
        dest.setReal(index, from.asReal(member));
        break;
    case hk::TypeManager::CString:
        dest.setString(index, from.asString(member));
        break;
    case hk::TypeManager::Class:
    case hk::TypeManager::Pointer:
        storeHeld<ObjectImpl>(from.asObject(member),
            [](ArrayImpl& d, int i, ObjectImpl* o) { d.setObject(i, o); }, dest, index);
        break;
    case hk::TypeManager::Array:
        storeHeld<ArrayImpl>(from.asArray(member),
            [](ArrayImpl& d, int i, ArrayImpl* a) { d.setArray(i, a); }, dest, index);
        break;
    case hk::TypeManager::Tuple:   // of reals (see above)
        dest.setVec(index, from.asVec(member));
        break;
    default:   // invalid / void: nothing to copy
        break;
    }
}

// --- world ---------------------------------------------------------------------------

// @func 0x00810BD8 hkDataWorldDict::wrapClass
Handle<RefCounted> WorldDict::wrapClass(RefCounted* impl)
{
    if (impl)
        impl->addExternalReference();
    return Handle<RefCounted>{impl};
}

// @func 0x00810C0C hkDataWorldDict::findObjectClass
Handle<RefCounted> WorldDict::findObjectClass(const ObjectRef& object)
{
    return wrapClass(object.record->classImpl);
}

// @func 0x00812604 hkDataWorldDict::findClass
ClassDict* WorldDict::findClass(const char* name) const
{
    if (!name)
        return nullptr;
    return reinterpret_cast<ClassDict*>(m_tracker->classesByName->getWithDefault(name, 0));
}

// @func 0x00810FB0 hkDataWorldDict::findAllClasses
void WorldDict::findAllClasses(hk::Array<ClassDict*>& classesOut) const
{
    const hk::CachedStringMap& classes = *m_tracker->classesByName;
    classesOut.reserve(hk::ContainerHeapAllocator::s_alloc, classesOut.size() + classes.getSize(),
                       int(sizeof(ClassDict*)));
    for (auto it = classes.getIterator(); classes.isValid(it); it = classes.getNext(it))
        classesOut.pushBack(reinterpret_cast<ClassDict*>(classes.getValue(it)));
}

const Type* WorldDict::intType() const { return m_typeManager->getSubType(hk::TypeManager::Int); }

const Type* WorldDict::realType() const { return m_typeManager->getSubType(hk::TypeManager::Real); }

void WorldDict::trackStructArray(StructArray* array)
{
    using Set = hk::HashMap<std::uint64_t>;
    hk::MemoryAllocator& alloc = hk::ContainerHeapAllocator::s_alloc;
    const auto key = std::uint64_t(reinterpret_cast<std::uintptr_t>(array->getClass()));
    auto* arrays = reinterpret_cast<Set*>(std::uintptr_t(m_tracker->structArraysByClass.getWithDefault(key, 0)));
    if (!arrays) {
        arrays = new Set();
        m_tracker->structArraysByClass.insert(alloc, key, std::uint64_t(reinterpret_cast<std::uintptr_t>(arrays)));
    }
    arrays->insert(alloc, std::uint64_t(reinterpret_cast<std::uintptr_t>(array)), 0);
}

void WorldDict::untrackStructArray(StructArray* array)
{
    using Set = hk::HashMap<std::uint64_t>;
    const auto key = std::uint64_t(reinterpret_cast<std::uintptr_t>(array->getClass()));
    auto* arrays = reinterpret_cast<Set*>(std::uintptr_t(m_tracker->structArraysByClass.getWithDefault(key, 0)));
    if (arrays)
        arrays->remove(std::uint64_t(reinterpret_cast<std::uintptr_t>(array)));
}

// @func 0x00823190 hkDataWorldDict::newArray(hkDataObject&, MemberHandle, const MemberInfo&)
ArrayImpl* WorldDict::newArray(ObjectImpl& object, const MemberDecl* member, const MemberInfo& info)
{
    const int size = info.type->subType == hk::TypeManager::Tuple ? info.type->getTupleSize() : 0;
    ArrayImpl* array = newArray(info.type->parent, size);
    if (array)
        array->addExternalReference();
    object.setArray(member, array);
    if (array)
        array->removeExternalReference();
    return array;
}

// Simple element kinds start empty whatever `size` is; arrays of arrays and struct
// arrays are created with `size` elements (nested arrays each get a new empty array).
// @func 0x008216C0 hkDataWorldDict::newArray
ArrayImpl* WorldDict::newArray(const Type* type, int size)
{
    using TM = hk::TypeManager;
    switch (type->subType) {
    case TM::Byte:
        return new DerivedByteArray(this, type);
    case TM::Real:
        return new DerivedRealArray(this, type);
    case TM::Int:
        return new VariableIntArray(this);
    case TM::CString:
        return new CstringArray(this, type);
    case TM::Pointer: {
        // A pointer to a named class needs the class to be known.
        const char* name = type->parent->getTypeName();
        if (name && !findClass(name))
            return nullptr;
        return new PointerArray(this, type);
    }
    case TM::Array: {
        auto* arrays = new ArrayArray(this, type);
        arrays->setSize(size);
        for (int i = 0; i < size; ++i)
            arrays->setArray(i, newArray(type->parent, 0));
        return arrays;
    }
    case TM::Tuple: {
        if (type->parent->subType == TM::Real)
            return new VecArray(this, type);
        ArrayImpl* elements = newArray(type->parent, 0);
        return new ArrayOfTuples(this, type, elements, type->getTupleSize());
    }
    case TM::Class: {
        ClassDict* cls = findClass(type->getTypeName());
        if (!cls)
            return nullptr;
        auto* structs = new StructArray(this, type, cls, size);
        const int numMembers = cls->getNumMembers();
        for (int i = 0; i < numMembers; ++i)
            structs->addColumn(cls->getMemberHandle(i), size);
        trackStructArray(structs);
        return structs;
    }
    default:
        return nullptr;
    }
}

} // namespace hk::data

namespace hk::data {
namespace {
// hkDataObjectDict.cpp's InternedStringRefCounted: a counted, interned string. The
// file keeps one empty instance that stands for "no string" (memory size 0xC, one
// reference, no characters).
class InternedStringRefCounted : public hk::ReferencedObject {
public:
    const char* string = nullptr;
};
} // namespace

// @func 0x008128FC _GLOBAL__I_hkDataObjectDict (static init: the empty interned string)
// @func 0x008128EC _GLOBAL__D_hkDataObjectDict (static destruction: the empty interned string)
InternedStringRefCounted g_emptyInternedString;

// --- bulk stores (hkDataArrayImpl::setAll overloads) --------------------------------

// @func 0x00811FAC ByteArrayImplementation::setAll(const hkUint8*, int)
void ByteArray::setAll(const std::uint8_t* values, int n)
{
    reserve(n);
    m_elements.setSizeUnchecked(n);
    std::memcpy(m_elements.data(), values, std::size_t(n));
}

// @func 0x00812530 RealArrayImplementation::setAll(const hkReal*, int)
void RealArray::setAll(const float* values, int n)
{
    setSize(n);
    std::memcpy(m_elements.data(), values, std::size_t(n) * sizeof(float));
}

// @func 0x00812CC0 VecArrayImplementation::setAll(const hkReal*, int)
void VecArray::setAll(const float* values, int numTuples)
{
    const int count = numTuples * tupleSize();
    StoredArray<float>::setSize(count);
    std::memcpy(m_elements.data(), values, std::size_t(count) * sizeof(float));
}

// @func 0x00812650 VariableIntArrayImplementation::setAll(const hkInt32*, int)
void VariableIntArray::setAll(const std::int32_t* values, int n)
{
    if (m_width == kWide) {
        m_width = kNarrow;
        m_wideInts.release(allocator());
    }
    m_ints.setSize(allocator(), n);
    std::memcpy(m_ints.data(), values, std::size_t(n) * sizeof(std::int32_t));
}

// @func 0x0080FAF8 StructArrayImplementation::Object::getClass
const ClassDict* StructArray::Object::getClass() const
{
    return m_array->getClass();
}

// --- hkDataObjectDict ----------------------------------------------------------------

const MemberDecl* ClassDict::findMemberByName(std::uint32_t name) const
{
    for (const ClassDict* cls = this; cls; cls = cls->m_parent)
        for (int i = 0; i < cls->m_numMembers; ++i)
            if (cls->m_members[i].name == name)
                return &cls->m_members[i];
    return nullptr;
}

// @func 0x0081C9CC hkDataClassDict::getDeclaredMemberIndexByName
int ClassDict::getDeclaredMemberIndexByName(const char* name) const
{
    return name ? findDeclaredMember(memberId(name)) : -1;
}

// @func 0x0081C678 hkDataClassDict::getMemberIndexByName
int ClassDict::getMemberIndexByName(const char* name) const
{
    if (!name)
        return -1;
    int inherited = getNumMembers();
    for (const ClassDict* cls = this; cls; cls = cls->m_parent) {
        inherited -= cls->m_numMembers;
        const int index = cls->findDeclaredMember(memberId(name));
        if (index >= 0)
            return inherited + index;
    }
    return -1;
}

// @func 0x0081BBF8 hkDataClassDict::isSuperClass
bool ClassDict::isSuperClass(const ClassDict* other) const
{
    for (const ClassDict* cls = other; cls; cls = cls->m_parent)
        if (hk::String::strCmp(cls->m_name, m_name) == 0)
            return true;
    return false;
}

// @func 0x0081CF34 hkDataObjectDict::hasMember(const char*)
bool ObjectDict::hasMember(const char* name) const
{
    if (!name)
        return false;
    const std::uint32_t id = memberId(name);
    for (int i = 0; i < m_values.size(); ++i)
        if (m_values[i].name == id)
            return true;
    const MemberDecl* member = m_class ? m_class->findMemberByName(id) : nullptr;
    return member && member->defaultValue;
}

// @func 0x0081D110 hkDataObjectDict::getMemberValue(const char*)
MemberValue ObjectDict::getMemberValue(const char* name) const
{
    const MemberDecl* member = name && m_class ? m_class->findMemberByName(memberId(name)) : nullptr;
    return member ? MemberValue{this, member} : MemberValue{nullptr, nullptr};
}

ObjectDict::ObjectDict(const ClassDict* cls, bool createdDuringPatching)
    : m_class(cls), m_createdDuringPatching(createdDuringPatching)
{
    if (m_class)
        const_cast<ClassDict*>(m_class)->addReference();
}

void ObjectDict::releaseValue(const Type* type, Value& value)
{
    switch (type->subType) {
    case hk::TypeManager::CString:
        hk::String::strFree(value.s);
        value.s = nullptr;
        break;
    case hk::TypeManager::Class:   // a struct goes with its owner, whoever else refers to it
        if (value.ref)
            static_cast<ObjectDict*>(value.ref)->releaseAllValues();
        [[fallthrough]];
    case hk::TypeManager::Pointer:
    case hk::TypeManager::Array:
    case hk::TypeManager::Tuple:
        if (value.ref)
            value.ref->removeReference();
        value.ref = nullptr;
        break;
    default:
        break;
    }
}

// @func 0x008162FC hkDataObjectDict::releaseAllValues (NOTE: name guessed; vtable slot 29)
void ObjectDict::releaseAllValues()
{
    for (int i = 0; i < m_values.size(); ++i) {
        const MemberDecl* member = m_class ? m_class->findMemberByName(m_values[i].name) : nullptr;
        if (member)
            releaseValue(member->type, m_values[i].value);
    }
    m_values.clearAndDeallocate();
}

// @func 0x00816600 hkDataObjectDict::~hkDataObjectDict
// @func 0x008147C4 hkDataObjectDict::~hkDataObjectDict (deleting)
ObjectDict::~ObjectDict()
{
    releaseAllValues();
    if (m_class)
        const_cast<ClassDict*>(m_class)->removeReference();
    m_class = nullptr;
}

ObjectDict::Value& ObjectDict::resetValue(const MemberDecl* member)
{
    for (int i = 0; i < m_values.size(); ++i) {
        if (m_values[i].name == member->name) {
            releaseValue(member->type, m_values[i].value);
            return m_values[i].value;
        }
    }
    Record record;
    record.name = member->name;
    record.value.i = 0;
    m_values.pushBack(record);
    return m_values[m_values.size() - 1].value;
}

// @func 0x00815510 hkDataObjectDict::assign(MemberHandle, hkDataArrayImpl*)
void ObjectDict::setArray(const MemberDecl* member, ArrayImpl* value)
{
    if (value)
        value->addReference();
    resetValue(member).ref = value;
}

// @func 0x00815200 hkDataObjectDict::assign(MemberHandle, hkDataObjectImpl*)
void ObjectDict::setObject(const MemberDecl* member, ObjectImpl* value)
{
    if (value)
        value->addReference();
    resetValue(member).ref = value;
}

// @func 0x00814564 hkDataObjectDict::assign(MemberHandle, const char*)
void ObjectDict::setString(const MemberDecl* member, const char* value)
{
    resetValue(member).s = value ? hk::String::strDup(value) : nullptr;
}

// @func 0x0081607C hkDataObjectDict::assign(MemberHandle, hkReal)
void ObjectDict::setReal(const MemberDecl* member, float value)
{
    Value& slot = resetValue(member);
    slot.i = 0;
    slot.r = value;
}

// @func 0x00815DF4 hkDataObjectDict::assign(MemberHandle, hkHalf)
void ObjectDict::setHalf(const MemberDecl* member, Half value)
{
    const std::uint32_t bits = std::uint32_t(value) << 16;
    float real;
    std::memcpy(&real, &bits, sizeof(real));
    Value& slot = resetValue(member);
    slot.i = 0;
    slot.r = real;
}

// @func 0x008157A8 hkDataObjectDict::assign(MemberHandle, int)
void ObjectDict::setInt(const MemberDecl* member, int value)
{
    setInt64(member, value);
}

// @func 0x00815AB4 hkDataObjectDict::assign(MemberHandle, hkInt64)
void ObjectDict::setInt64(const MemberDecl* member, std::int64_t value)
{
    Value& slot = resetValue(member);
    slot.i = 0;
    switch (member->type->subType) {
    case hk::TypeManager::Real:
        slot.r = float(value);
        break;
    case hk::TypeManager::Byte:
    case hk::TypeManager::Int:
        slot.i = value;
        break;
    default:
        break;
    }
}

// @func 0x00823E60 hkDataObjectDict::assign(MemberHandle, const hkReal*, int)
void ObjectDict::setVec(const MemberDecl* member, const float* values, int count)
{
    Value& slot = resetValue(member);
    const Type* type = member->type;
    if (type->subType != hk::TypeManager::Tuple || type->parent->subType != hk::TypeManager::Real)
        return;
    auto* reals = new RealArray(&m_class->world(), type->parent);
    reals->addReference();
    reals->setSize(type->getTupleSize());
    slot.ref = reals;
    Storage storage;
    reals->getUnderlyingStorage(storage);
    if (count <= storage.size)
        std::memcpy(storage.data, values, std::size_t(count) * sizeof(float));
}

namespace {
bool isReferenceKind(const Type* type)
{
    switch (type->subType) {
    case hk::TypeManager::Class:
    case hk::TypeManager::Pointer:
    case hk::TypeManager::Array:
    case hk::TypeManager::Tuple:
        return true;
    default:
        return false;
    }
}
} // namespace

// NOTE: the console copies the raw 8 bytes whatever the two types are, so a string would
// end up shared by both objects; the port duplicates strings and leaves the member empty
// when the two kinds do not store the same sort of value.
// @func 0x00825490 hkDataObjectDict::assign(MemberHandle, const hkDataObject::Value&)
void ObjectDict::setValue(const MemberDecl* member, const MemberValue& source)
{
    const Type* sourceType = source.getType();
    Value value = static_cast<const ObjectDict*>(source.object)->valueOrDefault(source.member);
    if (isReferenceKind(member->type) != isReferenceKind(sourceType)
        || (member->type->subType == hk::TypeManager::CString) != (sourceType->subType == hk::TypeManager::CString)) {
        resetValue(member).i = 0;
        return;
    }
    if (isReferenceKind(sourceType)) {
        if (value.ref)
            value.ref->addReference();
    } else if (sourceType->subType == hk::TypeManager::CString) {
        value.s = value.s ? hk::String::strDup(value.s) : nullptr;
    }
    resetValue(member) = value;
}

ObjectDict::Value ObjectDict::defaultValueOf(const MemberDecl* member) const
{
    using TM = hk::TypeManager;
    const Type* type = member->type;
    const void* given = member->defaultValue;
    Value value;
    value.i = 0;
    switch (type->subType) {
    case TM::Array:
    case TM::Tuple: {
        ArrayImpl* array = m_class->world().newArray(type->parent, 0);
        if (!array)
            break;
        array->addReference();
        value.ref = array;
        if (type->subType == TM::Array)
            break;
        const int size = type->getTupleSize();
        array->setSize(size);
        if (given && type->parent->subType == TM::Real) {
            for (int i = 0; i < size; ++i)
                array->setReal(i, static_cast<const float*>(given)[i]);
        }
        break;
    }
    case TM::Class:
        if (ClassDict* cls = m_class->world().findClass(type->getTypeName()))
            if (ObjectDict* object = m_class->world().newObject(cls, true)) {
                object->addReference();
                value.ref = object;
            }
        break;
    case TM::Byte:
    case TM::Int:
        if (given)
            value.i = *static_cast<const std::int64_t*>(given);
        break;
    case TM::Real:
        if (given)
            value.r = *static_cast<const float*>(given);
        break;
    case TM::CString:
        if (given)
            value.s = hk::String::strDup(static_cast<const char*>(given));
        break;
    default:
        break;   // pointers start out null
    }
    return value;
}

// @func 0x00824208 hkDataObjectDict member record lookup (adds the default when absent)
ObjectDict::Value& ObjectDict::valueOrDefault(const MemberDecl* member) const
{
    for (int i = 0; i < m_values.size(); ++i) {
        if (m_values[i].name == member->name)
            return m_values[i].value;
    }
    // Building the default can make other objects, but never touches this one's records.
    m_values.pushBack(Record{member->name, defaultValueOf(member)});
    return m_values[m_values.size() - 1].value;
}

// @func 0x008257C0 hkDataObjectDict::asReal
float ObjectDict::asReal(const MemberDecl* const& member) const { return valueOrDefault(member).r; }

// @func 0x00825980 hkDataObjectDict::asString
const char* ObjectDict::asString(const MemberDecl* const& member) const { return valueOrDefault(member).s; }

// @func 0x0082589C hkDataObjectDict::asObject
ObjectImpl* ObjectDict::asObject(const MemberDecl* const& member) const
{
    return static_cast<ObjectImpl*>(valueOrDefault(member).ref);
}

// @func 0x008259D8 hkDataObjectDict::asArray
ArrayImpl* ObjectDict::asArray(const MemberDecl* const& member) const
{
    return static_cast<ArrayImpl*>(valueOrDefault(member).ref);
}

// @func 0x008258F4 hkDataObjectDict::asInt64
std::int64_t ObjectDict::asInt64(const MemberDecl* const& member) const
{
    const std::int64_t value = valueOrDefault(member).i;
    const auto kind = member->type->subType;
    return kind == hk::TypeManager::Byte || kind == hk::TypeManager::Int ? value : 0;
}

// @func 0x00825818 hkDataObjectDict::asVec
const float* ObjectDict::asVec(const MemberDecl* const& member, int count) const
{
    const auto* reals = dynamic_cast<const RealArray*>(valueOrDefault(member).ref);
    Storage storage;
    if (!reals || reals->getUnderlyingStorage(storage) != kSuccess || storage.size < count)
        return nullptr;
    return static_cast<const float*>(storage.data);
}

// --- hkDataWorldDict objects -----------------------------------------------------------

void WorldDict::Tracker::trackObject(ObjectDict* object)
{
    trackObject(object, object->getClass());
}

void WorldDict::Tracker::trackObject(ObjectDict* object, const ClassDict* cls)
{
    hk::MemoryAllocator& alloc = hk::ContainerHeapAllocator::s_alloc;
    const auto classKey = std::uint64_t(reinterpret_cast<std::uintptr_t>(cls));
    const int previous = int(std::int64_t(lastObjectOfClass.getWithDefault(classKey, std::uint64_t(-1))));

    int slot = firstFreeSlot;
    if (slot != -1) {
        firstFreeSlot = objects[slot].previous;
        objects[slot] = TrackedObject{object, previous};
    } else {
        slot = objects.size();
        objects.pushBack(TrackedObject{object, previous});
    }
    lastObjectOfClass.insert(alloc, classKey, std::uint64_t(std::int64_t(slot)));
    if (!firstObject)
        firstObject = object;
}

bool WorldDict::Tracker::untrackObject(ObjectDict* object, const ClassDict* cls)
{
    hk::MemoryAllocator& alloc = hk::ContainerHeapAllocator::s_alloc;
    const auto classKey = std::uint64_t(reinterpret_cast<std::uintptr_t>(cls));
    int slot = int(std::int64_t(lastObjectOfClass.getWithDefault(classKey, std::uint64_t(-1))));
    int newer = -1;   // the slot whose `previous` points at `slot`
    while (slot != -1 && objects[slot].object != object) {
        newer = slot;
        slot = objects[slot].previous;
    }
    if (slot == -1)
        return false;
    const int previous = objects[slot].previous;
    if (newer != -1) {
        objects[newer].previous = previous;
    } else if (previous != -1) {
        lastObjectOfClass.insert(alloc, classKey, std::uint64_t(std::int64_t(previous)));
    } else {
        lastObjectOfClass.remove(classKey);
    }
    objects[slot] = TrackedObject{nullptr, firstFreeSlot};
    firstFreeSlot = slot;
    return true;
}

void ObjectDict::setClass(const ClassDict* cls)
{
    if (cls)
        const_cast<ClassDict*>(cls)->addReference();
    if (m_class)
        const_cast<ClassDict*>(m_class)->removeReference();
    m_class = cls;
}

// NOTE: the console only re-files the object in the tracker and leaves the class the
// object itself reports; the port moves both, so the two cannot disagree.
// @func 0x00812910 hkDataWorldDict::castObject
void WorldDict::castObject(ObjectDict* object, const ClassDict* newClass)
{
    const ClassDict* oldClass = object->getClass();
    if (!oldClass || !m_tracker->untrackObject(object, oldClass))
        return;
    object->setClass(newClass);
    m_tracker->trackObject(object, newClass);
}

// @func 0x00811134 hkDataWorldDict::newObject
ObjectDict* WorldDict::newObject(const ClassDict* cls, bool createdDuringPatching)
{
    auto* object = new ObjectDict(cls, createdDuringPatching);
    object->addReference();
    m_tracker->trackObject(object);
    return object;
}

hk::CachedStringMap& ClassDict::namePool() const
{
    return m_owner->m_tracker->names;
}

// @func 0x00816944 hkDataWorldDict::hkDataWorldDict(hkMemoryAllocator*)
WorldDict::WorldDict(hk::MemoryAllocator& allocator) : m_tracker(new Tracker()), m_allocator(&allocator) {}

// NOTE: the console's default constructor takes the allocator from the thread's
// memory router; the port uses the container heap.
// @func 0x00816AD4 hkDataWorldDict::hkDataWorldDict()
WorldDict::WorldDict() : WorldDict(hk::ContainerHeapAllocator::s_alloc) {}

// Objects go first (reported when a handle outside the world still holds one), then the
// classes, then the interned names.
// @func 0x0081FD48 hkDataWorldDict::~hkDataWorldDict
// @func 0x0081EF4C hkDataWorldDict::~hkDataWorldDict (deleting)
WorldDict::~WorldDict()
{
    hk::Array<ClassDict*> classes;
    findAllClasses(classes);
    for (int i = 0; i < classes.size(); ++i)
        if (!classes[i]->getParent())
            removeObjectsOfClass(classes[i]);

    m_tracker->classesByName->clear();
    for (int i = 0; i < classes.size(); ++i)
        setClassParent(classes[i], nullptr);   // while every parent is still there
    for (int i = 0; i < classes.size(); ++i)
        delete classes[i];

    hk::CachedStringMap& names = m_tracker->names;
    for (auto it = names.getIterator(); names.isValid(it); it = names.getNext(it))
        hk::String::strFree(const_cast<char*>(names.getKey(it)));
    names.clear();

    using Set = hk::HashMap<std::uint64_t>;
    hk::MemoryAllocator& alloc = hk::ContainerHeapAllocator::s_alloc;
    Set& arraySets = m_tracker->structArraysByClass;
    for (int i = 0; i < arraySets.capacity(); ++i) {
        if (arraySets.slots()[i].key == Set::kEmptyKey)
            continue;
        auto* arrays = reinterpret_cast<Set*>(std::uintptr_t(arraySets.slots()[i].value));
        arrays->clearAndDeallocate(alloc);
        delete arrays;
    }
    arraySets.clearAndDeallocate(alloc);
    m_tracker->lastObjectOfClass.clearAndDeallocate(alloc);
    delete m_tracker;
}

// ---------------------------------------------------------------------------
// Class model

namespace {
// The pool's copy of `name` (added on first use); pool keys and values are the copy.
const char* internName(hk::CachedStringMap& pool, const char* name)
{
    auto interned = reinterpret_cast<const char*>(pool.getWithDefault(name, 0));
    if (!interned) {
        char* copy = hk::String::strDup(name);
        pool.insert(copy, reinterpret_cast<std::uintptr_t>(copy));
        interned = copy;
    }
    return interned;
}
} // namespace

bool ClassCinfo::hasUniqueMemberNames(const WorldDict& world) const
{
    const ClassDict* parentClass = parent ? world.findClass(parent) : nullptr;
    for (std::size_t i = 0; i < members.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j)
            if (std::strcmp(members[i].name, members[j].name) == 0)
                return false;
        if (parentClass && parentClass->getMemberIndexByName(members[i].name) >= 0)
            return false;
    }
    return true;
}

// NOTE: the console member name is the interned string's 32-bit address; the port
// uses the string's hash as the id (member names of one class are assumed not to
// collide) and keeps the interned string beside it.
ClassDict::ClassDict(WorldDict* world, const ClassCinfo& cinfo)
    : m_owner(world), m_name(hk::String::strDup(cinfo.name)), m_version(cinfo.version)
{
    if (cinfo.parent) {
        m_parent = world->findClass(cinfo.parent);
        if (m_parent)
            m_parent->addReference();
    }
    hk::CachedStringMap& pool = namePool();
    m_memberStorage.reserve(cinfo.members.size());
    for (const ClassCinfo::Member& member : cinfo.members) {
        MemberDecl decl{};
        decl.nameString = internName(pool, member.name);
        decl.name = std::uint32_t(hk::CachedStringMap::hash(decl.nameString));
        decl.type = world->typeManager().copyType(member.type);
        decl.defaultValue = member.defaultValue;
        m_memberStorage.push_back(decl);
    }
    m_members = m_memberStorage.data();
    m_numMembers = int(m_memberStorage.size());
}

// @func 0x00813380 hkDataClassDict::~hkDataClassDict
// @func 0x00814B80 hkDataClassDict::~hkDataClassDict (deleting)
ClassDict::~ClassDict()
{
    if (m_parent)
        m_parent->removeReference();
    m_parent = nullptr;
    hk::String::strFree(m_name);
    m_name = nullptr;
    m_members = nullptr;
    m_numMembers = 0;
}

// @func 0x008192F8 hkDataWorldDict::newClass
ClassDict* WorldDict::newClass(const ClassCinfo& cinfo)
{
    if (!cinfo.name)
        return nullptr;
    if (ClassDict* existing = findClass(cinfo.name))
        return existing;
    auto* cls = new ClassDict(this, cinfo);
    cls->addReference();   // the world's
    m_tracker->classesByName->insert(cls->getName(), reinterpret_cast<std::uintptr_t>(cls));
    return cls;
}

void WorldDict::findDerivedClasses(const ClassDict* cls, std::vector<ClassDict*>& out) const
{
    hk::Array<ClassDict*> classes;
    findAllClasses(classes);
    for (int i = 0; i < classes.size(); ++i)
        if (classes[i]->getParent() == cls)
            out.push_back(classes[i]);
}

// Derived classes first, then the class's own objects, newest first. An object some
// handle outside the world still holds stays alive but loses its values and class.
// @func 0x00816C68 hkDataWorldDict::removeObjectsOfClass (NOTE: name guessed)
void WorldDict::removeObjectsOfClass(const ClassDict* cls)
{
    std::vector<ClassDict*> derived;
    findDerivedClasses(cls, derived);
    for (ClassDict* child : derived)
        removeObjectsOfClass(child);

    const auto classKey = std::uint64_t(reinterpret_cast<std::uintptr_t>(cls));
    std::vector<ObjectDict*> objects;
    for (int slot = int(std::int64_t(m_tracker->lastObjectOfClass.getWithDefault(classKey, std::uint64_t(-1))));
         slot != -1; slot = m_tracker->objects[slot].previous)
        objects.push_back(m_tracker->objects[slot].object);

    for (ObjectDict* object : objects) {
        if (object->getExternalReferenceCount() > 0) {
            char text[512];
            std::snprintf(text, sizeof(text),
                          "The object of class %s is about to be removed and all references to it will be "
                          "invalid.\nHowever, the object is referenced (%d) from outside the world and it will "
                          "lead to unexpected behavior or crash.",
                          cls->getName() ? cls->getName() : "", object->getExternalReferenceCount());
            if (hk::DefaultError* report = hk::BaseSystem::error())
                report->message(hk::DefaultError::Message::Warning, 0x760D3794, text,
                                "Data/Dict/hkDataObjectDict.cpp", 0xB87);
        }
        m_tracker->untrackObject(object, cls);
        if (m_tracker->firstObject == object)
            m_tracker->firstObject = nullptr;
        object->releaseAllValues();
        object->setClass(nullptr);
        object->removeReference();   // the world's
    }
}

// @func 0x0081DEE0 hkDataWorldDict::removeClass
void WorldDict::removeClass(ClassDict* cls)
{
    if (cls)
        removeClassTree(cls);
}

// @func 0x00817494 hkDataWorldDict::removeClassTree (NOTE: name guessed; recursive helper)
void WorldDict::removeClassTree(ClassDict* cls)
{
    std::vector<ClassDict*> derived;
    findDerivedClasses(cls, derived);
    for (ClassDict* child : derived)
        removeClassTree(child);
    removeObjectsOfClass(cls);
    const auto key = std::uint64_t(reinterpret_cast<std::uintptr_t>(cls));
    using Set = hk::HashMap<std::uint64_t>;
    if (auto* arrays = reinterpret_cast<Set*>(std::uintptr_t(m_tracker->structArraysByClass.getWithDefault(key, 0)))) {
        arrays->clearAndDeallocate(hk::ContainerHeapAllocator::s_alloc);
        delete arrays;
    }
    m_tracker->structArraysByClass.remove(key);
    m_tracker->classesByName->remove(cls->getName());
    if (const Type* type = m_typeManager->getClass(cls->getName()))
        m_typeManager->removeType(type);
    // NOTE: the console drops the world's reference and lets the count decide; the
    // port's classes are owned by the world, so the class goes now.
    delete cls;
}


void ClassDict::syncMembers()
{
    m_members = m_memberStorage.data();
    m_numMembers = int(m_memberStorage.size());
}

int ClassDict::findDeclaredMember(std::uint32_t name) const
{
    for (int i = m_numMembers - 1; i >= 0; --i)
        if (m_members[i].name == name)
            return i;
    return -1;
}

void ObjectDict::removeValue(std::uint32_t name, const Type* type)
{
    for (int i = 0; i < m_values.size(); ++i) {
        if (m_values[i].name != name)
            continue;
        if (type)
            releaseValue(type, m_values[i].value);
        m_values.removeAtAndCopy(i, int(sizeof(Record)));
        return;
    }
}

void ObjectDict::renameValue(std::uint32_t oldName, std::uint32_t newName)
{
    for (int i = 0; i < m_values.size(); ++i)
        if (m_values[i].name == oldName)
            m_values[i].name = newName;
}

void StructArray::removeColumn(int column)
{
    if (m_columns[column].array)
        m_columns[column].array->removeReference();
    m_columns.removeAtAndCopy(column, int(sizeof(Column)));
}

// The class's own struct arrays, then those of the classes derived from it (their
// structs carry the base class's members too).
// @func 0x00813E98 hkDataWorldDict::ObjectTracker::findStructArraysOfClass (NOTE: name guessed)
std::vector<StructArray*> WorldDict::structArraysOf(const ClassDict* cls) const
{
    using Set = hk::HashMap<std::uint64_t>;
    std::vector<StructArray*> out;
    const auto key = std::uint64_t(reinterpret_cast<std::uintptr_t>(cls));
    if (const auto* arrays =
            reinterpret_cast<const Set*>(std::uintptr_t(m_tracker->structArraysByClass.getWithDefault(key, 0)))) {
        for (int i = 0; i < arrays->capacity(); ++i)
            if (arrays->slots()[i].key != Set::kEmptyKey)
                out.push_back(reinterpret_cast<StructArray*>(std::uintptr_t(arrays->slots()[i].key)));
    }
    std::vector<ClassDict*> derived;
    findDerivedClasses(cls, derived);
    for (const ClassDict* child : derived) {
        const std::vector<StructArray*> more = structArraysOf(child);
        out.insert(out.end(), more.begin(), more.end());
    }
    return out;
}

// @func 0x0081A0A8 hkDataWorldDict::renameClass
void WorldDict::renameClass(ClassDict* cls, const char* newName)
{
    if (!cls || !newName || findClass(newName))
        return;
    m_typeManager->renameClass(cls->getName(), newName);
    m_tracker->classesByName->remove(cls->getName());
    hk::String::strFree(cls->m_name);
    cls->m_name = hk::String::strDup(newName);
    m_tracker->classesByName->insert(cls->getName(), reinterpret_cast<std::uintptr_t>(cls));
}

// NOTE: the console also re-files the class in its tracker's list of derived classes
// per parent (+0x14 .. +0x2C); the port finds derived classes through their parents.
// @func 0x00814E78 hkDataWorldDict::setClassParent
void WorldDict::setClassParent(ClassDict* cls, ClassDict* parent)
{
    if (parent)
        parent->addReference();
    if (cls->m_parent)
        cls->m_parent->removeReference();
    cls->m_parent = parent;
}

// @func 0x00810384 hkDataWorldDict::setClassVersion
void WorldDict::setClassVersion(ClassDict* cls, int version) { cls->m_version = version; }

// Member handles of `cls` move when its declarations grow (as hkArray storage does on
// the console); struct arrays of the class are re-pointed.
// @func 0x00819018 hkDataWorldDict::addClassMember
void WorldDict::addClassMember(ClassDict* cls, const char* name, const Type* type, const void* defaultValue)
{
    if (!cls || !name)
        return;
    MemberDecl decl{};
    decl.nameString = internName(m_tracker->names, name);
    decl.name = std::uint32_t(hk::CachedStringMap::hash(decl.nameString));
    decl.type = m_typeManager->copyType(type);
    decl.defaultValue = defaultValue;

    const MemberDecl* oldBase = cls->m_members;
    const int existing = cls->findDeclaredMember(decl.name);
    if (existing >= 0)
        cls->m_memberStorage[size_t(existing)] = decl;
    else
        cls->m_memberStorage.push_back(decl);
    cls->syncMembers();
    if (oldBase == cls->m_members)
        return;
    for (StructArray* array : structArraysOf(cls))
        for (int c = 0; c < array->getNumColumns(); ++c) {
            const MemberDecl* member = array->getColumnMember(c);
            if (member >= oldBase && member < oldBase + cls->m_numMembers)
                array->setColumnMember(c, cls->m_members + (member - oldBase));
        }
}

// @func 0x00818ED0 hkDataWorldDict::setClassMemberDefault
void WorldDict::setClassMemberDefault(ClassDict* cls, const char* name, const void* defaultValue)
{
    if (!cls || !name)
        return;
    const char* interned = internName(m_tracker->names, name);
    const int index = cls->findDeclaredMember(std::uint32_t(hk::CachedStringMap::hash(interned)));
    if (index >= 0)
        cls->m_memberStorage[size_t(index)].defaultValue = defaultValue;
}

// @func 0x0081D3C8 hkDataWorldDict::renameClassMember
void WorldDict::renameClassMember(ClassDict* cls, const char* oldName, const char* newName)
{
    if (!cls || !oldName || !newName)
        return;
    const auto oldId = std::uint32_t(hk::CachedStringMap::hash(internName(m_tracker->names, oldName)));
    const int index = cls->findDeclaredMember(oldId);
    if (index < 0)
        return;
    MemberDecl& decl = cls->m_memberStorage[size_t(index)];
    decl.nameString = internName(m_tracker->names, newName);
    decl.name = std::uint32_t(hk::CachedStringMap::hash(decl.nameString));

    std::vector<ObjectDict*> objects;
    findObjectsOfClass(cls->getName(), true, objects);
    for (ObjectDict* object : objects)
        object->renameValue(oldId, decl.name);
    // Struct array columns hold the declaration itself, which kept its place.
}

// @func 0x00818428 hkDataWorldDict::removeClassMember
void WorldDict::removeClassMember(ClassDict* cls, const char* name)
{
    if (!cls || !name)
        return;
    const auto id = std::uint32_t(hk::CachedStringMap::hash(internName(m_tracker->names, name)));
    const int index = cls->findDeclaredMember(id);
    if (index < 0)
        return;
    const Type* type = cls->m_members[index].type;

    std::vector<ObjectDict*> objects;
    findObjectsOfClass(cls->getName(), true, objects);
    for (ObjectDict* object : objects)
        object->removeValue(id, type);

    const MemberDecl* removed = cls->m_members + index;
    const MemberDecl* oldEnd = cls->m_members + cls->m_numMembers;
    const std::vector<StructArray*> arrays = structArraysOf(cls);
    for (StructArray* array : arrays)
        for (int c = array->getNumColumns() - 1; c >= 0; --c)
            if (array->getColumnMember(c) == removed)
                array->removeColumn(c);

    const MemberDecl* oldBase = cls->m_members;
    cls->m_memberStorage.erase(cls->m_memberStorage.begin() + index);
    cls->syncMembers();
    for (StructArray* array : arrays)
        for (int c = 0; c < array->getNumColumns(); ++c) {
            const MemberDecl* member = array->getColumnMember(c);
            if (member < oldBase || member >= oldEnd)
                continue;
            std::ptrdiff_t at = member - oldBase;
            if (member > removed)
                --at;
            array->setColumnMember(c, cls->m_members + at);
        }
}

// Walks the class's chain of objects (newest first), then, when asked, the classes
// derived from it.
// @func 0x00811B60 hkDataWorldDict::ObjectTracker::findObjectsOfClass (NOTE: name guessed)
void WorldDict::findObjectsOfClass(const char* name, bool includeDerived, std::vector<ObjectDict*>& out) const
{
    const ClassDict* cls = name ? findClass(name) : nullptr;
    if (!cls)
        return;
    const auto classKey = std::uint64_t(reinterpret_cast<std::uintptr_t>(cls));
    for (int slot = int(std::int64_t(m_tracker->lastObjectOfClass.getWithDefault(classKey, std::uint64_t(-1))));
         slot != -1; slot = m_tracker->objects[slot].previous)
        out.push_back(m_tracker->objects[slot].object);
    if (!includeDerived)
        return;
    std::vector<ClassDict*> derived;
    findDerivedClasses(cls, derived);
    for (const ClassDict* child : derived)
        findObjectsOfClass(child->getName(), true, out);
}

// @func 0x0081BD70 hkDataWorldDict::findObjectsByBaseClass
void WorldDict::findObjectsByBaseClass(const char* name, std::vector<ObjectDict*>& out) const
{
    findObjectsOfClass(name, true, out);
}

// @func 0x0081DBA0 hkDataWorldDict::findObjectsByExactClass
void WorldDict::findObjectsByExactClass(const char* name, std::vector<ObjectDict*>& out) const
{
    findObjectsOfClass(name, false, out);
}

// The parent must already exist here. Members of class types bring their class along
// when the source world knows it.
// @func 0x008115D8 hkDataWorldDict::copyClass
ClassDict* WorldDict::copyClass(const char* name, const WorldDict& source)
{
    if (ClassDict* existing = findClass(name))
        return existing;
    const ClassDict* original = source.findClass(name);
    ClassCinfo cinfo;
    cinfo.name = original->getName();
    cinfo.version = original->getVersion();
    cinfo.parent = original->getParent() ? original->getParent()->getName() : nullptr;
    ClassDict* copy = newClass(cinfo);   // known from here on, so member cycles end

    for (int i = 0; i < original->getNumDeclaredMembers(); ++i) {
        const MemberDecl& member = original->m_members[i];
        const Type* type = m_typeManager->copyType(member.type);
        const Type* terminal = type->findTerminal();
        if (terminal->subType == hk::TypeManager::Class && source.findClass(terminal->getTypeName()))
            copyClass(terminal->getTypeName(), source);
        addClassMember(copy, member.nameString, type, nullptr);
    }
    return copy;
}

} // namespace hk::data

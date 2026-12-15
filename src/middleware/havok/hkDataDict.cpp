// Tagfile data-world dictionary implementation; see hkDataDict.h.
#include "middleware/havok/hkDataDict.h"

#include "middleware/havok/hkDataArray.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkCachedHashMap.h"
#include "middleware/havok/hkString.h"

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

// @func 0x0080FBB0 hkDataObjectDict::getAllMemberHandles
void ObjectDict::getAllMemberHandles(OutRange<const MemberDecl*> out) const
{
    if (m_class)
        m_class->getAllMemberHandles(out);
}

// --- element arrays ------------------------------------------------------------------

template <typename T>
StoredArray<T>::~StoredArray()
{
    m_elements.setSizeUnchecked(0);
    if (m_elements.ownsStorage())
        allocator().bufFree(m_elements.data(), int(m_elements.capacity() * sizeof(T)));
    m_elements.forget();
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
// @func 0x008139D0 ArrayArrayImplementation::releaseElements
void ArrayArray::releaseElements()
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

// @func 0x0081A824 CstringArrayImplementation::~CstringArrayImplementation
// @func 0x0081A738 CstringArrayImplementation::~CstringArrayImplementation (deleting)
CstringArray::~CstringArray() = default;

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
    releaseElements();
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
void ArrayArray::setArray(int index, DataRefCounted* array)
{
    replaceReferenced(m_elements.data()[index], array);
}

// @func 0x00813A90 PointerArrayImplementation::setObject
void PointerArray::setObject(int index, DataRefCounted* object)
{
    replaceReferenced(m_elements.data()[index], object);
}

// @func 0x0081B9BC VecArrayImplementation::~VecArrayImplementation
// @func 0x0081B568 VecArrayImplementation::~VecArrayImplementation (deleting)
VecArray::~VecArray() = default;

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

// @func 0x0081B654 VariableIntArrayImplementation::~VariableIntArrayImplementation
// @func 0x0081B860 VariableIntArrayImplementation::~VariableIntArrayImplementation (deleting)
VariableIntArray::~VariableIntArray()
{
    m_ints.release(allocator());
    m_wideInts.release(allocator());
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

void VariableIntArray::setInt64(int index, std::int64_t value)
{
    // Only reached once the array is wide (the 32-to-64-bit widening is not modelled).
    m_wideInts.data()[index] = value;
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

// @func 0x00810278 StructArrayImplementation::clear
void StructArray::clear()
{
    for (int i = 0; i < m_numColumns; ++i)
        m_columns[i].array->clear();
    m_size = 0;
}

// @func 0x008101E0 StructArrayImplementation::reserve
void StructArray::reserve(int n)
{
    for (int i = 0; i < m_numColumns; ++i)
        m_columns[i].array->reserve(n);
}

// @func 0x00810140 StructArrayImplementation::setSize
void StructArray::setSize(int n)
{
    m_size = n;
    for (int i = 0; i < m_numColumns; ++i)
        m_columns[i].array->setSize(n);
}

// @func 0x00812DD8 StructArrayImplementation::asObject
StructArray::Object* StructArray::asObject(int index)
{
    return new Object(this, index);
}

// @func 0x0081053C StructArrayImplementation::Object::hasMember
bool StructArray::Object::hasMember(const MemberDecl* const& member) const
{
    for (int i = 0; i < m_array->m_numColumns; ++i) {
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
    if (!name)
        return nullptr;
    hk::CachedStringMap& pool = m_array->m_class->namePool();
    auto interned = reinterpret_cast<const char*>(pool.getWithDefault(name, 0));
    if (!interned) {
        char* copy = hk::String::strDup(name);
        pool.insert(copy, reinterpret_cast<std::uintptr_t>(copy));
        interned = copy;
    }
    // NOTE: for struct arrays the handle value is the interned name pointer.
    return reinterpret_cast<const MemberDecl*>(interned);
}

// Member iterators of a struct element are column indices.
// @func 0x00810318 StructArrayImplementation::Object::isValid
bool StructArray::Object::isValid(int iterator) const
{
    return iterator < m_array->m_numColumns;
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
const void* WorldDict::findClass(const char* name) const
{
    if (!name)
        return nullptr;
    return reinterpret_cast<const void*>(m_tracker->classesByName->getWithDefault(name, 0));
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

} // namespace hk::data

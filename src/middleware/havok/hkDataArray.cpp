// Tuple-array adaptor and per-tuple view over hkDataArrayImpl (see hkDataArray.h).
#include "middleware/havok/hkDataArray.h"

#include "middleware/havok/hkDataDict.h"

namespace hk::data {

ArrayOfTuples::ArrayOfTuples(WorldDict* world, const Type* type, ArrayImpl* impl, int tupleSize)
    : m_world(world), m_impl(impl), m_tupleSize(tupleSize), m_type(type)
{
    if (m_impl)
        m_impl->addReference();
}

// @func 0x0081B768 ArrayOfTuplesImplementation::~ArrayOfTuplesImplementation
// @func 0x0081BADC ArrayOfTuplesImplementation::~ArrayOfTuplesImplementation (deleting)
ArrayOfTuples::~ArrayOfTuples()
{
    if (m_memberArray)
        m_memberArray->removeReference();
    if (m_impl)
        m_impl->removeReference();
}

// @func 0x0080F86C ArrayOfTuplesImplementation::getWorld
WorldDict* ArrayOfTuples::getWorld() const { return m_world; }

// @func 0x0080F874 ArrayOfTuplesImplementation::clear
void ArrayOfTuples::clear() { m_impl->clear(); }

// @func 0x0080F8B8 ArrayOfTuplesImplementation::reserve
void ArrayOfTuples::reserve(int numTuples) { m_impl->reserve(numTuples * m_tupleSize); }

// @func 0x0080F908 ArrayOfTuplesImplementation::setSize
void ArrayOfTuples::setSize(int numTuples) { m_impl->setSize(numTuples * m_tupleSize); }

// @func 0x0080F958 ArrayOfTuplesImplementation::getSize
int ArrayOfTuples::getSize() const { return m_impl->getSize() / m_tupleSize; }

// Elements that are structs belong to the class the world knows by the type's name.
static const ClassDict* classOfType(const Type* type, const WorldDict* world)
{
    return type->subType == hk::TypeManager::Class ? world->findClass(type->getTypeName()) : nullptr;
}

// @func 0x008103C4 ArrayOfTuplesImplementation::getClass
const ClassDict* ArrayOfTuples::getClass() const { return classOfType(getType(), m_world); }

// A view is exactly one tuple wide.
// @func 0x00810018 ArrayOfTuplesImplementation::View::getSize
int TupleView::getSize() const { return m_owner->getType()->getTupleSize(); }

// @func 0x00810468 ArrayOfTuplesImplementation::View::getClass
const ClassDict* TupleView::getClass() const { return classOfType(getType(), m_owner->getWorld()); }

// @func 0x00810338 ArrayOfTuplesImplementation::View::getType
const Type* TupleView::getType() const { return m_owner->getType()->parent; }

// NOTE: clears the whole backing array, as the original does.
// @func 0x0080F164 ArrayOfTuplesImplementation::View::clear
void TupleView::clear() { backing()->clear(); }

// @func 0x0080F11C ArrayOfTuplesImplementation::View::getWorld
WorldDict* TupleView::getWorld() const { return m_owner->getWorld(); }

// @func 0x0080F3C0 ArrayOfTuplesImplementation::View::asVec
const float* TupleView::asVec(int i) const { return backing()->asVec(backingIndex(i)); }

// @func 0x0080F418 ArrayOfTuplesImplementation::View::setVec
void TupleView::setVec(int i, const float* v) { backing()->setVec(backingIndex(i), v); }

// @func 0x0080F46C ArrayOfTuplesImplementation::View::asString
const char* TupleView::asString(int i) const { return backing()->asString(backingIndex(i)); }

// @func 0x0080F4C4 ArrayOfTuplesImplementation::View::setString
void TupleView::setString(int i, const char* v) { backing()->setString(backingIndex(i), v); }

// @func 0x0080F518 ArrayOfTuplesImplementation::View::asReal
float TupleView::asReal(int i) const { return backing()->asReal(backingIndex(i)); }

// @func 0x0080F56C ArrayOfTuplesImplementation::View::setReal
void TupleView::setReal(int i, float v) { backing()->setReal(backingIndex(i), v); }

// @func 0x0080F5C0 ArrayOfTuplesImplementation::View::asInt
int TupleView::asInt(int i) const { return backing()->asInt(backingIndex(i)); }

// @func 0x0080F618 ArrayOfTuplesImplementation::View::setInt
void TupleView::setInt(int i, int v) { backing()->setInt(backingIndex(i), v); }

// @func 0x0080F66C ArrayOfTuplesImplementation::View::asInt64
std::int64_t TupleView::asInt64(int i) const { return backing()->asInt64(backingIndex(i)); }

// @func 0x0080F6C0 ArrayOfTuplesImplementation::View::setInt64
void TupleView::setInt64(int i, std::int64_t v) { backing()->setInt64(backingIndex(i), v); }

// @func 0x0080F714 ArrayOfTuplesImplementation::View::asObject
ObjectImpl* TupleView::asObject(int i) const { return backing()->asObject(backingIndex(i)); }

// @func 0x0080F76C ArrayOfTuplesImplementation::View::setObject
void TupleView::setObject(int i, ObjectImpl* v) { backing()->setObject(backingIndex(i), v); }

// @func 0x0080F7C0 ArrayOfTuplesImplementation::View::asArray
ArrayImpl* TupleView::asArray(int i) const { return backing()->asArray(backingIndex(i)); }

// @func 0x0080F818 ArrayOfTuplesImplementation::View::setArray
void TupleView::setArray(int i, ArrayImpl* v) { backing()->setArray(backingIndex(i), v); }

// @func 0x0080F1B8 ArrayOfTuplesImplementation::View::setAll(const hkUint8*, int)
void TupleView::setAll(const std::uint8_t* values, int n)
{
    for (int i = 0; i < n; ++i)
        backing()->setInt(backingIndex(i), values[i]);
}

// @func 0x0080F260 ArrayOfTuplesImplementation::View::setAll(const hkReal*, int)
void TupleView::setAll(const float* values, int n)
{
    for (int i = 0; i < n; ++i)
        backing()->setReal(backingIndex(i), values[i]);
}

// @func 0x0080F308 ArrayOfTuplesImplementation::View::setAll(const hkInt32*, int)
void TupleView::setAll(const std::int32_t* values, int n)
{
    for (int i = 0; i < n; ++i)
        backing()->setInt(backingIndex(i), values[i]);
}

// @func 0x0080F040 hkDataArrayImpl::setAll(const hkInt64*, int)
void ArrayImpl::setAll(const std::int64_t* values, int n)
{
    setSize(n);
    for (int i = 0; i < n; ++i)
        setInt64(i, values[i]);
}

// @func 0x00812F38 ArrayOfTuplesImplementation::asArray
ArrayImpl* ArrayOfTuples::asArray(int index) const
{
    return new TupleView(this, index * m_tupleSize);
}

// @func 0x0081C1C8 ArrayOfTuplesImplementation::setArray
void ArrayOfTuples::setArray(int index, ArrayImpl* value)
{
    TupleView tuple(this, index * m_tupleSize);
    for (int i = 0; i < m_tupleSize; ++i) {
        switch (value->getType()->subType) {
        case hk::TypeManager::Byte:
            tuple.setInt(i, value->asInt(i));
            break;
        case hk::TypeManager::Real:
            tuple.setReal(i, value->asReal(i));
            break;
        case hk::TypeManager::Int:
            if (value->holdsInt64())
                tuple.setInt64(i, value->asInt64(i));
            else
                tuple.setInt(i, value->asInt(i));
            break;
        case hk::TypeManager::CString:
            tuple.setString(i, value->asString(i));
            break;
        case hk::TypeManager::Class:
        case hk::TypeManager::Pointer:
            tuple.setObject(i, value->asObject(i));
            break;
        default:
            break;
        }
    }
}

// The wrapper is kept and re-pointed by the next call.
// @func 0x00813B74 ArrayOfTuplesImplementation::getMemberArray
ArrayOfTuples* ArrayOfTuples::getMemberArray(const char* name)
{
    ArrayImpl* values = m_impl->getMemberArray(name);
    if (!m_memberArray) {
        m_memberArray = new ArrayOfTuples(m_world, nullptr, nullptr, m_tupleSize);
        m_memberArray->addReference();
    }
    if (values)
        values->addReference();
    if (m_memberArray->m_impl)
        m_memberArray->m_impl->removeReference();
    m_memberArray->m_impl = values;
    m_memberArray->m_type = values ? m_world->typeManager().makeTuple(values->getType(), m_tupleSize) : nullptr;
    return m_memberArray;
}

// @func 0x00812FE4 ArrayOfTuplesImplementation::View::getMemberArray
ArrayImpl* TupleView::getMemberArray(const char* name)
{
    return new TupleView(const_cast<ArrayOfTuples*>(m_owner)->getMemberArray(name), m_firstIndex);
}

} // namespace hk::data

// hkDataArrayImpl: the abstract array behind hkDataArray in Havok's tagfile / versioning
// data world, the reference counting every data-world object shares, and the tuple-array
// adaptor (ArrayOfTuplesImplementation) with its per-tuple View. The interface follows
// the console vtable order: type and size management first, then typed get/set pairs per
// element (+0x30 asVec .. +0x6C setArray).
// NOTE: names are taken from Havok 2011.3's hkDataObjectImpl.h where the slot's use
// confirms them; the typed pairs follow the same header's order.
#pragma once
#include <cstdint>

#include "middleware/havok/hkTypeManager.h"

namespace hk::data {

class WorldDict;
class ClassDict;
using Type = hk::TypeManager::Type;

// hkHalf: a float kept as its top 16 bits.
using Half = std::uint16_t;

// hkDataRefCounted: every array and object of the data world counts its references.
// External references are the ones handles (hkDataArray / hkDataObject) hold.
class DataRefCounted {
public:
    virtual ~DataRefCounted() = default;
    void addReference() { ++m_count; }
    void removeReference()
    {
        if (--m_count == 0)
            delete this;
    }
    void addExternalReference()
    {
        ++m_externalCount;
        ++m_count;
    }
    void removeExternalReference()
    {
        --m_externalCount;
        removeReference();
    }
    // References held by handles outside the data world.
    int getExternalReferenceCount() const { return m_externalCount; }

private:
    std::uint16_t m_externalCount = 0;   // +0x06
    int m_count = 0;                     // +0x08
};

struct MemberDecl;
class ArrayImpl;

// hkDataObjectImpl: reference counting plus the typed member reads a value copy
// needs (objects without members keep the empty defaults).
class ObjectImpl : public DataRefCounted {
public:
    virtual const float* asVec(const MemberDecl* const&) const { return nullptr; }
    virtual const char* asString(const MemberDecl* const&) const { return nullptr; }
    virtual float asReal(const MemberDecl* const&) const { return 0.0f; }
    virtual int asInt(const MemberDecl* const&) const { return 0; }
    virtual ObjectImpl* asObject(const MemberDecl* const&) const { return nullptr; }
    virtual ArrayImpl* asArray(const MemberDecl* const&) const { return nullptr; }

    virtual void setVec(const MemberDecl*, const float*, int) {}
    virtual void setString(const MemberDecl*, const char*) {}
    virtual void setReal(const MemberDecl*, float) {}
    virtual void setInt(const MemberDecl*, int) {}
    virtual void setInt64(const MemberDecl*, std::int64_t) {}
    virtual void setObject(const MemberDecl*, ObjectImpl*) {}
    virtual void setArray(const MemberDecl*, ArrayImpl*) {}
};

// hkDataObject::Value: one member of one object.
struct MemberValue {
    const ObjectImpl* object;
    const MemberDecl* member;

    // The declared type of the member.
    const Type* getType() const;
};

// Copies `source` into element `index` of `dest`, converting through the
// destination's element type (vectors for real tuples, arrays for other tuples).
void copyValue(ArrayImpl& dest, int index, const MemberValue& source);

// hkDataArrayImpl. Element kinds an array does not hold keep the base behaviour
// (reads give zero / null, writes are ignored; the console asserts there).
class ArrayImpl : public DataRefCounted {
public:
    virtual const Type* getType() const = 0;
    virtual void clear() = 0;
    virtual void reserve(int n) = 0;
    virtual void setSize(int n) = 0;
    virtual int getSize() const = 0;
    // The class of the elements of a struct array (null for the others).
    virtual const ClassDict* getClass() const { return nullptr; }
    virtual WorldDict* getWorld() const = 0;
    // For arrays of structs: the values one member has in all the elements, as an array.
    virtual ArrayImpl* getMemberArray(const char*) { return nullptr; }
    // Whether integer elements need 64 bits.
    virtual bool holdsInt64() const { return false; }

    virtual const float* asVec(int) const { return nullptr; }
    virtual void setVec(int, const float*) {}
    virtual const char* asString(int) const { return nullptr; }
    virtual void setString(int, const char*) {}
    virtual float asReal(int) const { return 0.0f; }
    virtual void setReal(int, float) {}
    virtual Half asHalf(int) const { return 0; }
    virtual void setHalf(int, Half) {}
    virtual int asInt(int) const { return 0; }
    virtual void setInt(int, int) {}
    virtual std::int64_t asInt64(int) const { return 0; }
    virtual void setInt64(int, std::int64_t) {}
    virtual ObjectImpl* asObject(int) const { return nullptr; }
    virtual void setObject(int, ObjectImpl*) {}
    virtual ArrayImpl* asArray(int) const { return nullptr; }
    virtual void setArray(int, ArrayImpl*) {}

    // Default bulk store: resize to n, then one setInt64 per element.
    void setAll(const std::int64_t* values, int n);
};

// An array of fixed-size tuples stored flat in one backing array: element j of tuple i
// lives at backing index i * tupleSize + j. Holds a reference on the backing array.
class ArrayOfTuples : public ArrayImpl {
public:
    ArrayOfTuples(WorldDict* world, const Type* type, ArrayImpl* impl, int tupleSize);
    ~ArrayOfTuples() override;

    // NOTE: the console asks the world's type manager for the tuple of the backing
    // array's element type each time; the port keeps the type it was built with.
    // @func 0x0081009C ArrayOfTuplesImplementation::getType
    const Type* getType() const override { return m_type; }
    WorldDict* getWorld() const override;
    void clear() override;
    void reserve(int numTuples) override;
    void setSize(int numTuples) override;
    int getSize() const override;
    // The class of the tuples' elements (null unless they are structs).
    const ClassDict* getClass() const override;
    // A new view of tuple `index` (owned by the caller's reference).
    ArrayImpl* asArray(int index) const override;
    // Stores the tuple `value`, element by element.
    void setArray(int index, ArrayImpl* value) override;
    ArrayOfTuples* getMemberArray(const char* name) override;

    // The backing array and the tuple width, for the per-tuple views.
    ArrayImpl* backing() const { return m_impl; }
    int tupleSize() const { return m_tupleSize; }

private:
    WorldDict* m_world;   // +0x0C
    ArrayImpl* m_impl;    // +0x10
    int m_tupleSize;      // +0x14
    ArrayOfTuples* m_memberArray = nullptr;   // +0x18: the array getMemberArray last returned
    const Type* m_type;
};

// One tuple of an ArrayOfTuples, seen as an array of its own: every element access is
// forwarded to the backing array, shifted by the tuple's first backing index.
class TupleView : public ArrayImpl {
public:
    TupleView(const ArrayOfTuples* owner, int firstIndex) : m_owner(owner), m_firstIndex(firstIndex) {}

    const Type* getType() const override;   // the tuple's element type
    void clear() override;
    // NOTE: a tuple has a fixed width; resizing a view does nothing.
    void reserve(int) override {}
    void setSize(int) override {}
    int getSize() const override;
    const ClassDict* getClass() const override;
    WorldDict* getWorld() const override;
    ArrayImpl* getMemberArray(const char* name) override;

    const float* asVec(int i) const override;
    void setVec(int i, const float* v) override;
    const char* asString(int i) const override;
    void setString(int i, const char* v) override;
    float asReal(int i) const override;
    void setReal(int i, float v) override;
    int asInt(int i) const override;
    void setInt(int i, int v) override;
    std::int64_t asInt64(int i) const override;
    void setInt64(int i, std::int64_t v) override;
    ObjectImpl* asObject(int i) const override;
    void setObject(int i, ObjectImpl* v) override;
    ArrayImpl* asArray(int i) const override;
    void setArray(int i, ArrayImpl* v) override;

    // Bulk stores of the first n elements, one typed set per element.
    void setAll(const std::uint8_t* values, int n);
    void setAll(const float* values, int n);
    void setAll(const std::int32_t* values, int n);

private:
    int backingIndex(int i) const { return m_firstIndex + i; }
    ArrayImpl* backing() const { return m_owner->backing(); }

    const ArrayOfTuples* m_owner;
    int m_firstIndex;
};

} // namespace hk::data

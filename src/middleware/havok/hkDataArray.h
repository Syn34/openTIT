// hkDataArrayImpl: the abstract array behind hkDataArray in Havok's tagfile / versioning
// data world, and the tuple-array adaptor (ArrayOfTuplesImplementation) with its
// per-tuple View. The interface follows the console vtable order: type and size
// management first, then typed get/set pairs per element.
// NOTE: names are taken from Havok 2011.3's hkDataObjectImpl.h where the slot's use
// confirms them (getType, clear, reserve, setSize, getSize, asString, asReal, asInt);
// the remaining typed pairs follow the same header's order.
#pragma once
#include <cstdint>

namespace hk::data {

class ObjectImpl;
class World;

// hkDataObject::Type (subset): a tuple type keeps its element type as its parent.
struct Type {
    std::uint32_t kind;
    const Type* parent;
};

class ArrayImpl {
public:
    virtual ~ArrayImpl() = default;

    virtual const Type* getType() const = 0;
    virtual void clear() = 0;
    virtual void reserve(int n) = 0;
    virtual void setSize(int n) = 0;
    virtual int getSize() const = 0;
    virtual const void* getClass() const { return nullptr; }
    virtual World* getWorld() const = 0;

    virtual const float* asVec(int index) const = 0;
    virtual void setVec(int index, const float* value) = 0;
    virtual const char* asString(int index) const = 0;
    virtual void setString(int index, const char* value) = 0;
    virtual float asReal(int index) const = 0;
    virtual void setReal(int index, float value) = 0;
    virtual int asInt(int index) const = 0;
    virtual void setInt(int index, int value) = 0;
    virtual std::int64_t asInt64(int index) const = 0;
    virtual void setInt64(int index, std::int64_t value) = 0;
    virtual ObjectImpl* asObject(int index) const = 0;
    virtual void setObject(int index, ObjectImpl* value) = 0;
    virtual ArrayImpl* asArray(int index) const = 0;
    virtual void setArray(int index, ArrayImpl* value) = 0;

    // Default bulk store: resize to n, then one setInt64 per element.
    void setAll(const std::int64_t* values, int n);
};

// An array of fixed-size tuples stored flat in one backing array: element j of tuple i
// lives at backing index i * tupleSize + j.
class ArrayOfTuples {
public:
    void clear();
    void reserve(int numTuples);
    void setSize(int numTuples);
    int getSize() const;
    // A new view of tuple `index` (owned by the caller's reference).
    class TupleView* asArray(int index);

    // The backing array and the tuple width, for the per-tuple views.
    ArrayImpl* backing() const { return m_impl; }
    int tupleSize() const { return m_tupleSize; }

    // Provided by the full implementation (reflection type and owning world).
    virtual const Type* getType() const = 0;
    virtual World* getWorld() const = 0;

protected:
    virtual ~ArrayOfTuples() = default;

private:
    ArrayImpl* m_impl = nullptr;
    int m_tupleSize = 1;
};

// One tuple of an ArrayOfTuples, seen as an array of its own: every element access is
// forwarded to the backing array, shifted by the tuple's first backing index.
class TupleView {
public:
    TupleView(ArrayOfTuples* owner, int firstIndex) : m_owner(owner), m_firstIndex(firstIndex) {}

    const Type* getType() const;   // the tuple's element type
    void clear();
    World* getWorld() const;

    const float* asVec(int i) const;
    void setVec(int i, const float* v);
    const char* asString(int i) const;
    void setString(int i, const char* v);
    float asReal(int i) const;
    void setReal(int i, float v);
    int asInt(int i) const;
    void setInt(int i, int v);
    std::int64_t asInt64(int i) const;
    void setInt64(int i, std::int64_t v);
    ObjectImpl* asObject(int i) const;
    void setObject(int i, ObjectImpl* v);
    ArrayImpl* asArray(int i) const;
    void setArray(int i, ArrayImpl* v);

    // Bulk stores of the first n elements, one typed set per element.
    void setAll(const std::uint8_t* values, int n);
    void setAll(const float* values, int n);
    void setAll(const std::int32_t* values, int n);

private:
    int backingIndex(int i) const { return m_firstIndex + i; }
    ArrayImpl* backing() const { return m_owner->backing(); }

    ArrayOfTuples* m_owner;
    int m_firstIndex;
};

} // namespace hk::data

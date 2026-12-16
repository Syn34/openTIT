// The dictionary ("Dict") implementation of Havok's tagfile data world: class
// descriptions (hkDataClassDict), the concrete element arrays (byte / real / variable
// width int / struct arrays) and the struct-array element objects. Only the parts the
// port's loader needs are modelled; members are named after their roles.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCachedHashMap.h"
#include "middleware/havok/hkDataArray.h"
#include "middleware/havok/hkMap.h"

namespace hk {
class MemoryAllocator;
class CachedStringMap;
}

namespace hk::data {

// hkClassMember::Type codes used to describe raw array storage.
enum class StorageType : int { UInt8 = 4, Int32 = 7, Int64 = 9, Real = 11 };

// hkDataArrayImpl::Storage: a raw view of an array's elements.
struct Storage {
    StorageType type;
    int tupleCount;   // always 1 for these arrays
    void* data;
    int size;
    int stride;       // bytes per element
};

// One member declaration of a class (0x18 bytes on the console).
struct MemberDecl {
    std::uint32_t name;   // interned name
    std::uint8_t pad04[0xC];
    const Type* type;     // +0x10
    // +0x14 the class's default value (null when there is none): an int64 for byte
    // and int members, a float for reals, the string itself for C strings and the
    // floats for real tuples.
    const void* defaultValue;
};

// hkDataClass::MemberInfo.
struct MemberInfo {
    std::uint32_t name;
    const void* owner;   // the declaring class, null when not known
    const Type* type;
    const void* defaultValue;
};

// A caller-owned output range: writes go to data[0 .. size).
template <typename T>
struct OutRange {
    T* data;
    int size;
};

// Reference counts every data-world object carries (hkDataRefCounted).
struct RefCounted {
    std::uint8_t pad00[6];
    std::uint16_t externalCount;   // +0x06
    int totalCount;                // +0x08

    void addExternalReference()
    {
        ++externalCount;
        ++totalCount;
    }
};

class ClassDict {
public:
    // Members of this class and all its parents.
    int getNumMembers() const;
    // Member `index` of this class's own declarations.
    void getDeclaredMemberInfo(int index, MemberInfo& infoOut) const;
    // Member `index` of the full list (base classes first).
    void getMemberInfo(int index, MemberInfo& infoOut) const;
    // All members, base classes first: each class fills the slice just before the
    // members of the classes derived from it.
    void getAllMemberInfo(OutRange<MemberInfo> out) const;
    // The same order, as member handles (pointers to the declarations).
    void getAllMemberHandles(OutRange<const MemberDecl*> out) const;
    // The handle of member `index` of the full list (base classes first).
    const MemberDecl* getMemberHandle(int index) const;

    void addReference() { ++m_refCount; }

    // The world's string pool: names are interned there so member handles compare by
    // pointer (hkDataWorldDict's hkCachedHashMap<hkStringMapOperations> at +0x50).
    hk::CachedStringMap& namePool() const { return m_owner->world->m_names; }

private:
    struct World {
        std::uint8_t pad00[0x50];
        hk::CachedStringMap m_names;   // +0x50
    };
    struct Owner {
        std::uint8_t pad00[8];
        World* world;   // +0x08
    };
    std::uint8_t pad00[8];
    int m_refCount;              // +0x08
    const Owner* m_owner;        // +0x0C
    std::uint8_t pad10[8];
    const ClassDict* m_parent;   // +0x18
    std::uint8_t pad1C[0xC];
    MemberDecl* m_members;       // +0x28
    int m_numMembers;            // +0x2C
};

// hkDataObjectDict: an object whose members follow its class.
class ObjectDict {
public:
    void getAllMemberHandles(OutRange<const MemberDecl*> out) const;

private:
    std::uint8_t pad00[0xC];
    const ClassDict* m_class;   // +0x0C
};


// --- element arrays ------------------------------------------------------------------

// Element storage shared by the concrete arrays: a Havok array whose buffer belongs to
// the world's allocator. The destructor gives the buffer back. Console layout: elements
// at +0x0C, world at +0x18, type at +0x1C (0x20 bytes).
template <typename T>
class StoredArray : public ArrayImpl {
public:
    StoredArray(WorldDict* world, const Type* type) : m_world(world), m_type(type) {}
    ~StoredArray() override;

    const Type* getType() const override;
    // Forgets the elements (the storage stays).
    void clear() override;
    // Make room for n elements (at least doubling the capacity when it has to grow).
    void reserve(int n) override;
    // Resize to n; new elements are zero.
    void setSize(int n) override;
    int getSize() const override;
    WorldDict* getWorld() const override;

protected:
    // hk::ArrayBase with typed access to its buffer.
    class Elements : public hk::ArrayBase {
    public:
        T* data() const { return static_cast<T*>(m_data); }
        void setSizeUnchecked(int n) { m_size = n; }
        void forget()
        {
            m_data = nullptr;
            m_size = 0;
            m_capacityAndFlags = kDontDeallocateFlag;
        }
    };

    hk::MemoryAllocator& allocator() const;

    Elements m_elements;            // +0x0C
    WorldDict* m_world = nullptr;   // +0x18
    const Type* m_type = nullptr;   // +0x1C
};

class ByteArray : public StoredArray<std::uint8_t> {
public:
    using StoredArray::StoredArray;
    ~ByteArray() override;
    int getUnderlyingStorage(Storage& out) const;
    int asInt(int index) const override;
    void setInt(int index, int value) override;
    void setInt64(int index, std::int64_t value) override;
};

class RealArray : public StoredArray<float> {
public:
    using StoredArray::StoredArray;
    ~RealArray() override;
    int getUnderlyingStorage(Storage& out) const;
    float asReal(int index) const override;
    void setReal(int index, float value) override;
};

// An array of strings; each element is the array's own copy.
class CstringArray : public StoredArray<char*> {
public:
    using StoredArray::StoredArray;
    ~CstringArray() override;
    const char* asString(int index) const override;
    void setString(int index, const char* value) override;
};
// BasicArrayImplementation<hkDataObjectImpl*>: the storage of an array of objects.
class BasicArrayOfObjects : public StoredArray<DataRefCounted*> {
public:
    using StoredArray::StoredArray;
    ~BasicArrayOfObjects() override;
};
// Arrays of referenced objects / arrays: storing an element takes a reference on it
// and drops the one on the element it replaces.
class PointerArray : public BasicArrayOfObjects {
public:
    using BasicArrayOfObjects::BasicArrayOfObjects;
    // Releases every element before the storage goes.
    ~PointerArray() override;
    ObjectImpl* asObject(int index) const override;
    void setObject(int index, ObjectImpl* object) override;
};
// BasicArrayImplementation<hkDataArrayImpl*>: the storage of an array of arrays.
class BasicArrayOfArrays : public StoredArray<DataRefCounted*> {
public:
    using StoredArray::StoredArray;
    ~BasicArrayOfArrays() override;
};
class ArrayArray : public BasicArrayOfArrays {
public:
    using BasicArrayOfArrays::BasicArrayOfArrays;
    // Releases every element before the storage goes.
    ~ArrayArray() override;
    // Drops this array's reference on every element. NOTE: the slots keep their values
    // and the size stays, as on the console.
    void clear() override;
    // Shrinking releases the elements that are cut off.
    void setSize(int n) override;
    void setArray(int index, ArrayImpl* array) override;
};
// Fixed-width real tuples (the tuple size comes from the type) stored flat.
class VecArray : public StoredArray<float> {
public:
    using StoredArray::StoredArray;
    ~VecArray() override;
    // Sizes count tuples.
    void reserve(int n) override;
    void setSize(int n) override;
    int getSize() const override;
    int getUnderlyingStorage(Storage& out) const;
    const float* asVec(int index) const override;
    void setVec(int index, const float* value) override;
    // A real-array view of tuple `index` (owned by the caller's reference).
    ArrayImpl* asArray(int index) const override;

private:
    int tupleSize() const { return m_type->getTupleSize(); }
};

// NOTE: two further classes derive from the real and byte arrays (their vtables are
// installed before the base ones in the destructors); their names are not recorded.
class DerivedRealArray : public RealArray {
public:
    using RealArray::RealArray;
    ~DerivedRealArray() override;
};
class DerivedByteArray : public ByteArray {
public:
    using ByteArray::ByteArray;
    ~DerivedByteArray() override;
};

// A real array that views storage owned by someone else (a tuple of a VecArray).
class RealArrayView : public ArrayImpl {
public:
    RealArrayView(WorldDict* world, float* data, int size) : m_world(world), m_data(data), m_size(size) {}

    const Type* getType() const override;
    // NOTE: the viewed storage has a fixed size; these do nothing.
    void clear() override {}
    void reserve(int) override {}
    void setSize(int) override {}
    int getSize() const override;
    WorldDict* getWorld() const override;
    float asReal(int index) const override;
    void setReal(int index, float value) override;

    int getUnderlyingStorage(Storage& out) const;
    // Copies n reals into the viewed storage.
    void setAll(const float* values, int n);

private:
    WorldDict* m_world;   // +0x0C
    float* m_data;        // +0x10
    int m_size;           // +0x14
};

// A Havok array whose buffer belongs to a data world's allocator, growing the way the
// data-world arrays do (at least doubling).
template <typename T>
class WorldElements : public hk::ArrayBase {
public:
    T* data() const { return static_cast<T*>(m_data); }
    void setSizeUnchecked(int n) { m_size = n; }
    // Gives the buffer back to `alloc` and leaves the array empty and not owning.
    void release(hk::MemoryAllocator& alloc)
    {
        m_size = 0;
        if (!(m_capacityAndFlags & kDontDeallocateFlag))
            alloc.bufFree(m_data, int(capacity() * sizeof(T)));
        m_data = nullptr;
        m_capacityAndFlags = kDontDeallocateFlag;
    }
    void reserve(hk::MemoryAllocator& alloc, int n)
    {
        const int cap = capacity();
        if (cap < n)
            hk::ArrayBase::reserve(alloc, n > 2 * cap ? n : 2 * cap, int(sizeof(T)));
    }
    // Resize to n; new elements are zero.
    void setSize(hk::MemoryAllocator& alloc, int n)
    {
        reserve(alloc, n);
        for (int i = m_size; i < n; ++i)
            data()[i] = T{};
        m_size = n;
    }
};

// Integers kept 32 bits wide until a value needs 64 bits.
class VariableIntArray : public ArrayImpl {
public:
    enum Width : int { kNarrow = 0, kWide = 1 };

    explicit VariableIntArray(WorldDict* world) : m_world(world) {}
    // Both storages go back to the world's allocator.
    ~VariableIntArray() override;

    const Type* getType() const override;
    // Empties the array and goes back to 32-bit storage.
    void clear() override;
    // Room for n integers in the storage of the current width.
    void reserve(int n) override;
    // Resize to n (new integers are zero); an emptied array also drops its
    // modified mark.
    void setSize(int n) override;
    int getSize() const override;
    WorldDict* getWorld() const override;
    int asInt(int index) const override;
    void setInt(int index, int value) override;
    std::int64_t asInt64(int index) const override;
    // Storing a 64-bit value widens the whole array first.
    void setInt64(int index, std::int64_t value) override;

    int getUnderlyingStorage(Storage& out) const;
    // Bytes per stored element.
    int getUnderlyingIntegerSize() const;
    Width width() const;

private:
    hk::MemoryAllocator& allocator() const;

    WorldDict* m_world = nullptr;   // +0x0C
    Width m_width = kNarrow;        // +0x10
    WorldElements<std::int32_t> m_ints;       // +0x14
    WorldElements<std::int64_t> m_wideInts;   // +0x20
    bool m_modified = false;        // +0x2C
};

// An array of structs stored as one array per member ("columns"). Console layout:
// columns at +0x0C, class at +0x18, type at +0x1C, size at +0x20, world at +0x24.
class StructArray : public ArrayImpl {
public:
    struct Column {
        const MemberDecl* member;   // the member handle
        ArrayImpl* array;
    };

    // The element object of one struct: members are found through the array's columns.
    class Object : public ObjectImpl {
    public:
        Object(StructArray* array, int index) : m_array(array), m_index(index) {}
        bool hasMember(const MemberDecl* const& member) const;
        bool hasMember(const char* name) const;
        // The handle of the member called `name`: struct-array columns are keyed by the
        // interned name, so this interns `name` in the world's pool (null for no name).
        const MemberDecl* getMemberHandle(const char* name) const;
        bool isValid(int iterator) const;
        const MemberDecl* getMemberHandle(int iterator) const;
        struct Value {
            const Object* object;
            const MemberDecl* member;
        };
        Value getMemberValue(int iterator) const;
        static void getMemberInfo(const MemberDecl* member, MemberInfo& infoOut);
        void getAllMemberHandles(OutRange<const MemberDecl*> out) const;

        // Typed member access: each goes to this struct's slot of the member's column
        // (the column is added on first use).
        const float* asVec(const MemberDecl* const& member) const override;
        const char* asString(const MemberDecl* const& member) const override;
        float asReal(const MemberDecl* const& member) const override;
        Half asHalf(const MemberDecl* const& member) const;
        int asInt(const MemberDecl* const& member) const override;
        std::int64_t asInt64(const MemberDecl* const& member) const;
        ObjectImpl* asObject(const MemberDecl* const& member) const override;
        ArrayImpl* asArray(const MemberDecl* const& member) const override;
        void setVec(const MemberDecl* const& member, const float* value);
        void setString(const MemberDecl* const& member, const char* value);
        void setReal(const MemberDecl* const& member, float value);
        void setHalf(const MemberDecl* const& member, Half value);
        void setInt(const MemberDecl* const& member, int value);
        void setInt(const MemberDecl* const& member, std::int16_t value);
        void setInt(const MemberDecl* const& member, std::int8_t value);
        void setInt64(const MemberDecl* const& member, std::int64_t value);
        void setObject(const MemberDecl* const& member, ObjectImpl* value);
        void setArray(const MemberDecl* const& member, ArrayImpl* value);
        // Copies another object's member into this struct's slot of `member`.
        void setValue(const MemberDecl* const& member, const MemberValue& value);

    private:
        ArrayImpl& column(const MemberDecl* const& member) const;

        StructArray* m_array;   // +0x0C
        int m_index;            // +0x10
    };

    // Starts with `size` structs and no columns.
    StructArray(WorldDict* world, const Type* type, ClassDict* cls, int size = 0);
    ~StructArray() override;

    const Type* getType() const override;
    void clear() override;
    void reserve(int n) override;
    void setSize(int n) override;
    int getSize() const override;
    const ClassDict* getClass() const override;
    WorldDict* getWorld() const override;
    // A new element object for struct `index` (owned by the caller's reference).
    Object* asObject(int index) const override;

    // The column of `member`, added (sized to the array) when there is none yet.
    int findOrAddColumn(const MemberDecl* const& member);
    // Adds a column for `member` holding `size` elements, filled with the member's
    // default value when the class gives one. Returns the column index, or -1 for a
    // void member.
    int addColumn(const MemberDecl* member, int size);

private:
    friend class Object;
    hk::Array<Column> m_columns;    // +0x0C
    ClassDict* m_class;             // +0x18
    const Type* m_type;             // +0x1C
    int m_size = 0;                 // +0x20
    WorldDict* m_world;             // +0x24
};

// hkDataClass / hkDataObject handles hand out an external reference on the impl.
template <typename Impl>
struct Handle {
    Impl* impl;
};

class WorldDict {
public:
    // A handle to `impl` (an external reference is added when it is not null).
    static Handle<RefCounted> wrapClass(RefCounted* impl);
    // The class of an object, as a handle. NOTE: name inferred from the access path
    // (object -> its type record -> class impl).
    struct ObjectRecord {
        std::uint8_t pad00[0x30];
        RefCounted* classImpl;   // +0x30
    };
    struct ObjectRef {
        std::uint8_t pad00[8];
        const ObjectRecord* record;   // +0x08
    };
    static Handle<RefCounted> findObjectClass(const ObjectRef& object);

    // The class registered under `name` (null for no name or an unknown one).
    ClassDict* findClass(const char* name) const;
    // Appends every class of the world to `classesOut`.
    void findAllClasses(hk::Array<ClassDict*>& classesOut) const;

    // A new, empty array for elements of `type` holding `size` elements (null for the
    // void type, or a class / pointer type naming an unknown class).
    ArrayImpl* newArray(const Type* type, int size);

    hk::MemoryAllocator& allocator() const { return *m_allocator; }
    // NOTE: the console keeps these in its type manager; the port shares one terminal
    // type per kind.
    const Type* intType() const;
    const Type* realType() const;

    // Remembers that `array` stores structs of its class, so class edits can reach it.
    void trackStructArray(StructArray* array);

private:
    struct Tracker {
        std::uint8_t pad00[4];
        hk::CachedStringMap* classesByName;   // NOTE: embedded at +0x04 on the console
        std::uint8_t pad08[0x68];
        // class -> set of the struct arrays of that class (a map used as a set).
        hk::HashMap<std::uint64_t> structArraysByClass;   // +0x70
    };
    std::uint8_t pad00[8];
    Tracker* m_tracker;                     // +0x08
    hk::MemoryAllocator* m_allocator;       // +0x0C
};

} // namespace hk::data

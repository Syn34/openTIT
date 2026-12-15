// The dictionary ("Dict") implementation of Havok's tagfile data world: class
// descriptions (hkDataClassDict), the concrete element arrays (byte / real / variable
// width int / struct arrays) and the struct-array element objects. Only the parts the
// port's loader needs are modelled; members are named after their roles.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCachedHashMap.h"

namespace hk {
class MemoryAllocator;
class CachedStringMap;
}

namespace hk::data {

class ArrayImpl;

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
    std::uint32_t type;   // +0x10
    std::uint32_t defaultValue;   // +0x14 non-zero when the class supplies a default
};

// hkDataClass::MemberInfo.
struct MemberInfo {
    std::uint32_t name;
    const void* owner;   // the declaring class, null when not known
    std::uint32_t type;
    std::uint32_t defaultValue;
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
    std::uint8_t pad00[0xC];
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

// Reference counting of the data-world objects the object and array arrays hold.
class DataRefCounted {
public:
    virtual ~DataRefCounted() = default;
    void addReference() { ++m_count; }
    void removeReference()
    {
        if (--m_count == 0)
            delete this;
    }

private:
    int m_count = 1;   // +0x08
};

// The data world an array belongs to; its allocator owns the arrays' element buffers.
struct DataWorld {
    std::uint8_t pad00[0xC];
    hk::MemoryAllocator* allocator;   // +0x0C
};

// Element storage shared by the concrete arrays: a Havok array whose buffer belongs to
// the world's allocator. The destructor gives the buffer back.
template <typename T>
class StoredArray {
public:
    virtual ~StoredArray();

    // Make room for n elements (at least doubling the capacity when it has to grow).
    void reserve(int n);
    // Resize to n; new elements are zero.
    void setSize(int n);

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

    hk::MemoryAllocator& allocator() const { return *m_world->allocator; }

    Elements m_elements;            // +0x0C
    DataWorld* m_world = nullptr;   // +0x18
};

class ByteArray : public StoredArray<std::uint8_t> {
public:
    ~ByteArray() override;
    int getUnderlyingStorage(Storage& out) const;
};

class RealArray : public StoredArray<float> {
public:
    ~RealArray() override;
    int getUnderlyingStorage(Storage& out) const;
};

// Arrays of strings, object pointers, nested arrays and 4-float vectors.
class CstringArray : public StoredArray<char*> {
public:
    ~CstringArray() override;
};
// BasicArrayImplementation<hkDataObjectImpl*>: the storage of an array of objects.
class BasicArrayOfObjects : public StoredArray<DataRefCounted*> {
public:
    ~BasicArrayOfObjects() override;
};
// Arrays of referenced objects / arrays: storing an element takes a reference on it
// and drops the one on the element it replaces.
class PointerArray : public BasicArrayOfObjects {
public:
    // Releases every element before the storage goes.
    ~PointerArray() override;
    void setObject(int index, DataRefCounted* object);
};
// BasicArrayImplementation<hkDataArrayImpl*>: the storage of an array of arrays.
class BasicArrayOfArrays : public StoredArray<DataRefCounted*> {
public:
    ~BasicArrayOfArrays() override;
};
class ArrayArray : public BasicArrayOfArrays {
public:
    // Releases every element before the storage goes.
    ~ArrayArray() override;
    // Shrinking releases the elements that are cut off.
    void setSize(int n);
    void setArray(int index, DataRefCounted* array);
    // Drops this array's reference on every element (the slots keep their values).
    // NOTE: slot 3 of the vtable; the name is inferred.
    void releaseElements();
};
class VecArray : public StoredArray<float> {
public:
    ~VecArray() override;
};

// NOTE: two further classes derive from the real and byte arrays (their vtables are
// installed before the base ones in the destructors); their names are not recorded.
class DerivedRealArray : public RealArray {
public:
    ~DerivedRealArray() override;
};
class DerivedByteArray : public ByteArray {
public:
    ~DerivedByteArray() override;
};

// A real array that views storage owned by someone else.
class RealArrayView {
public:
    int getUnderlyingStorage(Storage& out) const;
    // Copies n reals into the viewed storage.
    void setAll(const float* values, int n);

private:
    std::uint8_t pad00[0x10];
    float* m_data;   // +0x10
    int m_size;
};

// A Havok array whose buffer belongs to a data world's allocator, growing the way the
// data-world arrays do (at least doubling).
template <typename T>
class WorldElements : public hk::ArrayBase {
public:
    T* data() const { return static_cast<T*>(m_data); }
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
class VariableIntArray {
public:
    enum Width : int { kNarrow = 0, kWide = 1 };

    // Both storages go back to the world's allocator.
    virtual ~VariableIntArray();
    int getUnderlyingStorage(Storage& out) const;
    void setInt(int index, int value);
    virtual void setInt64(int index, std::int64_t value);
    // Room for n integers in the storage of the current width.
    void reserve(int n);
    // Resize to n (new integers are zero); an emptied array also drops its
    // modified mark.
    void setSize(int n);

private:
    hk::MemoryAllocator& allocator() const { return *m_world->allocator; }

    std::uint8_t pad04[8];
    DataWorld* m_world = nullptr;   // +0x0C
    int m_width = kNarrow;          // +0x10
    WorldElements<std::int32_t> m_ints;       // +0x14
    WorldElements<std::int64_t> m_wideInts;   // +0x20
    bool m_modified = false;        // +0x2C
};

// An array of structs stored as one array per member ("columns").
class StructArray {
public:
    struct Column {
        const MemberDecl* member;   // the member handle
        ArrayImpl* array;
    };

    void clear();
    void reserve(int n);
    void setSize(int n);

    class Object;
    // A new element object for struct `index` (owned by the caller's reference).
    Object* asObject(int index);

    // The element object of one struct: members are found through the array's columns.
    class Object {
    public:
        Object(const StructArray* array, int index) : m_array(array), m_index(index) {}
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

    private:
        const StructArray* m_array;   // +0x0C
        int m_index;                  // +0x10
    };

private:
    friend class Object;
    std::uint8_t pad00[0xC];
    Column* m_columns;      // +0x0C
    int m_numColumns;       // +0x10
    std::uint8_t pad14[4];
    const ClassDict* m_class;   // +0x18
    std::uint8_t pad1C[4];
    int m_size;             // +0x20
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
    const void* findClass(const char* name) const;

private:
    struct Tracker {
        std::uint8_t pad00[4];
        hk::CachedStringMap* classesByName;   // NOTE: embedded at +0x04 on the console
    };
    std::uint8_t pad00[8];
    const Tracker* m_tracker;   // +0x08
};

} // namespace hk::data

// The dictionary ("Dict") implementation of Havok's tagfile data world: class
// descriptions (hkDataClassDict), the concrete element arrays (byte / real / variable
// width int / struct arrays) and the struct-array element objects. Only the parts the
// port's loader needs are modelled; members are named after their roles.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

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
    const char* nameString = nullptr;   // the interned string behind `name`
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

// hkDataClass::Cinfo: what a new class is built from.
class WorldDict;
struct ClassCinfo {
    struct Member {
        const char* name;
        const Type* type;
        const void* defaultValue = nullptr;   // as MemberDecl::defaultValue
    };
    const char* name = nullptr;
    int version = 0;
    const char* parent = nullptr;   // the parent class's name, or null
    std::vector<Member> members;

    // Whether no member name occurs twice, here or in the parent class of `world`.
    // Values are filed by name, so the file readers refuse classes where this fails.
    bool hasUniqueMemberNames(const WorldDict& world) const;
};

class ClassDict {
public:
    // A class of `world` built from `cinfo`: the name and member names are interned
    // in the world's name pool, the parent (looked up by name) is referenced.
    ClassDict(WorldDict* world, const ClassCinfo& cinfo);
    // Drops the parent reference and the class's own name.
    ~ClassDict();
    ClassDict(const ClassDict&) = delete;
    ClassDict& operator=(const ClassDict&) = delete;

    const char* getName() const { return m_name; }
    int getVersion() const { return m_version; }
    const ClassDict* getParent() const { return m_parent; }
    int getNumDeclaredMembers() const { return m_numMembers; }
    int getReferenceCount() const { return m_refCount; }
    // Index of the own declaration called `name` (interned id), or -1.
    int findDeclaredMember(std::uint32_t name) const;

    // Members of this class and all its parents.
    int getNumMembers() const;
    // Member `index` of this class's own declarations.
    void getDeclaredMemberInfo(int index, MemberInfo& infoOut) const;
    // All of this class's own declarations, in order.
    void getAllDeclaredMemberInfo(OutRange<MemberInfo> out) const;
    // Member `index` of the full list (base classes first).
    void getMemberInfo(int index, MemberInfo& infoOut) const;
    // All members, base classes first: each class fills the slice just before the
    // members of the classes derived from it.
    void getAllMemberInfo(OutRange<MemberInfo> out) const;
    // The same order, as member handles (pointers to the declarations).
    void getAllMemberHandles(OutRange<const MemberDecl*> out) const;
    // The handle of member `index` of the full list (base classes first).
    const MemberDecl* getMemberHandle(int index) const;
    // Index of the member called `name` in this class's own / in the full list, or -1.
    int getDeclaredMemberIndexByName(const char* name) const;
    int getMemberIndexByName(const char* name) const;
    // Whether this class is `other` or one of its parents (compared by name, so the two may
    // belong to different worlds).
    bool isSuperClass(const ClassDict* other) const;

    void addReference() { ++m_refCount; }
    // NOTE: the console deletes the class through its vtable when the count reaches
    // zero; classes belong to the world for their whole life in the port.
    void removeReference() { --m_refCount; }
    // The declaration of the member called `name` (interned) in this class or its
    // parents, or null.
    const MemberDecl* findMemberByName(std::uint32_t name) const;

    // The world's string pool: names are interned there so member handles compare by
    // pointer (hkDataWorldDict's hkCachedHashMap<hkStringMapOperations>).
    hk::CachedStringMap& namePool() const;
    WorldDict& world() const { return *m_owner; }

private:
    friend class WorldDict;
    // Points m_members at the storage again after it changed.
    void syncMembers();

    int m_refCount = 0;                 // +0x08
    WorldDict* m_owner;                 // +0x0C
    char* m_name = nullptr;             // +0x10 (a referenced name object on the console)
    int m_version = 0;                  // +0x14
    ClassDict* m_parent = nullptr;      // +0x18 referenced
    std::vector<MemberDecl> m_memberStorage;
    MemberDecl* m_members = nullptr;    // +0x28
    int m_numMembers = 0;               // +0x2C
};

// hkDataObjectDict: an object whose members follow its class. Only members that were
// set have a value record; the rest read as the class's defaults. Values are typed by
// the member's declaration: strings are owned copies, objects and arrays referenced.
class ObjectDict : public ObjectImpl {
public:
    // Holds a reference on `cls`.
    ObjectDict(const ClassDict* cls, bool createdDuringPatching);
    // Releases every value as its member's type says, then the class.
    ~ObjectDict() override;

    const ClassDict* getClass() const { return m_class; }
    // Swaps the class, moving the reference held on it.
    void setClass(const ClassDict* cls);
    bool createdDuringPatching() const { return m_createdDuringPatching; }
    void getAllMemberHandles(OutRange<const MemberDecl*> out) const;
    // Frees / releases every stored value and forgets them (members read as defaults).
    void releaseAllValues();
    // Releases and forgets the value stored under the member id `name` (typed `type`).
    // Whether the member called `name` has a value or its class gives it a default.
    bool hasMember(const char* name) const;
    // The value of the member called `name`; both parts are null when the class has none.
    MemberValue getMemberValue(const char* name) const;
    void removeValue(std::uint32_t name, const Type* type);
    // The value stored under `oldName` is filed under `newName` from now on.
    void renameValue(std::uint32_t oldName, std::uint32_t newName);

    // Member stores (hkDataObjectImpl::assign overloads). Each finds or adds the
    // member's record and drops the value it held before.
    void setArray(const MemberDecl* member, ArrayImpl* value) override;
    // NOTE: the console only stores an object whose type equals the member's pointee
    // type (or any class object for a member of generic class type); the port's data
    // objects carry no type, so the object is stored as given.
    void setObject(const MemberDecl* member, ObjectImpl* value) override;
    void setString(const MemberDecl* member, const char* value) override;
    void setReal(const MemberDecl* member, float value) override;
    // Stored as the float whose upper 16 bits are the half.
    void setHalf(const MemberDecl* member, Half value);
    // Integers go in as reals for real members and as 64-bit integers for byte / int
    // members; other members keep their record untouched.
    void setInt(const MemberDecl* member, int value) override;
    void setInt64(const MemberDecl* member, std::int64_t value) override;
    // Real tuples: `count` reals are copied into the member's own real array.
    void setVec(const MemberDecl* member, const float* values, int count) override;
    // Copies the member `source.member` of another dictionary object into `member`.
    void setValue(const MemberDecl* member, const MemberValue& source);

    // Member reads. A member without a record gets one holding the class's default
    // first (arrays and tuples a new array, class members a new object).
    float asReal(const MemberDecl* const& member) const override;
    const char* asString(const MemberDecl* const& member) const override;
    ObjectImpl* asObject(const MemberDecl* const& member) const override;
    ArrayImpl* asArray(const MemberDecl* const& member) const override;
    // Byte and int members; anything else reads as zero.
    std::int64_t asInt64(const MemberDecl* const& member) const;
    int asInt(const MemberDecl* const& member) const override { return int(asInt64(member)); }
    // The reals of a real tuple, or null when it holds fewer than `count`.
    const float* asVec(const MemberDecl* const& member, int count) const;
    const float* asVec(const MemberDecl* const& member) const override
    {
        return asVec(member, member->type->getTupleSize());
    }

private:
    union Value {
        std::int64_t i;
        float r;
        char* s;
        DataRefCounted* ref;
    };
    struct Record {
        std::uint32_t name;   // the member's interned name
        Value value;
    };
    // The record of `member` with its old value released (a new zero record if absent).
    Value& resetValue(const MemberDecl* member);
    // The value of `member`, its record filled with the default when it had none.
    Value& valueOrDefault(const MemberDecl* member) const;
    Value defaultValueOf(const MemberDecl* member) const;
    // Frees / releases `value` as a value of `type`.
    static void releaseValue(const Type* type, Value& value);

    const ClassDict* m_class;              // +0x0C
    mutable hk::Array<Record> m_values;    // +0x10 (world allocator on the console)
    bool m_createdDuringPatching;          // +0x1C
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
    // Bulk store (the hkUint8 overload of hkDataArrayImpl::setAll): the array becomes
    // a copy of values[0 .. n).
    void setAll(const std::uint8_t* values, int n);
};

class RealArray : public StoredArray<float> {
public:
    using StoredArray::StoredArray;
    ~RealArray() override;
    int getUnderlyingStorage(Storage& out) const;
    float asReal(int index) const override;
    void setReal(int index, float value) override;
    // Bulk store: the array becomes a copy of values[0 .. n).
    void setAll(const float* values, int n);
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
    ArrayImpl* asArray(int index) const override;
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
    // Bulk store of n tuples given as n * tupleSize reals.
    void setAll(const float* values, int numTuples);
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
    // Bulk store of 32-bit values: drops any 64-bit storage and goes back to the
    // narrow width.
    void setAll(const std::int32_t* values, int n);
    // Bytes per stored element.
    int getUnderlyingIntegerSize() const;
    Width width() const;
    bool holdsInt64() const override { return m_width == kWide; }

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
        // The handle of the member called `name` (null for no name or an unknown one).
        const MemberDecl* getMemberHandle(const char* name) const;
        bool isValid(int iterator) const;
        const MemberDecl* getMemberHandle(int iterator) const;
        struct Value {
            const Object* object;
            const MemberDecl* member;
        };
        Value getMemberValue(int iterator) const;
        // The value of the member called `name`; both parts are null when the class has none.
        Value getMemberValue(const char* name) const;
        static void getMemberInfo(const MemberDecl* member, MemberInfo& infoOut);
        void getAllMemberHandles(OutRange<const MemberDecl*> out) const;
        // The class of the struct: the element class of its array.
        const ClassDict* getClass() const;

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
        void setVec(const MemberDecl* member, const float* values, int count) override;
        void setString(const MemberDecl* member, const char* value) override;
        void setReal(const MemberDecl* member, float value) override;
        void setHalf(const MemberDecl* const& member, Half value);
        using ObjectImpl::setInt;
        void setInt(const MemberDecl* member, int value) override;
        void setInt(const MemberDecl* member, std::int16_t value);
        void setInt(const MemberDecl* member, std::int8_t value);
        void setInt64(const MemberDecl* member, std::int64_t value) override;
        void setObject(const MemberDecl* member, ObjectImpl* value) override;
        void setArray(const MemberDecl* member, ArrayImpl* value) override;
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
    // Copies every column's member of `object` into struct `index`.
    void setObject(int index, ObjectImpl* object) override;

    // The column of `member`, added (sized to the array) when there is none yet.
    ArrayImpl* getMemberArray(const char* name) override;

    int findOrAddColumn(const MemberDecl* const& member);
    // Column access for class edits.
    int getNumColumns() const { return m_columns.size(); }
    const MemberDecl* getColumnMember(int column) const { return m_columns[column].member; }
    void setColumnMember(int column, const MemberDecl* member) { m_columns[column].member = member; }
    // Drops column `column` and the values it held.
    void removeColumn(int column);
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
    // A world whose arrays and objects take their memory from `allocator`.
    explicit WorldDict(hk::MemoryAllocator& allocator);
    // The same on the container heap.
    WorldDict();
    ~WorldDict();
    WorldDict(const WorldDict&) = delete;
    WorldDict& operator=(const WorldDict&) = delete;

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
    // A new array for an array or tuple member of `object`, already stored in it (null when
    // the element type cannot be made).
    ArrayImpl* newArray(ObjectImpl& object, const MemberDecl* member, const MemberInfo& info);
    // This world's class called `name`; a missing one is copied from `source` with the
    // classes its members use.
    ClassDict* copyClass(const char* name, const WorldDict& source);

    hk::MemoryAllocator& allocator() const { return *m_allocator; }
    hk::TypeManager& typeManager() const { return *m_typeManager; }
    const Type* intType() const;
    const Type* realType() const;

    // Remembers that `array` stores structs of its class, so class edits can reach it.
    void trackStructArray(StructArray* array);
    void untrackStructArray(StructArray* array);

private:
    // The world's object tracker (hkDataWorldDict::ObjectTracker).
    struct Tracker {
        hk::CachedStringMap classesByNameStorage;            // +0x04
        hk::CachedStringMap* classesByName = &classesByNameStorage;
        hk::CachedStringMap names;                           // +0x50: interned member names
        // class -> set of the struct arrays of that class (a map used as a set).
        hk::HashMap<std::uint64_t> structArraysByClass;   // +0x70

        // Every object made by the world. Slots are chained per class through
        // `previous` (the class's earlier object); free slots are chained through it too.
        struct TrackedObject {
            ObjectDict* object;
            int previous;
        };
        ObjectDict* firstObject = nullptr;                // +0x30: the top level object
        hk::Array<TrackedObject> objects;                 // +0x34
        hk::HashMap<std::uint64_t> lastObjectOfClass;     // +0x40: class -> slot
        int firstFreeSlot = -1;                           // +0x4C

        // Records `object` as the newest object of its class.
        void trackObject(ObjectDict* object);
        // Records `object` as the newest object of `cls` (whatever class it reports).
        void trackObject(ObjectDict* object, const ClassDict* cls);
        // Takes `object` out of the chain of `cls` (its slot goes to the free list).
        // Returns false when `object` was not filed under `cls`.
        bool untrackObject(ObjectDict* object, const ClassDict* cls);
    };

public:
    // A new object of `cls` (holding a reference for the caller), tracked by the world.
    // The first object made becomes the world's top level object.
    ObjectDict* newObject(const ClassDict* cls, bool createdDuringPatching);
    // The world's first (top level) object, or null.
    ObjectDict* getContents() const { return m_tracker->firstObject; }
    // Gives `object` the class `newClass` (versioning changes an object's class) and
    // files it with the objects of its new class.
    void castObject(ObjectDict* object, const ClassDict* newClass);

    // Class edits. newClass registers a class built from `cinfo` (the world owns it);
    // an existing class of that name is returned instead.
    ClassDict* newClass(const ClassCinfo& cinfo);
    // Takes every object of `cls` and of the classes derived from it out of the world
    // (their values are released); objects still held from outside are reported.
    void removeObjectsOfClass(const ClassDict* cls);
    // Removes `cls`, the classes derived from it and all their objects.
    void removeClass(ClassDict* cls);

private:
    // removeClass's work: derived classes first, then the objects, then the class.
    void removeClassTree(ClassDict* cls);
    // The struct arrays tracked for `cls` and the classes derived from it.
    std::vector<StructArray*> structArraysOf(const ClassDict* cls) const;

public:
    // The classes whose parent is `cls`.
    void findDerivedClasses(const ClassDict* cls, std::vector<ClassDict*>& out) const;
    // Registers `cls` under `newName` (class types follow the class's name).
    void renameClass(ClassDict* cls, const char* newName);
    // Makes `parent` (or nothing) the class `cls` derives from.
    void setClassParent(ClassDict* cls, ClassDict* parent);
    void setClassVersion(ClassDict* cls, int version);
    // Appends a member declaration to `cls` (an existing declaration of that name in
    // `cls` is replaced). Objects read the default until they store a value.
    void addClassMember(ClassDict* cls, const char* name, const Type* type, const void* defaultValue);
    // Changes the default of `cls`'s own member `name`.
    void setClassMemberDefault(ClassDict* cls, const char* name, const void* defaultValue);
    // Drops `cls`'s own member `name`: the values objects (and struct arrays) of the
    // class and its derived classes stored for it go too.
    void removeClassMember(ClassDict* cls, const char* name);
    // Renames `cls`'s own member `oldName`; stored values follow the new name.
    void renameClassMember(ClassDict* cls, const char* oldName, const char* newName);
    // The objects of the class called `name` (and, with includeDerived, of the classes
    // derived from it), appended to `out`.
    void findObjectsOfClass(const char* name, bool includeDerived, std::vector<ObjectDict*>& out) const;
    void findObjectsByBaseClass(const char* name, std::vector<ObjectDict*>& out) const;
    void findObjectsByExactClass(const char* name, std::vector<ObjectDict*>& out) const;

private:
    friend class ClassDict;
    // NOTE: the console also keeps its hkTypeManager at +0x10 and a second tracked
    // list (tracker +0x14 .. +0x2C) used when objects change class; the port's terminal
    // types are shared statics.
    Tracker* m_tracker = nullptr;           // +0x08
    hk::MemoryAllocator* m_allocator;       // +0x0C
    std::unique_ptr<hk::TypeManager> m_typeManager = std::make_unique<hk::TypeManager>();   // +0x10
};

} // namespace hk::data

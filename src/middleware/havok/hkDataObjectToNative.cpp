// hkDataObjectToNative; see hkDataObjectToNative.h.
#include "middleware/havok/hkDataObjectToNative.h"

#include <cstring>
#include <memory>

#include "middleware/havok/hkPrimitiveArrayUtil.h"
#include "middleware/havok/hkStaticInit.h"

namespace hk {

using data::ArrayImpl;
using data::ClassDict;
using data::MemberDecl;
using data::ObjectDict;
using data::ObjectImpl;
using data::StructArray;

namespace {

constexpr char kPostFinishAttribute[] = "hk.PostFinish";
constexpr char kDataObjectTypeAttribute[] = "hk.DataObjectType";

constexpr int alignUp16(int bytes) { return (bytes + 15) & ~15; }

template <typename T>
void store(void* address, T value)
{
    std::memcpy(address, &value, sizeof value);
}

// Holds a reference on a data-world object while it is in use (struct elements are made
// on demand and live only as long as someone holds them).
template <typename T>
class Held {
public:
    explicit Held(T* object) : m_object(object)
    {
        if (m_object)
            m_object->addReference();
    }
    ~Held()
    {
        if (m_object)
            m_object->removeReference();
    }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
    T* operator->() const { return m_object; }
    T& operator*() const { return *m_object; }
    explicit operator bool() const { return m_object != nullptr; }
    T* get() const { return m_object; }

private:
    T* m_object;
};

const MemberDecl* findMember(const ObjectImpl& object, const char* name)
{
    if (auto* dict = dynamic_cast<const ObjectDict*>(&object))
        return dict->getMemberValue(name).member;
    if (auto* element = dynamic_cast<const StructArray::Object*>(&object))
        return element->getMemberValue(name).member;
    return nullptr;
}

bool hasMember(const ObjectImpl& object, const char* name)
{
    if (auto* dict = dynamic_cast<const ObjectDict*>(&object))
        return dict->hasMember(name);
    if (auto* element = dynamic_cast<const StructArray::Object*>(&object))
        return element->hasMember(name);
    return false;
}

// The dense storage behind an array of numbers, if it has one.
bool underlyingStorage(const ArrayImpl& array, data::Storage& out)
{
    if (auto* bytes = dynamic_cast<const data::ByteArray*>(&array))
        return bytes->getUnderlyingStorage(out), true;
    if (auto* reals = dynamic_cast<const data::RealArray*>(&array))
        return reals->getUnderlyingStorage(out), true;
    if (auto* view = dynamic_cast<const data::RealArrayView*>(&array))
        return view->getUnderlyingStorage(out), true;
    if (auto* integers = dynamic_cast<const data::VariableIntArray*>(&array))
        return integers->getUnderlyingStorage(out), true;
    return false;
}

// The reals in a vector or matrix type, 0 for other types.
int vectorReals(ClassMember::Type type)
{
    switch (type) {
    case ClassMember::TYPE_VECTOR4:
    case ClassMember::TYPE_QUATERNION: return 4;
    case ClassMember::TYPE_MATRIX3:
    case ClassMember::TYPE_ROTATION:
    case ClassMember::TYPE_QSTRANSFORM: return 12;
    case ClassMember::TYPE_MATRIX4:
    case ClassMember::TYPE_TRANSFORM: return 16;
    default: return 0;
    }
}

bool isNumber(ClassMember::Type type)
{
    return (type >= ClassMember::TYPE_BOOL && type <= ClassMember::TYPE_REAL) || type == ClassMember::TYPE_HALF;
}

} // namespace

// ---------------------------------------------------------------------------
// Values

const float* DataObjectToNative::Value::asVec() const { return array ? array->asVec(index) : object->asVec(member); }
const char* DataObjectToNative::Value::asString() const
{
    return array ? array->asString(index) : object->asString(member);
}
float DataObjectToNative::Value::asReal() const { return array ? array->asReal(index) : object->asReal(member); }
ObjectImpl* DataObjectToNative::Value::asObject() const
{
    return array ? array->asObject(index) : object->asObject(member);
}
ArrayImpl* DataObjectToNative::Value::asArray() const
{
    return array ? array->asArray(index) : object->asArray(member);
}

std::int64_t DataObjectToNative::Value::asInt64() const
{
    if (array)
        return array->holdsInt64() ? array->asInt64(index) : array->asInt(index);
    if (auto* dict = dynamic_cast<const ObjectDict*>(object))
        return dict->asInt64(member);
    if (auto* element = dynamic_cast<const StructArray::Object*>(object))
        return element->asInt64(member);
    return object->asInt(member);
}

// ---------------------------------------------------------------------------
// Sizes

// Bytes of one element of a member seen as `type`.
int DataObjectToNative::elementSize(const ClassMember& member, ClassMember::Type type)
{
    switch (type) {
    case ClassMember::TYPE_POINTER:
    case ClassMember::TYPE_FUNCTIONPOINTER:
    case ClassMember::TYPE_CSTRING:
    case ClassMember::TYPE_STRINGPTR:
    case ClassMember::TYPE_ULONG: return int(sizeof(void*));
    case ClassMember::TYPE_VARIANT: return int(sizeof(Variant));
    case ClassMember::TYPE_STRUCT: return member.getClass() ? member.getClass()->getObjectSize() : 0;
    case ClassMember::TYPE_ENUM:
    case ClassMember::TYPE_FLAGS: return ClassMember::getClassMemberTypeProperties(member.getSubType()).size;
    default: return ClassMember::getClassMemberTypeProperties(type).size;
    }
}

const ClassDict* DataObjectToNative::classOf(const ObjectImpl& object)
{
    if (auto* dict = dynamic_cast<const ObjectDict*>(&object))
        return dict->getClass();
    if (auto* element = dynamic_cast<const StructArray::Object*>(&object))
        return element->getClass();
    return nullptr;
}

// Relative arrays live right behind their object, each rounded up to 16 bytes.
// @func 0x00825A40 hkDataObjectToNative::calcRelArraySize
int DataObjectToNative::relativeArrayBytes(const Class& klass, const ObjectImpl& object)
{
    int total = 0;
    for (int i = 0; i < klass.getNumMembers(); ++i) {
        const ClassMember& member = klass.getMember(i);
        if (member.getType() != ClassMember::TYPE_RELARRAY)
            continue;
        const MemberDecl* source = findMember(object, member.getName());
        const Held<ArrayImpl> array(source ? object.asArray(source) : nullptr);
        if (array)
            total += alignUp16(array->getSize() * elementSize(member, member.getSubType()));
    }
    return total;
}

// ---------------------------------------------------------------------------
// Objects

// @func 0x0084D4A0 hkDataObjectToNative::allocateObject
DataObjectToNative::Native DataObjectToNative::createObject(const ObjectDict& source)
{
    const ClassDict* sourceClass = source.getClass();
    const Class* klass = sourceClass ? m_registry.getClassByName(sourceClass->getName()) : nullptr;
    if (!klass)
        return {};
    const int bytes = alignUp16(klass->getObjectSize()) + relativeArrayBytes(*klass, source);
    return {m_resource->allocateChunk(std::size_t(bytes)), klass};
}

// Fills an object from the world's one, member by member. Members the source does not have
// keep the class's default, or zero.
// @func 0x0084D798 hkDataObjectToNative::copyToNative
bool DataObjectToNative::copyObject(void* object, const Class& klass, const ObjectImpl& source, char*& relativeData)
{
    for (const Class* c = &klass; c; c = c->getParent())
        for (int i = 0; i < c->getNumDeclaredMembers(); ++i) {
            const ClassMember& member = c->getDeclaredMember(i);
            if (member.getFlags() & ClassMember::SERIALIZE_IGNORED)
                continue;
            char* address = static_cast<char*>(object) + member.getOffset();
            if (member.getType() == ClassMember::TYPE_ARRAY) {
                // Empty and without storage, whatever happens below.
                store(address + sizeof(void*) + sizeof(std::int32_t), ArrayBase::kDontDeallocateFlag);
            }
            if (!hasMember(source, member.getName())) {
                if (c->hasDeclaredDefault(i))
                    std::memcpy(address, c->getDeclaredDefault(i), std::size_t(member.getSizeInBytes()));
                continue;
            }
            Value value;
            value.object = &source;
            value.member = findMember(source, member.getName());
            if (!copyMember(address, member, value, relativeData))
                return false;
        }
    return true;
}

bool DataObjectToNative::copyMember(char* address, const ClassMember& member, const Value& value, char*& relativeData)
{
    const ClassMember::Type type = member.getType();
    const ClassMember::Type elementType = member.getSubType();
    switch (type) {
    case ClassMember::TYPE_ZERO:
        return true;

    case ClassMember::TYPE_ARRAY:
    case ClassMember::TYPE_SIMPLEARRAY: {
        const Held<ArrayImpl> array(value.asArray());
        const int count = array ? array->getSize() : 0;
        if (count == 0)
            return true;
        const int stride = elementSize(member, elementType);
        auto* data = static_cast<char*>(m_resource->allocateChunk(std::size_t(count) * std::size_t(stride)));
        store(address, static_cast<void*>(data));
        store(address + sizeof(void*), std::int32_t(count));
        if (type == ClassMember::TYPE_ARRAY)
            store(address + sizeof(void*) + sizeof(std::int32_t), std::int32_t(count | ArrayBase::kDontDeallocateFlag));
        return copyElements(data, member, elementType, member.getClass(), *array);
    }

    case ClassMember::TYPE_HOMOGENEOUSARRAY: {   // class, elements, count
        const Held<ArrayImpl> array(value.asArray());
        const Class* klass = array ? homogeneousClass(member, *array) : nullptr;
        if (!klass || array->getSize() == 0)
            return true;
        const int count = array->getSize();
        auto* data = static_cast<char*>(
            m_resource->allocateChunk(std::size_t(count) * std::size_t(klass->getObjectSize())));
        store(address, klass);
        store(address + sizeof(void*), static_cast<void*>(data));
        store(address + 2 * sizeof(void*), std::int32_t(count));
        return copyElements(data, member, ClassMember::TYPE_STRUCT, klass, *array);
    }

    case ClassMember::TYPE_RELARRAY: {   // 16-bit count and distance to the elements
        const Held<ArrayImpl> array(value.asArray());
        const int count = array ? array->getSize() : 0;
        if (count == 0 || !relativeData)
            return true;
        char* data = relativeData;
        relativeData += alignUp16(count * elementSize(member, elementType));
        store(address, std::uint16_t(count));
        store(address + sizeof(std::uint16_t), std::uint16_t(data - address));
        return copyElements(data, member, elementType, member.getClass(), *array);
    }

    default:
        break;
    }

    if (member.getCstyleArraySize() == 0)
        return copyElement(address, member, type, value);

    const Held<ArrayImpl> array(value.asArray());
    if (!array)
        return true;
    const int stride = elementSize(member, type);
    const int count = std::min(array->getSize(), member.getCstyleArraySize());
    for (int i = 0; i < count; ++i) {
        Value element;
        element.array = array.get();
        element.index = i;
        if (!copyElement(address + i * stride, member, type, element))
            return false;
    }
    return true;
}

// @func 0x00853378 hkDataObjectToNative::copyElement
bool DataObjectToNative::copyElement(void* address, const ClassMember& member, ClassMember::Type type,
                                     const Value& value)
{
    if (const int reals = vectorReals(type)) {
        if (const float* source = value.asVec())
            std::memcpy(address, source, std::size_t(reals) * sizeof(float));
        return true;
    }
    switch (type) {
    case ClassMember::TYPE_BOOL: case ClassMember::TYPE_CHAR:
    case ClassMember::TYPE_INT8: case ClassMember::TYPE_UINT8:
    case ClassMember::TYPE_INT16: case ClassMember::TYPE_UINT16:
    case ClassMember::TYPE_INT32: case ClassMember::TYPE_UINT32:
    case ClassMember::TYPE_INT64: case ClassMember::TYPE_UINT64:
    case ClassMember::TYPE_ENUM: case ClassMember::TYPE_FLAGS:
        ClassMember::setIntegerValue(type, member.getSubType(), address, value.asInt64());
        return true;
    case ClassMember::TYPE_ULONG:
        store(address, std::uintptr_t(value.asInt64()));
        return true;
    case ClassMember::TYPE_REAL:
        store(address, value.asReal());
        return true;
    case ClassMember::TYPE_HALF: {
        float real = value.asReal();
        PrimitiveArrayUtil::convert({data::StorageType::Real, 1, &real, 1, int(sizeof real)},
                                    {data::StorageType(ClassMember::TYPE_HALF), 1, address, 1, int(sizeof(data::Half))});
        return true;
    }
    case ClassMember::TYPE_CSTRING:
    case ClassMember::TYPE_STRINGPTR:
        store(address, copyString(value.asString()));
        return true;
    case ClassMember::TYPE_POINTER:
        if (member.getType() == ClassMember::TYPE_POINTER && member.getSubType() == ClassMember::TYPE_CHAR)
            store(address, copyString(value.asString()));
        else
            referTo(address, value.asObject(), false);
        return true;
    case ClassMember::TYPE_VARIANT:
        referTo(address, value.asObject(), true);
        return true;
    case ClassMember::TYPE_FUNCTIONPOINTER:
        return true;   // never stored
    case ClassMember::TYPE_STRUCT: {
        const Held<ObjectImpl> source(value.asObject());
        const Class* klass = member.getStructClass();
        char* noRelativeData = nullptr;
        return !source || (klass && copyObject(address, *klass, *source, noRelativeData));
    }
    default:
        return false;
    }
}

bool DataObjectToNative::copyElements(char* to, const ClassMember& member, ClassMember::Type type,
                                      const Class* structClass, const ArrayImpl& array)
{
    const int count = array.getSize();
    data::Storage source;
    if (isNumber(type) && underlyingStorage(array, source)) {
        const int stride = elementSize(member, type);
        PrimitiveArrayUtil::convert(source, {data::StorageType(int(type)), 1, to, count, stride});
        return true;
    }
    if (type == ClassMember::TYPE_STRUCT) {
        if (!structClass)
            return false;
        for (int i = 0; i < count; ++i) {
            const Held<ObjectImpl> element(array.asObject(i));
            char* noRelativeData = nullptr;
            if (element && !copyObject(to + i * structClass->getObjectSize(), *structClass, *element, noRelativeData))
                return false;
        }
        return true;
    }
    const int stride = elementSize(member, type);
    for (int i = 0; i < count; ++i) {
        Value element;
        element.array = &array;
        element.index = i;
        if (!copyElement(to + i * stride, member, type, element))
            return false;
    }
    return true;
}

// The class a homogeneous array is stored with: the elements' own when it derives from the
// declared one (or from the one the hk.DataObjectType attribute names), else that one.
const Class* DataObjectToNative::homogeneousClass(const ClassMember& member, const ArrayImpl& array) const
{
    const Class* declared = member.getClass();
    const ClassDict* sourceClass = array.getClass();
    if (!sourceClass && array.getSize() > 0) {
        const Held<ObjectImpl> first(array.asObject(0));
        sourceClass = first ? classOf(*first) : nullptr;
    }
    const Class* actual = sourceClass ? m_registry.getClassByName(sourceClass->getName()) : nullptr;
    if (!declared || !actual)
        return actual;
    if (std::strcmp(declared->getName(), actual->getName()) == 0)
        return declared;
    if (declared->isSuperClass(*actual))
        return actual;
    if (const void* attribute = member.getAttribute(kDataObjectTypeAttribute)) {
        const Class* named = m_registry.getClassByName(*static_cast<const char* const*>(attribute));
        return named && !named->isSuperClass(*actual) ? named : actual;
    }
    return declared;
}

char* DataObjectToNative::copyString(const char* text)
{
    if (!text)
        return nullptr;
    const std::size_t bytes = std::strlen(text) + 1;
    auto* copy = static_cast<char*>(m_resource->allocateChunk(bytes));
    std::memcpy(copy, text, bytes);
    return copy;
}

void DataObjectToNative::referTo(void* location, ObjectImpl* target, bool isVariant)
{
    if (auto* object = dynamic_cast<ObjectDict*>(target)) {
        object->addReference();   // until toObject is done with it
        m_fixups.push_back({object, location, isVariant});
    }
}

// Works through the object graph breadth first: copying an object queues the pointers in
// it, and each queued pointer leads to an object already built or to a new one.
// @func 0x00826B20 hkDataObjectToNative::toObject
PackfileData* DataObjectToNative::toObject(ObjectDict* contents, bool releaseSource)
{
    if (!contents)
        return nullptr;
    auto resource = std::make_unique<PackfileData>();
    m_resource = resource.get();
    m_fixups.clear();

    void* root = nullptr;
    referTo(&root, contents, false);
    PointerMap64 indexOf;   // world object -> index in natives
    std::vector<Native> natives;
    bool ok = true;
    // m_fixups grows while objects are copied.
    for (std::size_t next = 0; ok && next < m_fixups.size(); ++next) {
        const Fixup fixup = m_fixups[next];
        const auto key = std::uint64_t(reinterpret_cast<std::uintptr_t>(fixup.source));
        std::uint64_t index = indexOf.getWithDefault(key, PointerMap64::kEmptyKey);
        if (index == PointerMap64::kEmptyKey) {
            index = natives.size();
            indexOf.insert(ContainerHeapAllocator::s_alloc, key, index);
            const Native native = createObject(*fixup.source);
            natives.push_back(native);
            if (native.object) {
                m_resource->trackObject(native.object, native.klass->getName());
                if (native.klass->getAttribute(kPostFinishAttribute))
                    m_resource->addPostFinishObject(native.object, *native.klass);
                char* relativeData =
                    static_cast<char*>(native.object) + alignUp16(native.klass->getObjectSize());
                ok = copyObject(native.object, *native.klass, *fixup.source, relativeData);
                if (releaseSource)
                    fixup.source->releaseAllValues();
            }
        }
        // An object of an unknown class leaves the pointers to it null.
        const Native& target = natives[index];
        store(fixup.location, target.object);
        if (fixup.isVariant)
            store(static_cast<char*>(fixup.location) + sizeof(void*), target.object ? target.klass : nullptr);
    }
    for (const Fixup& fixup : m_fixups)
        fixup.source->removeReference();
    m_fixups.clear();
    indexOf.clearAndDeallocate(ContainerHeapAllocator::s_alloc);
    m_resource = nullptr;
    if (!ok || !root)
        return nullptr;
    resource->setContents(root);
    return resource.release();
}

} // namespace hk

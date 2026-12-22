// hkDefaultClassWrapper; see hkClassWrapper.h.
#include "middleware/havok/hkClassWrapper.h"

#include "middleware/havok/hkString.h"

namespace hk::data {

using hk::ClassMember;
using hk::TypeManager;

namespace {

// Element or plain member type; null for kinds without a counterpart.
const Type* simpleType(TypeManager& types, ClassMember::Type type, const char* className)
{
    const auto reals = [&](int count) { return types.makeTuple(types.getSubType(TypeManager::Real), count); };
    const auto pointerTo = [&](const char* name) {
        return types.makePointer(types.getType(TypeManager::LEGACY_STRUCT, name, 0));
    };
    switch (type) {
    case ClassMember::TYPE_BOOL:
    case ClassMember::TYPE_CHAR:
    case ClassMember::TYPE_UINT8:
        return types.getSubType(TypeManager::Byte);
    case ClassMember::TYPE_INT8:
    case ClassMember::TYPE_INT16:
    case ClassMember::TYPE_UINT16:
    case ClassMember::TYPE_INT32:
    case ClassMember::TYPE_UINT32:
    case ClassMember::TYPE_INT64:
    case ClassMember::TYPE_UINT64:
    case ClassMember::TYPE_ULONG:
        return types.getSubType(TypeManager::Int);
    case ClassMember::TYPE_REAL:
    case ClassMember::TYPE_HALF:
        return types.getSubType(TypeManager::Real);
    case ClassMember::TYPE_CSTRING:
    case ClassMember::TYPE_STRINGPTR:
        return types.getSubType(TypeManager::CString);
    case ClassMember::TYPE_VECTOR4:
    case ClassMember::TYPE_QUATERNION:
        return reals(4);
    case ClassMember::TYPE_MATRIX3:
    case ClassMember::TYPE_ROTATION:
    case ClassMember::TYPE_QSTRANSFORM:
        return reals(12);
    case ClassMember::TYPE_MATRIX4:
    case ClassMember::TYPE_TRANSFORM:
        return reals(16);
    case ClassMember::TYPE_STRUCT:
        return types.addClass(className);
    case ClassMember::TYPE_POINTER:
        return pointerTo(className);
    case ClassMember::TYPE_VARIANT:   // a pointer to any object
        return pointerTo(nullptr);
    case ClassMember::TYPE_VOID:
    case ClassMember::TYPE_ZERO:
    case ClassMember::TYPE_FUNCTIONPOINTER:
    case ClassMember::TYPE_MAX:
        return types.getSubType(TypeManager::Void);
    default:
        return nullptr;
    }
}

} // namespace

// @func 0x00829260 hkDataObject_getTypeFromMemberType (NOTE: name guessed)
const Type* typeFromClassMember(TypeManager& types, ClassMember::Type type, ClassMember::Type subType,
                                const char* className, int arraySize)
{
    const Type* result;
    switch (type) {
    case ClassMember::TYPE_ARRAY:
    case ClassMember::TYPE_INPLACEARRAY:
    case ClassMember::TYPE_SIMPLEARRAY:
    case ClassMember::TYPE_HOMOGENEOUSARRAY:
    case ClassMember::TYPE_RELARRAY:
        result = simpleType(types, subType, className);
        if (arraySize != 0)
            result = types.makeTuple(result, arraySize);
        return types.makeArray(result);
    case ClassMember::TYPE_ENUM:
    case ClassMember::TYPE_FLAGS:   // as their storage type
        result = simpleType(types, subType, className);
        break;
    case ClassMember::TYPE_POINTER: {
        const Type* target = subType == ClassMember::TYPE_STRUCT
                                 ? types.getType(TypeManager::LEGACY_STRUCT, className, 0)
                                 : simpleType(types, subType, className);
        result = types.makePointer(target);
        break;
    }
    default:
        result = simpleType(types, type, className);
        break;
    }
    return arraySize != 0 ? types.makeTuple(result, arraySize) : result;
}

// @func 0x00819928 hkDataWorldDict wrapClass (native class, recursive over the parents)
ClassDict* wrapNativeClass(WorldDict& world, const hk::Class& klass)
{
    ClassCinfo cinfo;
    cinfo.name = klass.getName();
    cinfo.version = klass.getDescribedVersion();
    if (const hk::Class* parent = klass.getParent()) {
        if (!world.findClass(parent->getName()))
            wrapNativeClass(world, *parent);
        cinfo.parent = parent->getName();
    }
    TypeManager& types = world.typeManager();
    for (int i = 0; i < klass.getNumDeclaredMembers(); ++i) {
        const ClassMember& member = klass.getDeclaredMember(i);
        const Type* type;
        if (member.getFlags() & ClassMember::SERIALIZE_IGNORED) {
            type = types.getSubType(TypeManager::Void);
        } else {
            // A "hk.DataObjectType" attribute on the member or its class overrides the name
            // the class has in serialised data.
            const char* className = nullptr;
            if (const hk::Class* used = member.getStructClass()) {
                className = used->getName();
                const void* attribute = member.getAttribute("hk.DataObjectType");
                if (!attribute)
                    attribute = used->getAttribute("hk.DataObjectType");
                if (attribute) {
                    const hk::ClassMemberAccessor name(*static_cast<const hk::Variant*>(attribute), "typeName");
                    className = *static_cast<const char* const*>(name.m_address);
                }
            }
            type = typeFromClassMember(types, member.getType(), member.getSubType(), className,
                                       member.getCstyleArraySize());
        }
        cinfo.members.push_back(ClassCinfo::Member{member.getName(), type});
    }
    return world.newClass(cinfo);
}

// @func 0x00807CBC hkDefaultClassWrapper::hkDefaultClassWrapper
DefaultClassWrapper::DefaultClassWrapper(const hk::DefaultClassNameRegistry* registry)
    : m_registry(registry ? registry : hk::DefaultBuiltinTypeRegistry::s_classNameRegistry)
{
    if (m_registry)
        m_registry->addReference();
}

// @func 0x008081B8 hkDefaultClassWrapper::~hkDefaultClassWrapper
// @func 0x00808230 hkDefaultClassWrapper::~hkDefaultClassWrapper (deleting)
DefaultClassWrapper::~DefaultClassWrapper()
{
    if (m_registry)
        m_registry->removeReference();
}

// @func 0x00807D88 hkDefaultClassWrapper::wrapClass
ClassDict* DefaultClassWrapper::wrapClass(WorldDict& world, const char* name) const
{
    if (ClassDict* known = world.findClass(name))
        return known;
    const hk::Class* klass = m_registry ? m_registry->getClassByName(name) : nullptr;
    return klass ? wrapNativeClass(world, *klass) : nullptr;
}

} // namespace hk::data

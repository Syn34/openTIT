// hkTypeManager; see hkTypeManager.h.
#include "middleware/havok/hkTypeManager.h"

#include "middleware/havok/hkString.h"

#include <vector>

namespace hk {

// @func 0x008455F8 hkTypeManager::Type::findTerminal
const TypeManager::Type* TypeManager::Type::findTerminal() const
{
    const Type* t = this;
    while (t->parent)
        t = t->parent;
    return t;
}

// @func 0x00845A60 hkTypeManager::Type::isEqual
bool TypeManager::Type::isEqual(const Type* a, const Type* b)
{
    if (a == b)
        return true;
    while (a && b) {
        if (a->subType != b->subType)
            return false;
        if (a->subType == Class) {
            // NOTE: as on the console, a missing name on either side matches.
            if (!a->extra.name || !b->extra.name)
                return true;
            if (String::strCmp(a->extra.name, b->extra.name) != 0)
                return false;
        } else if (a->subType == Tuple && a->extra.size != b->extra.size) {
            return false;
        }
        a = a->parent;
        b = b->parent;
    }
    return a == nullptr && b == nullptr;
}

// @func 0x00845628 hkTypeManager::getClass
TypeManager::Type* TypeManager::getClass(const char* name) const
{
    return reinterpret_cast<Type*>(m_classMap.getWithDefault(name, 0));
}

// @func 0x00845678 hkTypeManager::~hkTypeManager
// @func 0x00845780 hkTypeManager::~hkTypeManager (deleting)
TypeManager::~TypeManager()
{
    for (CachedStringMap::Iterator it = m_classMap.getIterator(); m_classMap.isValid(it); it = m_classMap.getNext(it))
        String::strFree(const_cast<char*>(m_classMap.getKey(it)));
    m_classMap.clear();
}

// @func 0x008458B4 hkTypeManager::renameClass
void TypeManager::renameClass(const char* oldName, const char* newName)
{
    Type* type = getClass(oldName);
    if (!type || getClass(newName))
        return;
    CachedStringMap::Iterator it = m_classMap.findKey(oldName);
    if (m_classMap.isValid(it)) {
        String::strFree(const_cast<char*>(m_classMap.getKey(it)));
        m_classMap.remove(it);
    }
    type->extra.name = registerClassName(newName, type);
}

// The hash folds in the kinds along the chain, the element counts of tuples and the
// identity of the class type at its end.
std::uint32_t TypeManager::hashType(const Type* type)
{
    constexpr std::uint32_t kGoldenRatio = 0x9E3779B1u;
    std::uint32_t hash = 0;
    for (const Type* t = type; t; t = t->parent) {
        hash = ((hash << 1) | (hash >> 31)) ^ (std::uint32_t(t->subType) * kGoldenRatio);
        if (t->subType == Class)
            hash ^= std::uint32_t(reinterpret_cast<std::uintptr_t>(t));
        else if (t->subType == Tuple)
            hash ^= std::uint32_t(t->extra.size);
    }
    return hash;
}

TypeManager::Type* TypeManager::newType(const Type& type)
{
    m_types.push_back(type);
    Type* added = &m_types.back();
    m_typeHash.emplace(hashType(added), added);
    return added;
}

const TypeManager::Type* TypeManager::intern(const Type& type)
{
    const auto range = m_typeHash.equal_range(hashType(&type));
    for (auto it = range.first; it != range.second; ++it) {
        const Type* known = it->second;
        if (known->subType == type.subType && known->parent == type.parent
            && (type.subType != Tuple || known->extra.size == type.extra.size))
            return known;
    }
    return newType(type);
}

// @func 0x008480A8 hkTypeManager::hkTypeManager
TypeManager::TypeManager()
{
    for (SubType kind : {Void, Int, Real, CString, Byte})
        m_builtin[kind] = newType(Type{kind});
    m_namelessClass = newType(Type{Class});
}

// @func 0x00846520 hkTypeManager::makeArray
const TypeManager::Type* TypeManager::makeArray(const Type* element)
{
    return intern(Type{Array, const_cast<Type*>(element)});
}

// @func 0x008467D0 hkTypeManager::makePointer
const TypeManager::Type* TypeManager::makePointer(const Type* target)
{
    return intern(Type{Pointer, const_cast<Type*>(target)});
}

// @func 0x00846268 hkTypeManager::makeTuple
const TypeManager::Type* TypeManager::makeTuple(const Type* element, int size)
{
    Type tuple{Tuple, const_cast<Type*>(element)};
    tuple.extra.size = size;
    return intern(tuple);
}

// The map's own copy of `name`, now leading to `type`.
const char* TypeManager::registerClassName(const char* name, Type* type)
{
    const auto value = reinterpret_cast<CachedStringMap::Value>(type);
    const CachedStringMap::Iterator it = m_classMap.findKey(name);
    if (m_classMap.isValid(it)) {
        m_classMap.setValue(it, value);
        return m_classMap.getKey(it);
    }
    const char* key = String::strDup(name);
    m_classMap.insert(key, value);
    return key;
}

// @func 0x00846038 hkTypeManager::addClass
const TypeManager::Type* TypeManager::addClass(const char* name)
{
    if (const Type* known = getClass(name))
        return known;
    Type* type = newType(Type{Class});
    type->extra.name = registerClassName(name, type);
    return type;
}

// @func 0x00846A98 hkTypeManager::getType(hkLegacyType)
const TypeManager::Type* TypeManager::getType(int legacyType, const char* className, int tupleSize)
{
    const auto classType = [&] { return className ? addClass(className) : m_namelessClass; };
    const Type* type = nullptr;
    switch (legacyType & LEGACY_BASIC_MASK) {
    case LEGACY_VOID: type = m_builtin[Void]; break;
    case LEGACY_BYTE: type = m_builtin[Byte]; break;
    case LEGACY_INT: type = m_builtin[Int]; break;
    case LEGACY_REAL: type = m_builtin[Real]; break;
    case LEGACY_VEC4: type = makeTuple(m_builtin[Real], 4); break;
    case LEGACY_VEC8: type = makeTuple(m_builtin[Real], 8); break;
    case LEGACY_VEC12: type = makeTuple(m_builtin[Real], 12); break;
    case LEGACY_VEC16: type = makeTuple(m_builtin[Real], 16); break;
    case LEGACY_OBJECT: type = makePointer(classType()); break;
    case LEGACY_STRUCT: type = classType(); break;
    case LEGACY_CSTRING: type = m_builtin[CString]; break;
    default: return nullptr;
    }
    if (legacyType & LEGACY_ARRAY)
        type = makeArray(type);
    if (legacyType & LEGACY_TUPLE)
        type = makeTuple(type, tupleSize);
    return type;
}

// @func 0x00848D48 hkTypeManager::copyType
const TypeManager::Type* TypeManager::copyType(const Type* type)
{
    const auto range = m_typeHash.equal_range(hashType(type));
    for (auto it = range.first; it != range.second; ++it)
        if (it->second == type)
            return type;

    std::vector<const Type*> chain;   // outermost first
    for (const Type* t = type; t; t = t->parent)
        chain.push_back(t);
    const Type* copy = nullptr;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const Type& t = **it;
        switch (t.subType) {
        case Class: copy = t.extra.name ? addClass(t.extra.name) : m_namelessClass; break;
        case Pointer: copy = makePointer(copy); break;
        case Array: copy = makeArray(copy); break;
        case Tuple: copy = makeTuple(copy, t.extra.size); break;
        case Invalid: return nullptr;
        default: copy = m_builtin[t.subType]; break;
        }
    }
    return copy;
}

// @func 0x00845BC0 hkTypeManager::removeType
void TypeManager::removeType(const Type* type)
{
    // The key string is freed below, after the hashes that depend on the live chains.
    const char* className = type->subType == Class ? type->extra.name : nullptr;
    std::vector<Type*> users;
    for (auto it = m_typeHash.begin(); it != m_typeHash.end();) {
        if (it->second->findTerminal() == type) {
            users.push_back(it->second);
            it = m_typeHash.erase(it);
        } else {
            ++it;
        }
    }
    for (Type* user : users) {
        user->subType = Invalid;
        user->parent = nullptr;
    }
    if (!className)
        return;
    const CachedStringMap::Iterator it = m_classMap.findKey(className);
    if (m_classMap.isValid(it)) {
        const char* key = m_classMap.getKey(it);
        m_classMap.remove(it);
        String::strFree(const_cast<char*>(key));
    }
}

} // namespace hk

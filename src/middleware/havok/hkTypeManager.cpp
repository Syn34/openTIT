// hkTypeManager; see hkTypeManager.h.
#include "middleware/havok/hkTypeManager.h"

#include "middleware/havok/hkString.h"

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
    const char* key;
    it = m_classMap.findKey(newName);
    if (m_classMap.isValid(it)) {
        key = m_classMap.getKey(it);
        m_classMap.setValue(it, reinterpret_cast<CachedStringMap::Value>(type));
    } else {
        key = String::strDup(newName);
        m_classMap.insert(key, reinterpret_cast<CachedStringMap::Value>(type));
    }
    type->extra.name = key;
}

} // namespace hk

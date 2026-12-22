// Havok's run-time registries; see hkRegistries.h.
#include "middleware/havok/hkRegistries.h"

#include "middleware/havok/hkBuiltinTypes.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkStaticInit.h"

namespace hk {

namespace {
template <class Registry>
void destroyAndFreeRegistry(Registry* registry, int size)
{
    registry->~Registry();
    MemoryRouter::getInstance().heap().blockFree(registry, size);
}
} // namespace

// --- hkDefaultClassNameRegistry ------------------------------------------------------

// The map holds no references; it only frees its table.
// NOTE: the console singleton is an hkDynamicClassNameRegistry (the same registry
// carrying the version name "hk_2011.3.0-r1"); the port does not keep the name.
// @func 0x00A7D9F8 hkDynamicClassNameRegistry::create
DefaultClassNameRegistry* DefaultClassNameRegistry::create() { return new DefaultClassNameRegistry(); }

// @func 0x00802A5C hkDefaultClassNameRegistry::~hkDefaultClassNameRegistry
DefaultClassNameRegistry::~DefaultClassNameRegistry() = default;

// @func 0x00802548 hkDefaultClassNameRegistry::~hkDefaultClassNameRegistry (deleting)
void DefaultClassNameRegistry::destroyAndFree(DefaultClassNameRegistry* registry)
{
    destroyAndFreeRegistry(registry, registry->m_memSizeAndFlags);
}

// @func 0x00801BBC hkDefaultClassNameRegistry::registerClass
void DefaultClassNameRegistry::registerClass(const Class* klass, const char* name)
{
    m_map.insert(name ? name : klass->getName(), reinterpret_cast<CachedStringMap::Value>(klass));
}

// @func 0x00801C84 hkDefaultClassNameRegistry::getClassByName
const Class* DefaultClassNameRegistry::getClassByName(const char* name) const
{
    return reinterpret_cast<const Class*>(m_map.getWithDefault(name, 0));
}

// @func 0x00801F58 hkDefaultClassNameRegistry::getClasses
void DefaultClassNameRegistry::getClasses(Array<const Class*>& classesOut) const
{
    for (CachedStringMap::Iterator it = m_map.getIterator(); m_map.isValid(it); it = m_map.getNext(it))
        classesOut.pushBack(reinterpret_cast<const Class*>(m_map.getValue(it)));
}

// @func 0x008019C0 hkDefaultClassNameRegistry::registerList
void DefaultClassNameRegistry::registerList(const Class* const* classes)
{
    for (; *classes; ++classes)
        registerClass(*classes);
}

// @func 0x00801A60 hkDefaultClassNameRegistry::merge
void DefaultClassNameRegistry::merge(const DefaultClassNameRegistry& other)
{
    Array<const Class*> classes;
    other.getClasses(classes);
    for (int i = 0; i < classes.size(); ++i)
        registerClass(classes[i]);
}

// NOTE: the binary keeps this copy next to the type-info registry's merge; which
// registry class owns it is not recorded. It is the map-walking form of merge().
// @func 0x0080211C hkDynamicClassNameRegistry::merge
void DefaultClassNameRegistry::mergeEntries(const DefaultClassNameRegistry& other)
{
    const CachedStringMap& map = other.m_map;
    for (CachedStringMap::Iterator it = map.getIterator(); map.isValid(it); it = map.getNext(it))
        registerClass(reinterpret_cast<const Class*>(map.getValue(it)));
}

// --- hkTypeInfoRegistry -------------------------------------------------------------

// @func 0x00A7DAF4 hkTypeInfoRegistry::create
TypeInfoRegistry* TypeInfoRegistry::create() { return new TypeInfoRegistry(); }

// @func 0x008023E4 hkTypeInfoRegistry::~hkTypeInfoRegistry
TypeInfoRegistry::~TypeInfoRegistry() = default;

// @func 0x00802350 hkTypeInfoRegistry::~hkTypeInfoRegistry (deleting)
void TypeInfoRegistry::destroyAndFree(TypeInfoRegistry* registry)
{
    destroyAndFreeRegistry(registry, registry->m_memSizeAndFlags);
}

// @func 0x00801B88 hkTypeInfoRegistry::registerTypeInfo
void TypeInfoRegistry::registerTypeInfo(const TypeInfo* info)
{
    m_map.insert(info->typeName, reinterpret_cast<CachedStringMap::Value>(info));
}

// @func 0x00801C50 hkTypeInfoRegistry::getTypeInfo
const TypeInfo* TypeInfoRegistry::findTypeInfo(const char* name) const
{
    return reinterpret_cast<const TypeInfo*>(m_map.getWithDefault(name, 0));
}

// @func 0x00802260 hkTypeInfoRegistry::finishLoadedObject
const TypeInfo* TypeInfoRegistry::finishLoadedObject(void* obj, const char* className) const
{
    const TypeInfo* info = findTypeInfo(className);
    if (info)
        info->finishLoadedObject(obj, m_finishFlag);
    return info;
}

// @func 0x008021F8 hkTypeInfoRegistry::cleanupLoadedObject
const TypeInfo* TypeInfoRegistry::cleanupLoadedObject(void* obj, const char* className) const
{
    const TypeInfo* info = findTypeInfo(className);
    if (info)
        info->cleanupLoadedObject(obj);
    return info;
}

// @func 0x0080204C hkTypeInfoRegistry::merge
void TypeInfoRegistry::merge(const TypeInfoRegistry& other)
{
    const CachedStringMap& map = other.m_map;
    for (CachedStringMap::Iterator it = map.getIterator(); map.isValid(it); it = map.getNext(it))
        m_map.insert(map.getKey(it), map.getValue(it));
}

// --- hkVtableClassRegistry ----------------------------------------------------------

// @func 0x00A7DD44 hkVtableClassRegistry::create
VtableClassRegistry* VtableClassRegistry::create() { return new VtableClassRegistry(); }

// @func 0x00A7DCE0 hkVtableClassRegistry::~hkVtableClassRegistry
VtableClassRegistry::~VtableClassRegistry()
{
    m_map.clearAndDeallocate(ContainerHeapAllocator::s_alloc);
}

// @func 0x00A7DFE0 hkVtableClassRegistry::~hkVtableClassRegistry (deleting)
void VtableClassRegistry::destroyAndFree(VtableClassRegistry* registry)
{
    destroyAndFreeRegistry(registry, registry->m_memSizeAndFlags);
}

// @func 0x00A7DDD0 hkVtableClassRegistry::registerVtable
void VtableClassRegistry::registerVtable(const void* vtable, const Class* klass)
{
    m_map.insert(ContainerHeapAllocator::s_alloc, reinterpret_cast<std::uintptr_t>(vtable),
                 reinterpret_cast<std::uintptr_t>(klass));
}

// @func 0x00A7DB90 hkVtableClassRegistry::registerList
void VtableClassRegistry::registerList(const TypeInfo* const* infos, const Class* const* classes)
{
    for (; *infos && *classes; ++infos, ++classes)
        if ((*infos)->vtable)
            registerVtable((*infos)->vtable, *classes);
}

// @func 0x00A7DCAC hkVtableClassRegistry::getClassFromVtable
const Class* VtableClassRegistry::getClassFromVtable(const void* vtable) const
{
    return reinterpret_cast<const Class*>(m_map.getWithDefault(reinterpret_cast<std::uintptr_t>(vtable), 0));
}

// @func 0x00A7DFA8 hkVtableClassRegistry::getClassFromVirtualInstance
const Class* VtableClassRegistry::getClassFromVirtualInstance(const void* object) const
{
    const void* vtable = *static_cast<const void* const*>(object);
    return getClassFromVtable(vtable);
}

// @func 0x00A7DE10 hkVtableClassRegistry::getClasses
void VtableClassRegistry::getClasses(Array<const Class*>& classesOut) const
{
    const auto* slots = m_map.slots();
    for (int i = 0; i < m_map.capacity(); ++i) {
        if (slots[i].key != HashMap<std::uint64_t>::kEmptyKey)
            classesOut.pushBack(reinterpret_cast<const Class*>(slots[i].value));
    }
}

// --- hkDefaultBuiltinTypeRegistry ---------------------------------------------------

TypeInfoRegistry* DefaultBuiltinTypeRegistry::s_typeInfoRegistry = nullptr;
DefaultClassNameRegistry* DefaultBuiltinTypeRegistry::s_classNameRegistry = nullptr;
VtableClassRegistry* DefaultBuiltinTypeRegistry::s_vtableClassRegistry = nullptr;

// @func 0x00801DC8 hkDefaultBuiltinTypeRegistry::getTypeInfoRegistry
TypeInfoRegistry* DefaultBuiltinTypeRegistry::getTypeInfoRegistry() { return s_typeInfoRegistry; }

// @func 0x00801DBC hkDefaultBuiltinTypeRegistry::getClassNameRegistry
DefaultClassNameRegistry* DefaultBuiltinTypeRegistry::getClassNameRegistry() { return s_classNameRegistry; }

// @func 0x00801A50 hkDefaultBuiltinTypeRegistry::getVtableClassRegistry
VtableClassRegistry* DefaultBuiltinTypeRegistry::getVtableClassRegistry() { return s_vtableClassRegistry; }

// @func 0x00801CB8 hkDefaultBuiltinTypeRegistry::addType
void DefaultBuiltinTypeRegistry::addType(const TypeInfo* info, const Class* klass)
{
    s_classNameRegistry->registerClass(klass, klass->getName());
    s_typeInfoRegistry->registerTypeInfo(info);
    if (klass->getNumInterfaces() > 0)
        s_vtableClassRegistry->registerVtable(info->vtable, klass);
}

void DefaultBuiltinTypeRegistry::registerBuiltinTypes()
{
    Array<const Class*> classes;
    hkBuiltinClassNameRegistry.getClasses(classes);
    for (int i = 0; i < classes.size(); ++i)
        s_classNameRegistry->registerClass(classes[i]);
    for (const TypeInfo* const* info = hkBuiltinTypeInfos; *info; ++info)
        s_typeInfoRegistry->registerTypeInfo(*info);
    s_vtableClassRegistry->registerList(hkBuiltinTypeInfos, hkBuiltinClasses);
}

// @func 0x00801DD8 hkDefaultBuiltinTypeRegistry::create
DefaultBuiltinTypeRegistry* DefaultBuiltinTypeRegistry::create()
{
    if (!s_vtableClassRegistry || !s_classNameRegistry || !s_typeInfoRegistry)
        return nullptr;
    auto* registry = new DefaultBuiltinTypeRegistry();
    registerBuiltinTypes();
    return registry;
}

// NOTE: the name is a guess; the function is the registry's last virtual (0x00F19BA8).
// @func 0x008025E0 hkDefaultBuiltinTypeRegistry::reset
void DefaultBuiltinTypeRegistry::reset()
{
    const auto replace = [](auto*& slot, auto* fresh) {
        if (slot)
            slot->removeReferenceLockUnchecked();
        slot = fresh;
    };
    replace(s_classNameRegistry, DefaultClassNameRegistry::create());
    replace(s_typeInfoRegistry, TypeInfoRegistry::create());
    replace(s_vtableClassRegistry, VtableClassRegistry::create());
    registerBuiltinTypes();
}

} // namespace hk

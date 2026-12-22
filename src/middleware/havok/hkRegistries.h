// Havok's run-time registries: classes by name (hkDefaultClassNameRegistry), type
// infos by name (hkTypeInfoRegistry) and classes by vtable (hkVtableClassRegistry).
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCachedHashMap.h"
#include "middleware/havok/hkMap.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"
#include "middleware/havok/hkTypeInfo.h"

namespace hk {

class DefaultClassNameRegistry : public ReferencedObject {
public:
    // The singleton's create function: a new, empty registry.
    static DefaultClassNameRegistry* create();
    ~DefaultClassNameRegistry() override;
    static void destroyAndFree(DefaultClassNameRegistry* registry);

    // Registers under `name`, or under the class's own name when none is given.
    virtual void registerClass(const Class* klass, const char* name = nullptr);
    virtual const Class* getClassByName(const char* name) const;
    virtual void getClasses(Array<const Class*>& classesOut) const;

    // Registers every class of a null-terminated list.
    void registerList(const Class* const* classes);
    // Registers every class another registry knows.
    void merge(const DefaultClassNameRegistry& other);
    // The same, walking the other registry's name map directly (each class goes
    // through registerClass under its own name).
    void mergeEntries(const DefaultClassNameRegistry& other);

private:
    CachedStringMap m_map;
};

class TypeInfoRegistry : public ReferencedObject {
public:
    // The singleton's create function: a new, empty registry.
    static TypeInfoRegistry* create();
    ~TypeInfoRegistry() override;
    static void destroyAndFree(TypeInfoRegistry* registry);

    void registerTypeInfo(const TypeInfo* info);
    const TypeInfo* findTypeInfo(const char* name) const;
    // Copies every entry of another registry.
    void merge(const TypeInfoRegistry& other);

    // Looks up a class by name and finishes / cleans up one loaded object of it.
    // Returns the type record, or null for an unregistered class (nothing is done).
    const TypeInfo* finishLoadedObject(void* obj, const char* className) const;
    const TypeInfo* cleanupLoadedObject(void* obj, const char* className) const;

private:
    CachedStringMap m_map;
    int m_finishFlag = 0; // passed to every finish function
};

class VtableClassRegistry : public ReferencedObject {
public:
    // The singleton's create function: a new, empty registry.
    static VtableClassRegistry* create();
    ~VtableClassRegistry() override;
    static void destroyAndFree(VtableClassRegistry* registry);

    void registerVtable(const void* vtable, const Class* klass);
    // Registers the vtable of every type of two parallel null-terminated lists that has one.
    void registerList(const TypeInfo* const* infos, const Class* const* classes);
    const Class* getClassFromVtable(const void* vtable) const;
    // The class of a polymorphic object, found through its vtable pointer.
    const Class* getClassFromVirtualInstance(const void* object) const;
    void getClasses(Array<const Class*>& classesOut) const;

private:
    HashMap<std::uint64_t> m_map;   // vtable -> class
};

// hkDefaultBuiltinTypeRegistry: the start-up registry front end. It hands out the three
// process-wide registry singletons and registers each built-in type in all of them.
class DefaultBuiltinTypeRegistry {
public:
    virtual ~DefaultBuiltinTypeRegistry() = default;

    virtual TypeInfoRegistry* getTypeInfoRegistry();
    virtual DefaultClassNameRegistry* getClassNameRegistry();
    virtual VtableClassRegistry* getVtableClassRegistry();
    // Registers a type: its class by name, its type info, and (for classes with a vtable,
    // i.e. with interfaces) its vtable.
    virtual void addType(const TypeInfo* info, const Class* klass);

    // The singleton's create function: fills the three registries with the built-in types.
    // Null while one of them does not exist yet.
    static DefaultBuiltinTypeRegistry* create();
    // Replaces the three registries by fresh ones holding only the built-in types.
    virtual void reset();

    // The hkSingleton instances (set up by the base system).
    static TypeInfoRegistry* s_typeInfoRegistry;
    static DefaultClassNameRegistry* s_classNameRegistry;
    static VtableClassRegistry* s_vtableClassRegistry;

private:
    static void registerBuiltinTypes();
};

} // namespace hk

// hkTypeInfo / hkBaseObject compat pieces used by the packfile loader.
#pragma once

namespace hk {

// Root of all polymorphic Havok objects (hkBaseObject): only a virtual destructor.
class BaseObject {
public:
    virtual ~BaseObject();
};

struct TypeInfo {
    using FinishLoadedObjectFn = void (*)(void* obj, int finishing);
    using CleanupLoadedObjectFn = void (*)(void* obj);

    const char* typeName = nullptr;
    const char* scopedName = nullptr; // "!" + typeName
    FinishLoadedObjectFn finishLoadedObjectFn = nullptr;
    CleanupLoadedObjectFn cleanupLoadedObjectFn = nullptr;
    const void* vtable = nullptr;

    static void finishLoadedObjectNoFixup(void* obj, int finishing);
    static void cleanupLoadedObjectTrivial(void* obj);
    static void cleanupLoadedObjectVirtual(void* obj);
};

} // namespace hk

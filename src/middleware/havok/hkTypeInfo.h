// hkTypeInfo / hkBaseObject compat pieces used by the packfile loader.
#pragma once
#include <cstdint>

namespace hk {

// Root of all polymorphic Havok objects (hkBaseObject): only a virtual destructor.
class BaseObject {
public:
    virtual ~BaseObject();
};

// Leading part of an object image with a primary and a secondary vtable pointer.
struct TwoVtableImage {
    const void* primary;
    const void* reserved;
    const void* secondary;
};

// Loaded image of an hkpMotion, up to its half-precision gravity factor.
struct MotionImage {
    const void* vtable;
    std::uint8_t otherMembers[0x11a];
    std::uint16_t gravityFactor; // hkHalf
};

constexpr std::uint16_t kHalfOne = 0x3f80; // hkHalf (upper 16 bits of a float) for 1.0

struct TypeInfo {
    using FinishLoadedObjectFn = void (*)(void* obj, int finishing);
    using CleanupLoadedObjectFn = void (*)(void* obj);

    const char* typeName = nullptr;
    const char* scopedName = nullptr; // "!" + typeName
    FinishLoadedObjectFn finishLoadedObjectFn = nullptr;
    CleanupLoadedObjectFn cleanupLoadedObjectFn = nullptr;
    const void* vtable = nullptr;
    // Port addition: the class's finish constructor, for classes whose loaded image needs
    // member fix-ups (the original reached it by a direct call from the finish function).
    FinishLoadedObjectFn finishConstructorFn = nullptr;

    // Runs the type's finish / cleanup function on a loaded object, if it has one.
    void finishLoadedObject(void* obj, int finishing) const;
    void cleanupLoadedObject(void* obj) const;

    void restoreVtable(void* obj) const;
    void restoreVtableWithInterface(void* obj) const;
    void finishMotion(void* obj, int finishing) const;
    void finishViaConstructor(void* obj, int finishing) const;

    static void finishLoadedObjectNoFixup(void* obj, int finishing);
    static void cleanupLoadedObjectTrivial(void* obj);
    static void cleanupLoadedObjectVirtual(void* obj);
};

// Cleanup functions of small structs with owning members (hkLoadedCleanup.cpp).
void cleanupNamedStruct(void* obj);
void cleanupValueAndStringStruct(void* obj);
void cleanupIdAndStringStruct(void* obj);
void cleanupTwoStringStruct(void* obj);
void cleanupReferenceStruct(void* obj);
void cleanupAttribute(void* obj);
void destroyShapesSubpart(void* obj);
void cleanupShapesSubpart(void* obj);
void destroySkeletonMapperData(void* obj);
void cleanupSkeletonMapperData(void* obj);
void cleanupNamedVariant(void* obj);
void destroyTrack1nInfo(void* obj);
void cleanupTrack1nInfo(void* obj);
void cleanupVertexData(void* obj);
void cleanupCompressedMeshChunk(void* obj);
void cleanupCompressedMeshConvexPiece(void* obj);
void cleanupEntityExtendedListeners(void* obj);
void cleanupGenericConstraintDataScheme(void* obj);
void cleanupWordArrayStruct(void* obj);
void cleanupTreeNodeStorage(void* obj);
void cleanupLinkedCollidable(void* obj);

} // namespace hk

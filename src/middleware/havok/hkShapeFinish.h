// Finish constructors of the Havok shape hierarchy (the hkFinishLoadedObjectFlag
// constructors). When a packfile is loaded in place, every shape object is re-typed by
// running these: each level installs its vtable(s) and, when the object is really being
// finished (finishing != 0), restores the runtime-only members that the serialised image
// does not carry: the shape type tag, the bounding-volume-tree / collection kind, and
// pointers into child storage.
//
// In the port the vtables (primary and the hkpShapeContainer interface) are owned by the
// C++ object model, so these functions only perform the member fix-ups. They all have the
// TypeInfo::FinishLoadedObjectFn signature so a type record can point at them.
#pragma once
#include <cstdint>

namespace hk {

// hkcdShapeType::ShapeTypeEnum (Havok 2011.3).
enum class ShapeType : std::uint8_t {
    Sphere = 0,
    Cylinder = 1,
    Triangle = 2,
    Box = 3,
    Capsule = 4,
    ConvexVertices = 5,
    TriSampledHeightFieldCollection = 6,
    TriSampledHeightFieldBvTree = 7,
    List = 8,
    Mopp = 9,
    ConvexTranslate = 10,
    ConvexTransform = 11,
    SampledHeightField = 12,
    ExtendedMesh = 13,
    Transform = 14,
    CompressedMesh = 15,
    StaticCompound = 16,
    BvCompressedMesh = 17,
    Collection = 18,
    User0 = 19,
    User1 = 20,
    User2 = 21,
    BvTree = 22,
    Convex = 23,
    ConvexPiece = 24,
    MultiSphere = 25,
    ConvexList = 26,
    TriangleCollection = 27,
    HeightField = 28,
    SphereRep = 29,
    Bv = 30,
    Plane = 31,
    PhantomCallback = 32,
    MultiRay = 33,
    Invalid = 34,
};

// hkpBvTreeShape::BvTreeType
enum class BvTreeType : std::uint8_t {
    Mopp = 0,
    TriSampledHeightField = 1,
    StaticCompound = 2,
    CompressedMesh = 3,
    User = 4,
};

// hkpShapeContainer collection kind (hkpShapeCollection::CollectionType)
enum class CollectionType : std::uint8_t {
    List = 0,
    ExtendedMesh = 1,
    TriSampledHeightField = 2,
    User = 3,
    SimpleMesh = 4,
    MeshShape = 5,
    CompressedMesh = 6,
};

// hkcdShape / hkpShapeBase / hkpShape
void finishCdShape(void* obj, int finishing);
void finishShapeBase(void* obj, int finishing);
void finishShape(void* obj, int finishing);

// Convex shapes
void finishSphereRepShape(void* obj, int finishing);
void finishConvexShape(void* obj, int finishing);
void finishBoxShape(void* obj, int finishing);
void finishCapsuleShape(void* obj, int finishing);
void finishConvexTransformShape(void* obj, int finishing);
void finishConvexTranslateShape(void* obj, int finishing);
void finishConvexVerticesShape(void* obj, int finishing);
void finishCylinderShape(void* obj, int finishing);
void finishSphereShape(void* obj, int finishing);
void finishTriangleShape(void* obj, int finishing);
void finishConvexListShape(void* obj, int finishing);
void finishMultiSphereShape(void* obj, int finishing);

// Height fields / misc
void finishSampledHeightFieldShape(void* obj, int finishing);
void finishCompressedSampledHeightFieldShape(void* obj, int finishing);
void finishStorageSampledHeightFieldShape(void* obj, int finishing);
void finishPlaneShape(void* obj, int finishing);
void finishBvShape(void* obj, int finishing);
void finishMultiRayShape(void* obj, int finishing);
void finishTransformShape(void* obj, int finishing);

// Bounding-volume trees
void finishBvTreeShape(void* obj, int finishing);
void finishTriSampledHeightFieldBvTreeShape(void* obj, int finishing);
void finishBvCompressedMeshShape(void* obj, int finishing);
void finishStaticCompoundShape(void* obj, int finishing);
void finishMoppBvTreeShape(void* obj, int finishing);
void finishShapeKeyTable(void* obj, int finishing);

// Collections
void finishShapeCollection(void* obj, int finishing);
void finishCompressedMeshShape(void* obj, int finishing);
void finishListShape(void* obj, int finishing);
void finishSimpleMeshShape(void* obj, int finishing);
void finishConvexPieceMeshShape(void* obj, int finishing);
void finishMeshShape(void* obj, int finishing);
void finishFastMeshShape(void* obj, int finishing);
void finishStorageMeshShape(void* obj, int finishing);
void finishTriSampledHeightFieldCollection(void* obj, int finishing);
void finishExtendedMeshShape(void* obj, int finishing);
void finishStorageExtendedMeshShape(void* obj, int finishing);

// --- other finish constructors (hkLoadedFinish.cpp) ---
void finishSimpleContactConstraintAtom(void* atom, int finishing);
void finishSimpleContactConstraintAtomLoadedObject(void* atom, int finishing);
void finishSerializedAgentNnEntry(void* obj, int finishing);
void finishSkeletonMapperData(void* obj, int finishing);
void finishSkeletonMapper(void* obj, int finishing);
void finishWorldObject(void* obj, int finishing);
void finishEntity(void* obj, int finishing);
void finishAabbPhantom(void* obj, int finishing);
void finishConstraintCollisionFilter(void* obj, int finishing);
void finishPhantom(void* obj, int finishing);
void finishCachingShapePhantom(void* obj, int finishing);
void finishSimpleShapePhantom(void* obj, int finishing);
void finishBoundingVolumeData(void* obj, int finishing);
void finishCollidable(void* obj, int finishing);
void finishLinkedCollidable(void* obj, int finishing);
void finishNullCollisionFilter(void* obj, int finishing);
void finishGroupFilter(void* obj, int finishing);
void finishCollisionFilterList(void* obj, int finishing);
void finishMemoryMeshShape(void* obj, int finishing);
void finishBallGun(void* obj, int finishing);
void finishMountedBallGun(void* obj, int finishing);
void finishVehicleRayCastWheelCollide(void* obj, int finishing);

// The integer round-up threshold the cylinder's support mapping uses (computed once).
extern float g_cylinderIntRoundUpThreshold;

} // namespace hk

// Finish constructors of non-shape Havok classes (contact atoms, saved agents, skeleton
// mappers, world objects and phantoms). See hkShapeFinish.h for the general scheme:
// vtables are left to the C++ object model; only runtime-only members are restored.
#include "middleware/havok/hkShapeFinish.h"

#include <cstddef>

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkVertexFormat.h"

namespace hk {
namespace {

// hkpSimpleContactConstraintAtom (header part).
struct SimpleContactAtomImage {
    std::uint16_t atomType;
    std::uint16_t sizeOfAllAtoms;
    std::uint16_t numContactPoints;
    std::uint16_t numReservedContactPoints;
    std::uint8_t numUserDatasForBodyA;
    std::uint8_t numUserDatasForBodyB;
    std::uint8_t contactPointPropertiesStriding;
};

constexpr int kContactPointPropertiesSize = 0x14;   // sizeof(hkpContactPointProperties)
constexpr int kAgentEntryAtomOffset = 0x20;          // atom inside hkpSerializedAgentNnEntry
constexpr int kSkeletonMapperDataOffset = 0x10;      // hkaSkeletonMapper::m_mapping

// Loaded array header (data, size, capacity and flags).
struct ArrayHeaderImage {
    void* data;
    std::int32_t size;
    std::uint32_t capacityAndFlags;

    // Forget the contents (they were not serialised) and mark the storage as not owned.
    void resetUnowned()
    {
        data = nullptr;
        size = 0;
        capacityAndFlags = 0x80000000u;   // DONT_DEALLOCATE, capacity 0
    }
};

// hkpCollidable::BoundingVolumeData
struct BoundingVolumeDataImage {
    std::uint32_t min[3];
    std::uint8_t expansionMin[3];
    std::uint8_t expansionShift;
    std::uint32_t max[3];
    std::uint8_t expansionMax[3];
    std::uint8_t padding;
    std::uint16_t numChildShapeAabbs;
    std::uint16_t capacityChildShapeAabbs;
    void* childShapeAabbs;
    void* childShapeKeys;

    // An invalid volume (min > max) with no child AABBs.
    void invalidate()
    {
        min[0] = 1;
        max[0] = 0;
        numChildShapeAabbs = 0;
        capacityChildShapeAabbs = 0;
        childShapeAabbs = nullptr;
        childShapeKeys = nullptr;
    }
};

// hkpTypedBroadPhaseHandle
struct TypedBroadPhaseHandleImage {
    std::uint32_t id;
    std::int8_t type;
    std::int8_t ownerOffset;
    std::int8_t objectQualityType;
    std::int8_t padding;
    std::uint32_t collisionFilterInfo;
};

// hkpLinkedCollidable (original offsets relative to the collidable in comments).
struct LinkedCollidableImage {
    const void* shape;                       // +0x00 hkpCdBody
    std::uint32_t shapeKey;
    const void* motion;
    const void* parent;
    std::int8_t ownerOffset;                 // +0x10 owner relative to this collidable
    std::uint8_t forceCollideOntoPpu;
    std::uint16_t shapeSizeOnSpu;
    TypedBroadPhaseHandleImage broadPhaseHandle; // +0x14
    BoundingVolumeDataImage boundingVolumeData;  // +0x20
    float allowedPenetrationDepth;
    std::uint8_t padding[0x50 - 0x4C];
    ArrayHeaderImage collisionEntries;       // +0x50
};

// hkMultiThreadCheck
struct MultiThreadCheckImage {
    std::uint32_t threadId;
    std::uint32_t stackTraceId;
    std::uint16_t markCount;
    std::uint16_t markBitStack;

    void reset()
    {
        threadId = 0xFFFFFFF1u;   // UNMARKED
        markCount = 0x8000;
    }
};

// hkpWorldObject (original offsets in comments).
struct WorldObjectImage {
    const void* vtable;
    std::uint16_t memSizeAndFlags;
    std::uint16_t referenceCount;
    void* world;
    std::uint32_t userData;
    LinkedCollidableImage collidable;        // +0x10
    MultiThreadCheckImage multiThreadCheck;  // +0x6C
    void* name;                              // +0x78 (hkStringPtr)
    ArrayHeaderImage properties;
};

// hkpPhantom adds its listener arrays (+0x88, +0x94); hkpCachingShapePhantom and
// hkpSimpleShapePhantom keep their collision-detail array at +0x150.
struct PhantomImage : WorldObjectImage {
    ArrayHeaderImage overlapListeners;
    ArrayHeaderImage phantomListeners;
};

// hkpAabbPhantom: the AABB (+0xA0) is kept; the overlapping collidables (+0xC0) are
// runtime only.
struct AabbPhantomImage : PhantomImage {
    std::uint8_t aabb[0xC0 - 0xA0];
    ArrayHeaderImage overlappingCollidables;
};

struct ShapePhantomImage : PhantomImage {
    std::uint8_t motionState[0x150 - 0xA0];  // hkMotionState, kept as loaded
    ArrayHeaderImage collisionDetails;
};

// hkSmallArray header.
struct SmallArrayImage {
    void* data;
    std::uint16_t size;
    std::uint16_t capacityAndFlags;

    void resetUnowned()
    {
        data = nullptr;
        size = 0;
        capacityAndFlags = 0x8000;   // DONT_DEALLOCATE, capacity 0
    }
};

// hkpEntity (original offsets in comments); hkpRigidBody adds nothing to it.
struct EntityImage : WorldObjectImage {
    std::uint8_t material[0xA8 - 0x88];      // material, impulse limit and solver data, kept as loaded
    SmallArrayImage constraintsMaster;       // +0xA8
    ArrayHeaderImage constraintsSlave;       // +0xB0
    ArrayHeaderImage constraintRuntime;      // +0xBC
    std::uint8_t simulationState[0xE0 - 0xC8];
    std::uint8_t motion[0x11E];              // +0xE0 (vtable left to the object model)
    std::uint16_t motionGravityFactor;       // +0x1FE half precision
    SmallArrayImage contactListeners;        // +0x200
    SmallArrayImage actions;                 // +0x208
};

constexpr std::uint16_t kHalfPrecisionOne = 0x3F80;

} // namespace

// The per-contact property stride depends on how many user words each body adds.
// @func 0x0090BDA4 hkpSimpleContactConstraintAtom::hkpSimpleContactConstraintAtom(hkFinishLoadedObjectFlag)
void finishSimpleContactConstraintAtom(void* atom, int finishing)
{
    if (!finishing)
        return;
    auto* image = static_cast<SimpleContactAtomImage*>(atom);
    const int userWords = image->numUserDatasForBodyA + image->numUserDatasForBodyB;
    image->contactPointPropertiesStriding =
        static_cast<std::uint8_t>(kContactPointPropertiesSize + userWords * 4);
}

// @func 0x008FE9D0 hkpSimpleContactConstraintAtom::finishLoadedObject
void finishSimpleContactConstraintAtomLoadedObject(void* atom, int finishing)
{
    finishSimpleContactConstraintAtom(atom, finishing);
}

// @func 0x009D80E4 hkpSerializedAgentNnEntry::finishLoadedObject
void finishSerializedAgentNnEntry(void* obj, int finishing)
{
    finishSimpleContactConstraintAtom(static_cast<std::uint8_t*>(obj) + kAgentEntryAtomOffset,
                                      finishing);
}

// hkaSkeletonMapperData holds only serialised data.
// @func 0x00A43CD0 hkaSkeletonMapperData::hkaSkeletonMapperData(hkFinishLoadedObjectFlag)
void finishSkeletonMapperData(void*, int) {}

// @func 0x00A3B994 hkaSkeletonMapper::finishLoadedObject
void finishSkeletonMapper(void* obj, int finishing)
{
    finishSkeletonMapperData(static_cast<std::uint8_t*>(obj) + kSkeletonMapperDataOffset,
                             finishing);
}

// A loaded world object is not in any world yet: its collidable gets an invalid
// bounding volume and a broad-phase handle pointing back at the collidable, the
// collision-entry list starts empty and the thread check is reset.
// @func 0x009400F4 hkpWorldObject::hkpWorldObject(hkFinishLoadedObjectFlag)
void finishWorldObject(void* obj, int finishing)
{
    auto* object = static_cast<WorldObjectImage*>(obj);
    LinkedCollidableImage& collidable = object->collidable;
    if (finishing) {
        collidable.boundingVolumeData.invalidate();
        collidable.broadPhaseHandle.ownerOffset = -0x14;  // collidable - handle
    }
    collidable.collisionEntries.resetUnowned();
    object->multiThreadCheck.reset();
    if (finishing)
        collidable.ownerOffset = -0x10;                   // world object - collidable
}

// A loaded entity belongs to no constraint, action or listener yet, and its motion feels full gravity.
// NOTE: the console also gives the motion the vtable of its type here; the port's hk::Motion goes by the type.
// @func 0x0091AA74 hkpEntity::hkpEntity(hkFinishLoadedObjectFlag) (base object copy)
// @func 0x0091AC4C hkpEntity::hkpEntity(hkFinishLoadedObjectFlag)
// @func 0x0091D438 hkpRigidBody::hkpRigidBody(hkFinishLoadedObjectFlag)
void finishEntity(void* obj, int finishing)
{
    finishWorldObject(obj, finishing);
    auto* entity = static_cast<EntityImage*>(obj);
    entity->constraintsMaster.resetUnowned();
    entity->constraintsSlave.resetUnowned();
    entity->constraintRuntime.resetUnowned();
    if (finishing)
        entity->motionGravityFactor = kHalfPrecisionOne;
    entity->contactListeners.resetUnowned();
    entity->actions.resetUnowned();
}

// hkpPhantom level (inlined into the shape phantoms in the original).
void finishPhantom(void* obj, int finishing)
{
    finishWorldObject(obj, finishing);
    auto* phantom = static_cast<PhantomImage*>(obj);
    phantom->overlapListeners.resetUnowned();
    phantom->phantomListeners.resetUnowned();
}

// @func 0x009015B8 hkpCachingShapePhantom::finishLoadedObject
void finishCachingShapePhantom(void* obj, int finishing)
{
    finishPhantom(obj, finishing);
    static_cast<ShapePhantomImage*>(obj)->collisionDetails.resetUnowned();
}

// hkpPairCollisionFilter's pair map (+0x30) is runtime only: a loaded constraint
// collision filter starts with an empty map (no buckets, hash mask -1).
namespace {
struct PairCollisionFilterImage {
    std::uint8_t header[0x30];
    void* elements;          // +0x30
    std::int32_t numElements; // +0x34
    std::int32_t hashMod;     // +0x38
};
} // namespace
// @func 0x009021F4 hkpConstraintCollisionFilter::hkpConstraintCollisionFilter(hkFinishLoadedObjectFlag)
void finishConstraintCollisionFilter(void* obj, int)
{
    auto* image = static_cast<PairCollisionFilterImage*>(obj);
    image->elements = nullptr;
    image->numElements = 0;
    image->hashMod = -1;
}

// @func 0x00900230 hkpAabbPhantom::hkpAabbPhantom(hkFinishLoadedObjectFlag)
void finishAabbPhantom(void* obj, int finishing)
{
    finishPhantom(obj, finishing);
    static_cast<AabbPhantomImage*>(obj)->overlappingCollidables.resetUnowned();
}

// @func 0x009063F4 hkpSimpleShapePhantom::finishLoadedObject
void finishSimpleShapePhantom(void* obj, int finishing)
{
    finishPhantom(obj, finishing);
    static_cast<ShapePhantomImage*>(obj)->collisionDetails.resetUnowned();
}

// A loaded bounding volume is runtime data: it starts out invalid, without child AABBs.
// @func 0x0087B188 hkpCollidable::BoundingVolumeData::BoundingVolumeData(hkFinishLoadedObjectFlag)
void finishBoundingVolumeData(void* obj, int finishing)
{
    if (finishing)
        static_cast<BoundingVolumeDataImage*>(obj)->invalidate();
}

// A collidable additionally points its broad-phase handle back at itself.
// @func 0x0087B350 hkpCollidable::hkpCollidable(hkFinishLoadedObjectFlag)
void finishCollidable(void* obj, int finishing)
{
    if (!finishing)
        return;
    auto* collidable = static_cast<LinkedCollidableImage*>(obj);
    collidable->boundingVolumeData.invalidate();
    collidable->broadPhaseHandle.ownerOffset = -std::int8_t(offsetof(LinkedCollidableImage, broadPhaseHandle));
}

// A linked collidable also starts without collision entries (runtime data, whether
// finishing or only re-typing).
// @func 0x0087DD24 hkpLinkedCollidable::hkpLinkedCollidable(hkFinishLoadedObjectFlag)
void finishLinkedCollidable(void* obj, int finishing)
{
    finishCollidable(obj, finishing);
    static_cast<LinkedCollidableImage*>(obj)->collisionEntries.resetUnowned();
}

// hkpCollisionFilter keeps its kind in a runtime word (+0x20) the finished filters
// set again.
namespace {
enum class CollisionFilterType : std::uint32_t { Unknown = 0, Null = 1, Group = 2, List = 3 };
struct CollisionFilterImage {
    std::uint8_t header[0x20];   // vtables of the filter and its four interfaces, ref count
    CollisionFilterType type;    // +0x20
};
void setFilterType(void* obj, int finishing, CollisionFilterType type)
{
    if (finishing)
        static_cast<CollisionFilterImage*>(obj)->type = type;
}
} // namespace

// @func 0x0087EEEC hkpNullCollisionFilter::hkpNullCollisionFilter(hkFinishLoadedObjectFlag)
void finishNullCollisionFilter(void* obj, int finishing) { setFilterType(obj, finishing, CollisionFilterType::Null); }

// @func 0x0087D05C hkpGroupFilter::hkpGroupFilter(hkFinishLoadedObjectFlag)
void finishGroupFilter(void* obj, int finishing) { setFilterType(obj, finishing, CollisionFilterType::Group); }

// @func 0x0087B38C hkpCollisionFilterList::hkpCollisionFilterList(hkFinishLoadedObjectFlag)
void finishCollisionFilterList(void* obj, int finishing) { setFilterType(obj, finishing, CollisionFilterType::List); }

// Finish constructors of classes whose members are all serialised: their strings
// (hkStringPtr finish constructors) are already valid in the loaded image and the
// vtable is the C++ object model's, so there is nothing to restore.
// @func 0x0085E5E0 hkxAttribute::hkxAttribute(hkFinishLoadedObjectFlag)
// @func 0x00802AB4 hkRootLevelContainer::NamedVariant::NamedVariant(hkFinishLoadedObjectFlag)
// @func 0x007D4438 hkMonitorStreamStringMap::StringMap::StringMap(hkFinishLoadedObjectFlag)
// @func 0x0085E4C8 hkAlignSceneToNodeOptions::hkAlignSceneToNodeOptions(hkFinishLoadedObjectFlag)
// @func 0x00A086F0 hkMemoryMeshMaterial::hkMemoryMeshMaterial(hkFinishLoadedObjectFlag)
// @func 0x00A0D458 hkStorageSkinnedMeshShape::hkStorageSkinnedMeshShape(hkFinishLoadedObjectFlag)
// @func 0x00A0E4C8 hkSkinnedRefMeshShape::hkSkinnedRefMeshShape(hkFinishLoadedObjectFlag)
// @func 0x00A07FC0 hkMemoryMeshBody::hkMemoryMeshBody(hkFinishLoadedObjectFlag)
// @func 0x00A3A6D0 hkaBoneAttachment::hkaBoneAttachment(hkFinishLoadedObjectFlag)
// @func 0x00A3C6C8 hkaMeshBinding::hkaMeshBinding(hkFinishLoadedObjectFlag)
// The base-class parts the derived finish constructors run first (they only install
// the base vtable on the console):
// @func 0x00895318 hkpExtendedMeshShape::Subpart::Subpart(hkFinishLoadedObjectFlag)
// @func 0x00895324 hkpExtendedMeshShape::ShapesSubpart::ShapesSubpart(hkFinishLoadedObjectFlag)
// @func 0x009179EC hkpBreakableMultiMaterial::hkpBreakableMultiMaterial(hkFinishLoadedObjectFlag)
// ...and the shape-specific multi-materials built on it, which add nothing:
// @func 0x00918890 hkpStaticCompoundShapeBreakableMaterial::hkpStaticCompoundShapeBreakableMaterial(hkFinishLoadedObjectFlag)
// @func 0x00919218 hkpExtendedMeshShapeBreakableMaterial::hkpExtendedMeshShapeBreakableMaterial(hkFinishLoadedObjectFlag)
// @func 0x00919A98 hkpListShapeBreakableMaterial::hkpListShapeBreakableMaterial(hkFinishLoadedObjectFlag)
// Filters whose finish constructors only install their vtables:
// @func 0x009D6D38 hkpGroupCollisionFilter::hkpGroupCollisionFilter(hkFinishLoadedObjectFlag)
// @func 0x009D5680 hkpConstrainedSystemFilter::hkpConstrainedSystemFilter(hkFinishLoadedObjectFlag)
// @func 0x009D5A8C hkpDisableEntityCollisionFilter::hkpDisableEntityCollisionFilter(hkFinishLoadedObjectFlag)
// Other classes whose serialised members need no fix-up (only the vtable(s)):
// @func 0x007EEBC8 hkRefCountedProperties::hkRefCountedProperties(hkFinishLoadedObjectFlag)
// @func 0x0085CCA8 hkxMaterialShaderSet::hkxMaterialShaderSet(hkFinishLoadedObjectFlag)
// @func 0x0085CF30 hkxMesh::hkxMesh(hkFinishLoadedObjectFlag)
// @func 0x0085C040 hkxEnvironment::hkxEnvironment(hkFinishLoadedObjectFlag)
// @func 0x008A64A8 hkpStorageMeshShape::SubpartStorage::SubpartStorage(hkFinishLoadedObjectFlag)
// @func 0x009179F8 hkpBreakableMultiMaterial::InverseMapping::InverseMapping(hkFinishLoadedObjectFlag)
// @func 0x009D8DE0 hkpTriggerVolume::hkpTriggerVolume(hkFinishLoadedObjectFlag) (four vtables)
// @func 0x00A076C0 hkIndexedTransformSet::hkIndexedTransformSet(hkFinishLoadedObjectFlag)
// @func 0x00A0A338 hkMultipleVertexBuffer::hkMultipleVertexBuffer(hkFinishLoadedObjectFlag)
// @func 0x00A02858 hkMemoryMeshTexture::hkMemoryMeshTexture(hkFinishLoadedObjectFlag)
// @func 0x0085D318 hkxVertexBuffer::hkxVertexBuffer(hkFinishLoadedObjectFlag) (and its vertex description's)
// @func 0x00A44A00 hkaFootstepAnalysisInfo::hkaFootstepAnalysisInfo(hkFinishLoadedObjectFlag)
// @func 0x00A69580 hkaRagdollInstance::hkaRagdollInstance(hkFinishLoadedObjectFlag)
// (also re-marks itself as the linear-cast kind when finishing; the port's wheel
// collides know their kind from their class)
// @func 0x009F9168 hkpVehicleLinearCastWheelCollide::hkpVehicleLinearCastWheelCollide(hkFinishLoadedObjectFlag)
// Plain structs whose finish constructors have nothing to do at all:
// @func 0x00802AB0 hkRootLevelContainer::hkRootLevelContainer(hkFinishLoadedObjectFlag)
// @func 0x008FC7A8 hkcdStaticMeshTreeBase::hkcdStaticMeshTreeBase(hkFinishLoadedObjectFlag)
// @func 0x008FC7A4 hkpBvCompressedMeshShapeTree::hkpBvCompressedMeshShapeTree(hkFinishLoadedObjectFlag) (shared with its hkcdStaticMeshTree base)
// @func 0x00A0D2E8 hkSkinnedMeshShape::BoneSection::BoneSection(hkFinishLoadedObjectFlag)
// @func 0x007EE354 hkGeometry::hkGeometry(hkFinishLoadedObjectFlag)
// @func 0x007D4464 hkMonitorStreamStringMap::hkMonitorStreamStringMap(hkFinishLoadedObjectFlag)
// @func 0x0085D820 hkxVertexDescription::hkxVertexDescription(hkFinishLoadedObjectFlag)
// ...and the hkTypeInfo finish functions that only run one of the constructors above
// (or an hkStringPtr finish constructor) in place:
// @func 0x007CAB78 hkGeometry::finishLoadedObject
// @func 0x007CB2B4 hkMonitorStreamStringMap::StringMap::finishLoadedObject
// @func 0x007FED30 hkRootLevelContainer::finishLoadedObject
// @func 0x0085B358 hkxVertexDescription::finishLoadedObject
// @func 0x008596CC hkxEnum::Item::finishLoadedObject
// @func 0x0087EEC0 hkpNamedMeshMaterial::finishLoadedObject
// @func 0x008FAC70 hkcdStaticMeshTreeBase::finishLoadedObject
// @func 0x0099DFA8 hkpBvCompressedMeshShapeTree::finishLoadedObject
// @func 0x0099DA98 hkcdStaticMeshTree<hkpBvCompressedMeshShapeTree config>::finishLoadedObject (the template base's copy)
// @func 0x00A3A4A4 hkaAnnotationTrack::Annotation::finishLoadedObject
// @func 0x00A3B704 hkaSkeletonMapperData::finishLoadedObject
void finishSerialisedOnly(void*, int) {}

// hkpFirstPersonGun: the listener list is runtime only (emptied and not owned); a
// finished object also clears its runtime flag byte (+0x8).
namespace {
struct FirstPersonGunImage {
    std::uint8_t header[8];
    std::uint8_t runtimeFlag;          // +0x8
    std::uint8_t pad9[0x14 - 0x9];
    ArrayHeaderImage listeners;        // +0x14
};
} // namespace
// @func 0x009E0CD8 hkpFirstPersonGun::hkpFirstPersonGun(hkFinishLoadedObjectFlag)
// @func 0x009E0D50 hkpFirstPersonGun::hkpFirstPersonGun(hkFinishLoadedObjectFlag) (identical copy)
void finishFirstPersonGun(void* obj, int finishing)
{
    auto* image = static_cast<FirstPersonGunImage*>(obj);
    image->listeners.resetUnowned();
    if (finishing)
        image->runtimeFlag = 0;
}

// The gun subclasses also start with an empty, unowned runtime list of their own: the
// gravity gun its grabbed bodies (+0x20; a finished one marks its gun type, 3), the
// projectile gun its projectiles (+0x2C).
namespace {
struct GravityGunImage {
    FirstPersonGunImage base;
    ArrayHeaderImage grabbedBodies;    // +0x20 on the console
};
struct ProjectileGunImage {
    FirstPersonGunImage base;
    std::uint8_t maxProjectiles[4];    // +0x20.. on the console (plain data)
    std::uint8_t reloadTime[4];
    std::uint8_t reload[4];
    ArrayHeaderImage projectiles;      // +0x2C on the console
};
constexpr std::uint8_t kGunTypeGravity = 3;
} // namespace

// @func 0x009E1478 hkpGravityGun::hkpGravityGun(hkFinishLoadedObjectFlag)
void finishGravityGun(void* obj, int finishing)
{
    finishFirstPersonGun(obj, finishing);
    auto* image = static_cast<GravityGunImage*>(obj);
    image->grabbedBodies.resetUnowned();
    if (finishing)
        image->base.runtimeFlag = kGunTypeGravity;
}

// @func 0x009E2D60 hkpProjectileGun::hkpProjectileGun(hkFinishLoadedObjectFlag)
void finishProjectileGun(void* obj, int finishing)
{
    finishFirstPersonGun(obj, finishing);
    static_cast<ProjectileGunImage*>(obj)->projectiles.resetUnowned();
}

namespace {
// hkMemoryMeshShape: sections index into two shared index buffers (16- and 32-bit);
// their pointers were not serialised.
struct MemoryMeshSectionImage {
    std::uint8_t pad0[8];
    std::uint8_t primitiveType;     // +0x08 hkMeshSection::PrimitiveType
    std::uint8_t pad9[3];
    std::int32_t numPrimitives;     // +0x0C
    std::uint8_t indexType;         // +0x10 1: 16-bit, 2: 32-bit
    std::uint8_t pad11[3];
    void* indices;                  // +0x14
    std::uint8_t pad18[8];
};
static_assert(sizeof(void*) != 4 || sizeof(MemoryMeshSectionImage) == 0x20, "section size");
struct MemoryMeshShapeImage {
    std::uint8_t header[8];
    MemoryMeshSectionImage* sections;   // +0x08
    std::int32_t numSections;           // +0x0C
    std::uint32_t sectionsCapacity;
    std::uint16_t* indices16;           // +0x14
    std::uint8_t pad18[8];
    std::uint32_t* indices32;           // +0x20
};
} // namespace

// Each section takes the next run of its index buffer, in section order.
// @func 0x00A08C90 hkMemoryMeshShape::hkMemoryMeshShape(hkFinishLoadedObjectFlag)
void finishMemoryMeshShape(void* obj, int finishing)
{
    if (!finishing)
        return;
    auto* mesh = static_cast<MemoryMeshShapeImage*>(obj);
    std::uint16_t* next16 = mesh->indices16;
    std::uint32_t* next32 = mesh->indices32;
    for (int i = 0; i < mesh->numSections; ++i) {
        MemoryMeshSectionImage& section = mesh->sections[i];
        const int numIndices = MeshPrimitiveUtil::calculateNumIndices(
            MeshPrimitiveUtil::PrimitiveType(section.primitiveType), section.numPrimitives);
        if (section.indexType == 1) {
            section.indices = next16;
            next16 += numIndices;
        } else if (section.indexType == 2) {
            section.indices = next32;
            next32 += numIndices;
        }
    }
}

namespace {
// hkpBallGun: the queue of fired balls is runtime only; a finished gun gets a fresh one
// with room for m_maxBulletsInWorld balls.
struct BallQueueImage {
    void** data;
    std::int32_t capacity;
    std::int32_t head;
    std::int32_t tail;
    std::int32_t count;
};
struct BallGunImage {
    std::uint8_t header[8];
    std::uint8_t type;                 // +0x08 hkpFirstPersonGun::Type
    std::uint8_t pad9[0x30 - 0x9];
    std::int32_t maxBulletsInWorld;    // +0x30
    std::uint8_t pad34[0x50 - 0x34];
    BallQueueImage* addedBodies;       // +0x50
};
constexpr std::uint8_t kGunTypeBallGun = 1;
constexpr std::uint8_t kGunTypeMountedBallGun = 4;
} // namespace

// @func 0x009DF878 hkpBallGun::hkpBallGun(hkFinishLoadedObjectFlag)
// @func 0x009E08F8 hkpBallGun::hkpBallGun(hkFinishLoadedObjectFlag) (identical copy)
void finishBallGun(void* obj, int finishing)
{
    finishFirstPersonGun(obj, finishing);
    if (!finishing)
        return;
    auto* gun = static_cast<BallGunImage*>(obj);
    gun->type = kGunTypeBallGun;
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    auto* queue = static_cast<BallQueueImage*>(heap.blockAlloc(int(sizeof(BallQueueImage))));
    *queue = BallQueueImage{nullptr, 0, 0, 0, 0};
    if (gun->maxBulletsInWorld > 0) {
        queue->data = static_cast<void**>(heap.blockAlloc(gun->maxBulletsInWorld * int(sizeof(void*))));
        queue->capacity = gun->maxBulletsInWorld;
    }
    gun->addedBodies = queue;
}

// @func 0x009E24B4 hkpMountedBallGun::hkpMountedBallGun(hkFinishLoadedObjectFlag)
void finishMountedBallGun(void* obj, int finishing)
{
    finishBallGun(obj, finishing);
    if (finishing)
        static_cast<BallGunImage*>(obj)->type = kGunTypeMountedBallGun;
}

namespace {
struct VehicleWheelCollideImage {
    std::uint8_t header[8];
    std::uint8_t alreadyUsed;   // +0x08
    std::uint8_t type;          // +0x09 hkpVehicleWheelCollide::WheelCollideType
};
constexpr std::uint8_t kRayCastWheelCollide = 1;
} // namespace

// The embedded reject-chassis listener (+0x14) only needs its vtables, which the C++
// object model owns; the wheel-collide type is runtime only.
// @func 0x009F958C hkpVehicleRayCastWheelCollide::hkpVehicleRayCastWheelCollide(hkFinishLoadedObjectFlag)
void finishVehicleRayCastWheelCollide(void* obj, int finishing)
{
    if (finishing)
        static_cast<VehicleWheelCollideImage*>(obj)->type = kRayCastWheelCollide;
}

} // namespace hk

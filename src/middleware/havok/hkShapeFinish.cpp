// Finish constructors of the Havok shape hierarchy; see hkShapeFinish.h.
#include "middleware/havok/hkShapeFinish.h"


namespace hk {
namespace {

// Layout of a loaded array header (hkArray: data, size, capacity and flags).
template <typename T>
struct ArrayImage {
    T* data;
    std::int32_t size;
    std::int32_t capacityAndFlags;
};

// hkReferencedObject + hkcdShape + hkpShape members.
struct ShapeImage {
    const void* vtable;
    std::uint16_t memSizeAndFlags;
    std::uint16_t referenceCount;
    ShapeType type;
    std::uint8_t dispatchType;
    std::uint8_t bitsPerKey;
    std::uint8_t shapeInfoCodecType;
    std::uint32_t userData;
};
// sizeof(ShapeImage) is 0x10 in the original 32-bit image.

struct BvTreeShapeImage : ShapeImage {
    BvTreeType bvTreeType;
};
// BvTreeShapeImage::bvTreeType sits at 0x10 in the original 32-bit image.

struct StaticCompoundShapeImage : BvTreeShapeImage {
    std::uint8_t pad11[0x18 - 0x11];
    std::int8_t numBitsForChildShapeKey;
    std::uint8_t pad19[3];
    std::uint32_t childShapeKeyMask;
};
// StaticCompoundShapeImage::childShapeKeyMask sits at 0x1C in the original 32-bit image.

// hkpMoppCode: the compiled tree program and its quantisation info.
struct MoppCodeImage {
    std::uint8_t referencedObject[0x10];
    float infoOffset[4];
    ArrayImage<const std::uint8_t> data;
};

struct MoppBvTreeShapeImage : BvTreeShapeImage {
    std::uint8_t pad11[3];
    const MoppCodeImage* code;
    const std::uint8_t* moppData;     // cached copy of code->data for the query loop
    std::uint32_t moppDataSize;
    float codeInfoCopy[4];            // cached copy of code->info
};
// MoppBvTreeShapeImage::codeInfoCopy sits at 0x20 in the original 32-bit image.

struct ShapeCollectionImage : ShapeImage {
    const void* containerVtable;
    std::uint8_t disableWelding;
    CollectionType collectionType;
};
// ShapeCollectionImage::collectionType sits at 0x15 in the original 32-bit image.

struct CompressedMeshShapeImage : ShapeCollectionImage {
    std::uint8_t pad16[0xC4 - 0x16];
    const void* meshMaterials;        // runtime pointer into `materials`
    std::uint16_t materialStriding;
    std::uint8_t padCA[2];
    ArrayImage<std::uint8_t> materials;   // 8-byte material records
};
// CompressedMeshShapeImage::materials sits at 0xCC in the original 32-bit image.

// hkpMeshShape::Subpart
struct MeshSubpartImage {
    const void* vertexBase;
    std::int32_t vertexStriding;
    std::int32_t numVertices;
    const void* indexBase;
    std::uint8_t stridingType;            // 1 = 16-bit indices, 2 = 32-bit
    std::uint8_t materialIndexStridingType; // 0 = invalid, 1 = 8-bit, 2 = 16-bit
    std::uint8_t pad12[0x20 - 0x12];
    const void* materialIndexBase;
    std::int32_t materialStriding;
    const void* materialBase;
    std::uint8_t pad2C[0x38 - 0x2C];
};
// sizeof(MeshSubpartImage) is 0x38 in the original 32-bit image.

enum : std::uint8_t {
    kIndices16 = 1,
    kMaterialIndicesInvalid = 0,
    kMaterialIndices8 = 1,
};

struct MeshShapeImage : ShapeCollectionImage {
    std::uint8_t pad16[0x34 - 0x16];
    ArrayImage<MeshSubpartImage> subparts;
};
// MeshShapeImage::subparts sits at 0x34 in the original 32-bit image.

// hkpStorageMeshShape::SubpartStorage: owns the arrays a subpart points into.
struct MeshSubpartStorageImage {
    std::uint8_t referencedObject[8];
    ArrayImage<const float> vertices;
    ArrayImage<const std::uint16_t> indices16;
    ArrayImage<const std::uint32_t> indices32;
    ArrayImage<const std::uint8_t> materialIndices;
    ArrayImage<const std::uint8_t> materials;
    ArrayImage<const std::uint16_t> materialIndices16;
};

struct StorageMeshShapeImage : MeshShapeImage {
    std::uint8_t pad40[0x60 - 0x40];
    ArrayImage<const MeshSubpartStorageImage*> storage;
};
// StorageMeshShapeImage::storage sits at 0x60 in the original 32-bit image.

struct SampledHeightFieldShapeImage : ShapeImage {
    std::uint8_t pad10[0x35 - 0x10];
    std::uint8_t heightfieldType;   // 0 = storage, 1 = compressed, 2 = user
};

ShapeImage* asShape(void* obj) { return static_cast<ShapeImage*>(obj); }

void setTypeIfFinishing(void* obj, int finishing, ShapeType type)
{
    if (finishing)
        asShape(obj)->type = type;
}

// Most concrete convex primitives set their type tag unconditionally (their own
// constructor body does it), on top of the convex base.
void finishConvexPrimitive(void* obj, int finishing, ShapeType type)
{
    finishConvexShape(obj, finishing);
    asShape(obj)->type = type;
}

void finishBvTreeKind(void* obj, int finishing, BvTreeType kind, ShapeType type)
{
    finishBvTreeShape(obj, finishing);
    if (finishing) {
        auto* tree = static_cast<BvTreeShapeImage*>(obj);
        tree->type = type;
        tree->bvTreeType = kind;
    }
}

void finishCollectionKind(void* obj, int finishing, CollectionType kind, ShapeType type)
{
    finishShapeCollection(obj, finishing);
    if (finishing) {
        auto* collection = static_cast<ShapeCollectionImage*>(obj);
        collection->collectionType = kind;
        collection->type = type;
    }
}

} // namespace

float g_cylinderIntRoundUpThreshold = -1.0f;

// --- hkcdShape / hkpShapeBase / hkpShape ----------------------------------------------

// @func 0x008FE9A8 hkcdShape::hkcdShape(hkFinishLoadedObjectFlag)
void finishCdShape(void*, int)
{
    // Only the vtable is installed at this level.
}

// @func 0x0088C994 hkpShapeBase::hkpShapeBase(hkFinishLoadedObjectFlag)
// @func 0x0088C9F4 hkpShapeBase::hkpShapeBase(hkFinishLoadedObjectFlag) (second copy)
void finishShapeBase(void* obj, int finishing)
{
    finishCdShape(obj, finishing);
    setTypeIfFinishing(obj, finishing, ShapeType::Invalid);
}

// @func 0x0088C35C hkpShape::hkpShape(hkFinishLoadedObjectFlag)
// @func 0x0088C3B0 hkpShape::hkpShape(hkFinishLoadedObjectFlag) (second copy)
void finishShape(void* obj, int finishing)
{
    finishShapeBase(obj, finishing);
    setTypeIfFinishing(obj, finishing, ShapeType::Invalid);
}

// --- convex shapes --------------------------------------------------------------------

// @func 0x008800B8 hkpSphereRepShape::hkpSphereRepShape(hkFinishLoadedObjectFlag)
void finishSphereRepShape(void* obj, int finishing)
{
    finishShape(obj, finishing);
    asShape(obj)->type = ShapeType::SphereRep;
}

// @func 0x00898DA4 hkpConvexShape::hkpConvexShape(hkFinishLoadedObjectFlag)
void finishConvexShape(void* obj, int finishing)
{
    finishSphereRepShape(obj, finishing);
    asShape(obj)->type = ShapeType::Convex;
}

// @func 0x00899594 hkpBoxShape::hkpBoxShape(hkFinishLoadedObjectFlag)
void finishBoxShape(void* obj, int finishing) { finishConvexPrimitive(obj, finishing, ShapeType::Box); }

// @func 0x00899AE4 hkpCapsuleShape::hkpCapsuleShape(hkFinishLoadedObjectFlag)
void finishCapsuleShape(void* obj, int finishing) { finishConvexPrimitive(obj, finishing, ShapeType::Capsule); }

// @func 0x0089A7A8 hkpConvexTransformShape::hkpConvexTransformShape(hkFinishLoadedObjectFlag)
void finishConvexTransformShape(void* obj, int finishing)
{
    finishConvexPrimitive(obj, finishing, ShapeType::ConvexTransform);
}

// @func 0x0089C0B0 hkpConvexTranslateShape::hkpConvexTranslateShape(hkFinishLoadedObjectFlag)
void finishConvexTranslateShape(void* obj, int finishing)
{
    finishConvexPrimitive(obj, finishing, ShapeType::ConvexTranslate);
}

// @func 0x0089D5A8 hkpConvexVerticesShape::hkpConvexVerticesShape(hkFinishLoadedObjectFlag)
void finishConvexVerticesShape(void* obj, int finishing)
{
    finishConvexShape(obj, finishing);
    setTypeIfFinishing(obj, finishing, ShapeType::ConvexVertices);
}

// The first time a cylinder is finished, the shared round-up threshold is derived by
// stepping 0.01 at a time towards 1.1 (at most 100 steps).
// @func 0x0089EFE8 hkpCylinderShape::hkpCylinderShape(hkFinishLoadedObjectFlag)
void finishCylinderShape(void* obj, int finishing)
{
    finishConvexShape(obj, finishing);
    if (finishing && g_cylinderIntRoundUpThreshold < 0.0f) {
        const float step = 0.01f;
        float value = step;
        bool reachedLimit = false;
        for (int i = 0; i < 100; ++i) {
            value += step;
            if (!(value < 1.1f)) {
                reachedLimit = true;
                break;
            }
        }
        g_cylinderIntRoundUpThreshold = reachedLimit ? 0.0f : 1.0f - value;
    }
    asShape(obj)->type = ShapeType::Cylinder;
}

// @func 0x0089FF80 hkpSphereShape::hkpSphereShape(hkFinishLoadedObjectFlag)
void finishSphereShape(void* obj, int finishing) { finishConvexPrimitive(obj, finishing, ShapeType::Sphere); }

// @func 0x008A0E88 hkpTriangleShape::hkpTriangleShape(hkFinishLoadedObjectFlag)
void finishTriangleShape(void* obj, int finishing) { finishConvexPrimitive(obj, finishing, ShapeType::Triangle); }

// @func 0x008A26C0 hkpConvexListShape::hkpConvexListShape(hkFinishLoadedObjectFlag)
void finishConvexListShape(void* obj, int finishing)
{
    finishConvexPrimitive(obj, finishing, ShapeType::ConvexList);
}

// @func 0x008A5BC8 hkpMultiSphereShape::hkpMultiSphereShape(hkFinishLoadedObjectFlag)
void finishMultiSphereShape(void* obj, int finishing)
{
    finishSphereRepShape(obj, finishing);
    asShape(obj)->type = ShapeType::MultiSphere;
}

// --- height fields and simple wrappers ------------------------------------------------

// @func 0x008A8A40 hkpSampledHeightFieldShape::hkpSampledHeightFieldShape(hkFinishLoadedObjectFlag)
// @func 0x008A8BF8 hkpSampledHeightFieldShape::hkpSampledHeightFieldShape(hkFinishLoadedObjectFlag) (second copy)
void finishSampledHeightFieldShape(void* obj, int finishing)
{
    finishShape(obj, finishing);
    asShape(obj)->type = ShapeType::HeightField;   // hkpHeightFieldShape level
    setTypeIfFinishing(obj, finishing, ShapeType::SampledHeightField);
}

// @func 0x0087D2D8 hkpCompressedSampledHeightFieldShape::hkpCompressedSampledHeightFieldShape(hkFinishLoadedObjectFlag)
void finishCompressedSampledHeightFieldShape(void* obj, int finishing)
{
    finishSampledHeightFieldShape(obj, finishing);
    if (finishing)
        static_cast<SampledHeightFieldShapeImage*>(obj)->heightfieldType = 1;
}

// @func 0x0087D92C hkpStorageSampledHeightFieldShape::hkpStorageSampledHeightFieldShape(hkFinishLoadedObjectFlag)
void finishStorageSampledHeightFieldShape(void* obj, int finishing)
{
    finishSampledHeightFieldShape(obj, finishing);
    if (finishing)
        static_cast<SampledHeightFieldShapeImage*>(obj)->heightfieldType = 0;
}

// @func 0x008A8880 hkpPlaneShape::hkpPlaneShape(hkFinishLoadedObjectFlag)
void finishPlaneShape(void* obj, int finishing)
{
    finishShape(obj, finishing);
    asShape(obj)->type = ShapeType::HeightField;
    asShape(obj)->type = ShapeType::Plane;
}

// @func 0x008B43C4 hkpBvShape::hkpBvShape(hkFinishLoadedObjectFlag)
void finishBvShape(void* obj, int finishing)
{
    finishShape(obj, finishing);
    asShape(obj)->type = ShapeType::Bv;
}

// @func 0x008B4580 hkpMultiRayShape::hkpMultiRayShape(hkFinishLoadedObjectFlag)
void finishMultiRayShape(void* obj, int finishing)
{
    finishShape(obj, finishing);
    asShape(obj)->type = ShapeType::MultiRay;
}

// @func 0x008B4B58 hkpTransformShape::hkpTransformShape(hkFinishLoadedObjectFlag)
void finishTransformShape(void* obj, int finishing)
{
    finishShape(obj, finishing);
    asShape(obj)->type = ShapeType::Transform;
}

// --- bounding-volume trees ------------------------------------------------------------

// @func 0x00897BE0 hkpBvTreeShape::hkpBvTreeShape(hkFinishLoadedObjectFlag)
void finishBvTreeShape(void* obj, int finishing)
{
    finishShape(obj, finishing);
    if (finishing) {
        auto* tree = static_cast<BvTreeShapeImage*>(obj);
        tree->bvTreeType = BvTreeType::User;
        tree->type = ShapeType::BvTree;
    }
}

// @func 0x008B25CC hkpTriSampledHeightFieldBvTreeShape::hkpTriSampledHeightFieldBvTreeShape(hkFinishLoadedObjectFlag)
void finishTriSampledHeightFieldBvTreeShape(void* obj, int finishing)
{
    finishBvTreeKind(obj, finishing, BvTreeType::TriSampledHeightField,
                     ShapeType::TriSampledHeightFieldBvTree);
}

// @func 0x0099E1C8 hkpBvCompressedMeshShape::hkpBvCompressedMeshShape(hkFinishLoadedObjectFlag)
void finishBvCompressedMeshShape(void* obj, int finishing)
{
    finishBvTreeKind(obj, finishing, BvTreeType::CompressedMesh, ShapeType::BvCompressedMesh);
}

// The disabled-key table has no runtime-only state.
// @func 0x009BE990 hkpShapeKeyTable::hkpShapeKeyTable(hkFinishLoadedObjectFlag)
void finishShapeKeyTable(void*, int) {}

// @func 0x009BF6C0 hkpStaticCompoundShape::hkpStaticCompoundShape(hkFinishLoadedObjectFlag)
void finishStaticCompoundShape(void* obj, int finishing)
{
    finishBvTreeShape(obj, finishing);
    auto* shape = static_cast<StaticCompoundShapeImage*>(obj);
    finishShapeKeyTable(reinterpret_cast<std::uint8_t*>(shape) + 0x38, finishing);
    if (finishing) {
        shape->type = ShapeType::StaticCompound;
        shape->bvTreeType = BvTreeType::StaticCompound;
        const int bits = shape->numBitsForChildShapeKey;
        shape->childShapeKeyMask = bits >= 0 ? (1u << bits) - 1u : 0u;
    }
}

// A MOPP tree caches its code's data pointer, size and quantisation info so the query
// loop does not have to chase the code object.
// @func 0x0087E82C hkpMoppBvTreeShape::hkpMoppBvTreeShape(hkFinishLoadedObjectFlag)
void finishMoppBvTreeShape(void* obj, int finishing)
{
    finishBvTreeShape(obj, finishing);
    if (!finishing)
        return;
    auto* shape = static_cast<MoppBvTreeShapeImage*>(obj);
    shape->bvTreeType = BvTreeType::Mopp;
    if (finishing == 1) {
        const MoppCodeImage* code = shape->code;
        shape->type = ShapeType::Mopp;
        for (int i = 0; i < 4; ++i)
            shape->codeInfoCopy[i] = code->infoOffset[i];
        shape->moppData = code->data.data;
        shape->moppDataSize = static_cast<std::uint32_t>(code->data.size);
    }
}

// --- collections ----------------------------------------------------------------------

// @func 0x008EDDD8 hkpShapeCollection::hkpShapeCollection(hkFinishLoadedObjectFlag)
void finishShapeCollection(void* obj, int finishing)
{
    finishShape(obj, finishing);
    if (finishing) {
        auto* collection = static_cast<ShapeCollectionImage*>(obj);
        collection->collectionType = CollectionType::User;
        collection->type = ShapeType::Collection;
    }
}

// @func 0x0088D5E8 hkpCompressedMeshShape::hkpCompressedMeshShape(hkFinishLoadedObjectFlag)
void finishCompressedMeshShape(void* obj, int finishing)
{
    finishShapeCollection(obj, finishing);
    if (!finishing)
        return;
    auto* mesh = static_cast<CompressedMeshShapeImage*>(obj);
    mesh->type = ShapeType::CompressedMesh;
    mesh->collectionType = CollectionType::CompressedMesh;
    if (mesh->materials.size != 0) {
        mesh->meshMaterials = mesh->materials.data;
        mesh->materialStriding = 8;
    }
}

// @func 0x00893E18 hkpListShape::hkpListShape(hkFinishLoadedObjectFlag)
void finishListShape(void* obj, int finishing)
{
    finishCollectionKind(obj, finishing, CollectionType::List, ShapeType::List);
}

// @func 0x00894D80 hkpSimpleMeshShape::hkpSimpleMeshShape(hkFinishLoadedObjectFlag)
void finishSimpleMeshShape(void* obj, int finishing)
{
    finishCollectionKind(obj, finishing, CollectionType::SimpleMesh, ShapeType::TriangleCollection);
}

// @func 0x008A2F88 hkpConvexPieceMeshShape::hkpConvexPieceMeshShape(hkFinishLoadedObjectFlag)
void finishConvexPieceMeshShape(void* obj, int finishing)
{
    finishShapeCollection(obj, finishing);
    setTypeIfFinishing(obj, finishing, ShapeType::Collection);
}

// Old assets may not record the material index width of a subpart: default to 8 bits.
// @func 0x008A47F0 hkpMeshShape::hkpMeshShape(hkFinishLoadedObjectFlag)
// @func 0x008A49B8 hkpMeshShape::hkpMeshShape(hkFinishLoadedObjectFlag) (second copy)
void finishMeshShape(void* obj, int finishing)
{
    finishShapeCollection(obj, finishing);
    if (!finishing)
        return;
    auto* mesh = static_cast<MeshShapeImage*>(obj);
    for (int i = 0; i < mesh->subparts.size; ++i) {
        MeshSubpartImage& subpart = mesh->subparts.data[i];
        if (subpart.materialIndexStridingType == kMaterialIndicesInvalid)
            subpart.materialIndexStridingType = kMaterialIndices8;
    }
    mesh->type = ShapeType::TriangleCollection;
    mesh->collectionType = CollectionType::MeshShape;
}

// @func 0x008A43EC hkpFastMeshShape::hkpFastMeshShape(hkFinishLoadedObjectFlag)
void finishFastMeshShape(void* obj, int finishing)
{
    finishMeshShape(obj, finishing);
    setTypeIfFinishing(obj, finishing, ShapeType::TriangleCollection);
}

// A storage mesh owns the arrays its subparts reference: point every subpart back at
// the vertex, index and material arrays of its storage record.
// @func 0x008A64B8 hkpStorageMeshShape::hkpStorageMeshShape(hkFinishLoadedObjectFlag)
void finishStorageMeshShape(void* obj, int finishing)
{
    finishMeshShape(obj, finishing);
    if (!finishing)
        return;
    auto* mesh = static_cast<StorageMeshShapeImage*>(obj);
    for (int i = 0; i < mesh->subparts.size; ++i) {
        MeshSubpartImage& subpart = mesh->subparts.data[i];
        const MeshSubpartStorageImage* storage = mesh->storage.data[i];
        subpart.vertexBase = storage->vertices.data;
        if (subpart.stridingType == kIndices16)
            subpart.indexBase = storage->indices16.data;
        else
            subpart.indexBase = storage->indices32.data;
        if (subpart.materialIndexStridingType == kMaterialIndices8)
            subpart.materialIndexBase = storage->materialIndices.data;
        else
            subpart.materialIndexBase = storage->materialIndices16.data;
        subpart.materialBase = storage->materials.data;
    }
}

// @func 0x008B38B4 hkpTriSampledHeightFieldCollection::hkpTriSampledHeightFieldCollection(hkFinishLoadedObjectFlag)
void finishTriSampledHeightFieldCollection(void* obj, int finishing)
{
    finishCollectionKind(obj, finishing, CollectionType::TriSampledHeightField,
                         ShapeType::TriSampledHeightFieldCollection);
}

} // namespace hk

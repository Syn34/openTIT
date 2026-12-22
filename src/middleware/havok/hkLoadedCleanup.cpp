// Cleanup functions (hkTypeInfo::cleanupLoadedObject) of small reflected structs whose
// members own resources: string pointers that may own their characters and counted
// references. When a packfile is unloaded, each loaded instance is destroyed in place;
// only the members are released, the storage belongs to the packfile.
//
// In the binary each of these functions is directly followed by the class's static
// initialiser (the hkClass / hkTypeInfo construction), which shares its address range.

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkSerializedAgentNnEntry.h"
#include "middleware/havok/hkMemory.h"

namespace hk {
namespace {

using Ref = RefPtr<ReferencedObject>;

// One name string (hkMonitorStreamColorTable::ColorPair, hkMonitorStreamFrameInfo,
// hkaBone: the string is the first member).
struct NamedImage {
    StringPtr name;
};

// A 4-byte value followed by a string (hkxNode::AnnotationData, hkxEnum::Item,
// hkpNamedMeshMaterial, hkaAnnotationTrack::Annotation).
struct ValueAndStringImage {
    std::uint32_t value;
    StringPtr text;
};

// hkMonitorStreamStringMap::StringMap: a 64-bit id followed by the string.
struct IdAndStringImage {
    std::uint64_t id;
    StringPtr string;
};

// Two strings (hkMemoryResourceHandle::ExternalLink, hkxEnvironment::Variable).
struct TwoStringImage {
    StringPtr first;
    StringPtr second;
};

// One counted reference (hkxMaterial::TextureStage, hkMultipleVertexBuffer::
// VertexBufferInfo, hkSkinnedMeshShape::BoneSection, hkaSkeleton::LocalFrameOnBone).
struct ReferenceImage {
    Ref object;
};

// hkxAttribute: name string, then the referenced value object.
struct AttributeImage {
    StringPtr name;
    Ref value;
};

// hkxAttributeGroup: the group name, then its attributes (each a name and a value).
struct AttributeGroupImage {
    StringPtr name;
    Array<AttributeImage> attributes;
};

// hkRootLevelContainer::NamedVariant: name, class name, then the referenced object.
struct NamedVariantImage {
    StringPtr name;
    StringPtr className;
    Ref variant;
};

// hkpExtendedMeshShape::ShapesSubpart: the common Subpart header (type, material
// stride/striding info, user data; 0x14 bytes on the PS3) followed by the array of
// counted references to the child convex shapes.
struct ShapesSubpartImage {
    std::uint8_t subpartHeader[0x14];
    Array<Ref> childShapes;
};

// hkaSkeletonMapperData: the two skeletons (counted references), then the simple
// (bone -> bone, 64-byte entries) and chain (112-byte entries) mappings and the list of
// unmapped bone indices. Destruction releases the arrays, then the skeletons.
struct SkeletonMapperDataImage {
    struct SimpleMapping { std::uint8_t bytes[0x40]; };
    struct ChainMapping { std::uint8_t bytes[0x70]; };
    Ref skeletonA;
    Ref skeletonB;
    Array<SimpleMapping> simpleMappings;
    Array<ChainMapping> chainMappings;
    Array<std::int16_t> unmappedBones;
};

// hkxVertexBuffer::VertexData: the vertex stream storage, one array per element width.
struct VertexDataImage {
    struct Vector4 { float v[4]; };
    Array<Vector4> vectorData;
    Array<std::uint32_t> floatData;
    Array<std::uint32_t> uint32Data;
    Array<std::uint16_t> uint16Data;
    Array<std::uint8_t> uint8Data;
};

// hkpCompressedMeshShape::Chunk: quantisation offset, then the vertex, index, strip
// length and welding-info arrays.
struct CompressedMeshChunkImage {
    float offset[4];
    Array<std::uint16_t> vertices;
    Array<std::uint16_t> indices;
    Array<std::uint16_t> stripLengths;
    Array<std::uint16_t> weldingInfo;
};

// hkpCompressedMeshShape::ConvexPiece: quantisation offset and the vertex array (the
// remaining members are plain data).
struct CompressedMeshConvexPieceImage {
    float offset[4];
    Array<std::uint16_t> vertices;
};

// hkSmallArray: pointer, 16-bit size, 16-bit capacity whose top bit marks storage the
// array does not own. Its storage comes from the thread's heap allocator.
template <typename T>
struct SmallArrayImage {
    T* data;
    std::uint16_t size;
    std::uint16_t capacityAndFlags;

    void release()
    {
        if ((capacityAndFlags & 0x8000) == 0) {
            const int capacity = capacityAndFlags & 0x3FFF;
            MemoryRouter::getInstance().heap().blockFree(data, capacity * int(sizeof(T)));
        }
    }
};

// hkpEntity::ExtendedListeners: activation and entity listener lists.
struct EntityExtendedListenersImage {
    SmallArrayImage<void*> activationListeners;
    SmallArrayImage<void*> entityListeners;

    ~EntityExtendedListenersImage()
    {
        entityListeners.release();
        activationListeners.release();
    }
};

// A struct whose only owned resource is one array at its start: hkBitField and
// hkSetUint32 (32-bit words), the hkcdDynamicTree / hkcdStaticTree node storages
// (32-byte nodes).
template <int ElementBytes>
struct LeadingArrayImage {
    struct Element { std::uint8_t bytes[ElementBytes]; };
    Array<Element> elements;
};

// hkpLinkedCollidable: the hkpCollidable (0x50 bytes) followed by its collision
// entries (agent + partner, 8 bytes each).
struct LinkedCollidableImage {
    struct CollisionEntry { void* agentEntry; void* partner; };
    std::uint8_t collidable[0x50];
    Array<CollisionEntry> collisionEntries;   // +0x50
};

// hkpGenericConstraintDataScheme: its info block, then the data vectors, the command
// stream, the modifiers and the motors (pointers; the scheme does not count them).
struct GenericConstraintDataSchemeImage {
    struct Word { std::uint32_t value; };
    struct Vec { float v[4]; };
    std::uint8_t info[0x10];
    Array<Vec> data;          // +0x10
    Array<Word> commands;     // +0x1C
    Array<void*> modifiers;   // +0x28
    Array<void*> motors;      // +0x34
};

// hkaAnnotationTrack: the track name, then its annotations (time and text).
struct AnnotationTrackImage {
    StringPtr trackName;
    Array<ValueAndStringImage> annotations;
};

// hkMonitorStreamStringMap: its (id, string) entries.
struct MonitorStreamStringMapImage {
    Array<IdAndStringImage> map;
};

// hkGeometry: vertices and triangles (16 bytes each, plain data).
struct GeometryImage {
    struct Record16 {
        std::uint8_t bytes[16];
    };
    Array<Record16> vertices;
    Array<Record16> triangles;
};

template <class Image>
void destroyImage(void* obj)
{
    static_cast<Image*>(obj)->~Image();
}

} // namespace

// @func 0x00A3A388 hkaAnnotationTrack::cleanupLoadedObject
void cleanupAnnotationTrack(void* obj) { destroyImage<AnnotationTrackImage>(obj); }

// @func 0x007CB168 hkMonitorStreamStringMap::cleanupLoadedObject
void cleanupMonitorStreamStringMap(void* obj) { destroyImage<MonitorStreamStringMapImage>(obj); }

// @func 0x007CAA94 hkGeometry::cleanupLoadedObject
void cleanupGeometry(void* obj) { destroyImage<GeometryImage>(obj); }

// @func 0x007CB240 hkMonitorStreamColorTable::ColorPair::cleanupLoadedObject
// @func 0x007CB264 hkMonitorStreamFrameInfo::cleanupLoadedObject
// @func 0x00A3AA80 hkaBone::cleanupLoadedObject
void cleanupNamedStruct(void* obj) { destroyImage<NamedImage>(obj); }

// @func 0x00858644 hkxNode::AnnotationData::cleanupLoadedObject
// @func 0x008596A0 hkxEnum::Item::cleanupLoadedObject
// @func 0x0087EE94 hkpNamedMeshMaterial::cleanupLoadedObject
// @func 0x00A3A478 hkaAnnotationTrack::Annotation::cleanupLoadedObject
void cleanupValueAndStringStruct(void* obj) { destroyImage<ValueAndStringImage>(obj); }

// @func 0x007CB288 hkMonitorStreamStringMap::StringMap::cleanupLoadedObject
void cleanupIdAndStringStruct(void* obj) { destroyImage<IdAndStringImage>(obj); }

// @func 0x007FE8D4 hkMemoryResourceHandle::ExternalLink::cleanupLoadedObject
// @func 0x00856860 hkxEnvironment::Variable::cleanupLoadedObject
void cleanupTwoStringStruct(void* obj) { destroyImage<TwoStringImage>(obj); }

// @func 0x008573B0 hkxMaterial::TextureStage::cleanupLoadedObject
// @func 0x00A03130 hkMultipleVertexBuffer::VertexBufferInfo::cleanupLoadedObject
// @func 0x00A03454 hkSkinnedMeshShape::BoneSection::cleanupLoadedObject
// @func 0x00A3BE90 hkaSkeleton::LocalFrameOnBone::cleanupLoadedObject
// @func 0x007CBCA0 hkRefCountedProperties::Entry::cleanupLoadedObject
void cleanupReferenceStruct(void* obj) { destroyImage<ReferenceImage>(obj); }

// @func 0x00855C00 hkxAttribute::cleanupLoadedObject
void cleanupAttribute(void* obj) { destroyImage<AttributeImage>(obj); }

// The attributes go first (last to first: value reference, then name), then the
// array storage and the group name.
// @func 0x00855890 hkxAttributeGroup::cleanupLoadedObject
void cleanupAttributeGroup(void* obj) { destroyImage<AttributeGroupImage>(obj); }

// @func 0x007FECC0 hkRootLevelContainer::NamedVariant::cleanupLoadedObject
void cleanupNamedVariant(void* obj) { destroyImage<NamedVariantImage>(obj); }

// hkRootLevelContainer's named-variant array: destroys the entries (last to first) and
// frees the storage.
// @func 0x007FEF10 hkArray<hkRootLevelContainer::NamedVariant>::clearAndDeallocate
void clearNamedVariantArray(void* array) { static_cast<Array<NamedVariantImage>*>(array)->clearAndDeallocate(); }

// hkpExtendedMeshShape::ShapesSubpart destructor: drops the child-shape references
// (last to first) and frees the array storage.
// @func 0x00890068 hkpExtendedMeshShape::ShapesSubpart::~ShapesSubpart
void destroyShapesSubpart(void* obj) { destroyImage<ShapesSubpartImage>(obj); }

// @func 0x0087C8CC hkpExtendedMeshShape::ShapesSubpart::cleanupLoadedObject
void cleanupShapesSubpart(void* obj) { destroyShapesSubpart(obj); }

// @func 0x00A43CD4 hkaSkeletonMapperData::~hkaSkeletonMapperData
void destroySkeletonMapperData(void* obj) { destroyImage<SkeletonMapperDataImage>(obj); }

// @func 0x00A3B6E0 hkaSkeletonMapperData::cleanupLoadedObject
void cleanupSkeletonMapperData(void* obj) { destroySkeletonMapperData(obj); }

// The sub-track destructor is the track destructor (the extra offsets own nothing);
// the console build keeps two copies with different amounts of inlined recursion.
// @func 0x009DDA50 hkpSerializedSubTrack1nInfo::~hkpSerializedSubTrack1nInfo
// @func 0x009DE010 hkpSerializedTrack1nInfo::~hkpSerializedTrack1nInfo
void destroyTrack1nInfo(void* obj) { destroyImage<SerializedTrack1nInfo>(obj); }

// @func 0x009D7E44 hkpSerializedSubTrack1nInfo::cleanupLoadedObject
// @func 0x009D7E68 hkpSerializedTrack1nInfo::cleanupLoadedObject
void cleanupTrack1nInfo(void* obj) { destroyTrack1nInfo(obj); }

// @func 0x0085AF28 hkxVertexBuffer::VertexData::cleanupLoadedObject
void cleanupVertexData(void* obj) { destroyImage<VertexDataImage>(obj); }

// @func 0x0087BA6C hkpCompressedMeshShape::Chunk::cleanupLoadedObject
void cleanupCompressedMeshChunk(void* obj) { destroyImage<CompressedMeshChunkImage>(obj); }

// @func 0x0087B9EC hkpCompressedMeshShape::ConvexPiece::cleanupLoadedObject
void cleanupCompressedMeshConvexPiece(void* obj)
{
    destroyImage<CompressedMeshConvexPieceImage>(obj);
}

// @func 0x007C9F60 hkBitField::cleanupLoadedObject
// @func 0x007CBE94 hkSetUint32::cleanupLoadedObject
void cleanupWordArrayStruct(void* obj) { destroyImage<LeadingArrayImage<4>>(obj); }

// @func 0x008F9C40 hkcdDynamicTree::DefaultTreePtrStorage::cleanupLoadedObject
// @func 0x008FA308 hkcdDynamicTree::DynamicStoragePtr::cleanupLoadedObject
// @func 0x008FB7D0 hkcdStaticTree::DefaultTreeStorage4::cleanupLoadedObject
// @func 0x008FC08C hkcdStaticTree::DynamicStorage4::cleanupLoadedObject
void cleanupTreeNodeStorage(void* obj) { destroyImage<LeadingArrayImage<32>>(obj); }

// @func 0x0087DD7C hkpLinkedCollidable::cleanupLoadedObject
void cleanupLinkedCollidable(void* obj) { destroyImage<LinkedCollidableImage>(obj); }

// @func 0x00903290 hkpGenericConstraintDataScheme::cleanupLoadedObject
void cleanupGenericConstraintDataScheme(void* obj) { destroyImage<GenericConstraintDataSchemeImage>(obj); }

// @func 0x00902B1C hkpEntity::ExtendedListeners::cleanupLoadedObject
void cleanupEntityExtendedListeners(void* obj) { destroyImage<EntityExtendedListenersImage>(obj); }

} // namespace hk

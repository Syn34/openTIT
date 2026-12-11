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

template <class Image>
void destroyImage(void* obj)
{
    static_cast<Image*>(obj)->~Image();
}

} // namespace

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

// @func 0x007FECC0 hkRootLevelContainer::NamedVariant::cleanupLoadedObject
void cleanupNamedVariant(void* obj) { destroyImage<NamedVariantImage>(obj); }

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

} // namespace hk

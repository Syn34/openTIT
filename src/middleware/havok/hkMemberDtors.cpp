// Destructors of Havok classes whose teardown is "release the members it owns":
// one owned hkArray (scene-export data channels, animated tracks, collision agents
// that keep a partner list) or one or two counted references (shapes wrapping a
// child shape). Each class is modelled as an image of the members it owns; the
// complete destructor releases them and the deleting destructor then returns the
// object's m_memSizeAndFlags bytes to the heap (hkReferencedObject::operator delete).
// The vtable rewinds of the original are owned by the C++ object model.
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"

namespace hk {
namespace {

// hkReferencedObject header.
struct ObjectHeader {
    const void* vtable;
    std::uint16_t memSizeAndFlags;
    std::int16_t referenceCount;
};

template <class Image>
void destroyImage(void* obj)
{
    static_cast<Image*>(obj)->~Image();
}

template <class Image>
void destroyAndFreeImage(void* obj)
{
    auto* image = static_cast<Image*>(obj);
    const int size = image->header.memSizeAndFlags;
    image->~Image();
    MemoryRouter::getInstance().heap().blockFree(obj, size);
}

// An object whose only owned member is one array of T, `Offset` bytes in.
template <class T, int Offset>
struct OwnedArrayImage {
    ObjectHeader header;
    std::uint8_t pad[Offset - 8];
    Array<T> items;
};
template <class T>
struct OwnedArrayImage<T, 8> {
    ObjectHeader header;
    Array<T> items;
};

template <int Bytes>
struct Record {
    std::uint8_t bytes[Bytes];
};

// hkpBvTreeAgent::m_collisionPartners entry: child key and the child agent.
struct BvTreeCollisionPartner {
    std::uint32_t key;
    void* agentEntry;
    std::uint32_t padding;
};

// hkpHeightFieldAgent::m_contactPointId entries.
using ContactPointIdValue = std::uint16_t;

// A counted reference that may be null.
struct OptionalRef {
    const ReferencedObject* object;
    ~OptionalRef()
    {
        if (object)
            object->removeReference();
    }
};

// A counted reference that is never null.
struct RequiredRef {
    const ReferencedObject* object;
    ~RequiredRef() { object->removeReference(); }
};

// hkpSingleShapeContainer: interface vtable plus the child shape (may be null).
struct SingleShapeContainerImage {
    const void* vtable;
    OptionalRef childShape;
};

// hkpConvexTransformShapeBase / hkpConvexTransformShape / hkpConvexTranslateShape:
// the convex header (radius etc.) then the single-shape container.
struct ConvexWrapperShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x14 - 0x8];
    SingleShapeContainerImage childShape;
};

// hkpTransformShape / hkpTriSampledHeightFieldBvTreeShape: shape header, then the container.
struct TransformShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x10 - 0x8];
    SingleShapeContainerImage childShape;
};

struct TriSampledHeightFieldBvTreeShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x14 - 0x8];
    SingleShapeContainerImage childShape;
};

// hkpBvShape: the bounding-volume shape, then the child container.
struct BvShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x10 - 0x8];
    RequiredRef boundingVolumeShape;
    SingleShapeContainerImage childShape;
};

// hkpMoppBvTreeShape: hkMoppBvTreeShapeBase (the MOPP code), then the child container.
// Members are released child first, then the code (reverse declaration order).
struct MoppBvTreeShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x14 - 0x8];
    RequiredRef code;
    std::uint8_t pad18[0x30 - 0x18];
    SingleShapeContainerImage childShape;
};

struct MoppBvTreeShapeBaseImage {
    ObjectHeader header;
    std::uint8_t pad8[0x14 - 0x8];
    RequiredRef code;
};

// hkpConvexPieceMeshShape: the convex-piece stream and the display mesh.
struct ConvexPieceMeshShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    RequiredRef convexPieceStream;
    RequiredRef displayMesh;
};

} // namespace

// --- scene export data (hkx) -------------------------------------------------------------

// @func 0x00854E84 hkxAnimatedFloat::~hkxAnimatedFloat
// @func 0x00856758 hkxEdgeSelectionChannel::~hkxEdgeSelectionChannel
// @func 0x0085AE44 hkxTriangleSelectionChannel::~hkxTriangleSelectionChannel
// @func 0x0085B76C hkxVertexFloatDataChannel::~hkxVertexFloatDataChannel
// @func 0x0085BA28 hkxVertexIntDataChannel::~hkxVertexIntDataChannel
// @func 0x0085BCE4 hkxVertexSelectionChannel::~hkxVertexSelectionChannel
void destroyHkxWordArrayObject(void* obj) { destroyImage<OwnedArrayImage<std::uint32_t, 8>>(obj); }

// @func 0x00854D9C hkxAnimatedFloat::~hkxAnimatedFloat (deleting)
// @func 0x00856670 hkxEdgeSelectionChannel::~hkxEdgeSelectionChannel (deleting)
// @func 0x0085AD5C hkxTriangleSelectionChannel::~hkxTriangleSelectionChannel (deleting)
// @func 0x0085B684 hkxVertexFloatDataChannel::~hkxVertexFloatDataChannel (deleting)
// @func 0x0085B940 hkxVertexIntDataChannel::~hkxVertexIntDataChannel (deleting)
// @func 0x0085BBFC hkxVertexSelectionChannel::~hkxVertexSelectionChannel (deleting)
void destroyAndFreeHkxWordArrayObject(void* obj) { destroyAndFreeImage<OwnedArrayImage<std::uint32_t, 8>>(obj); }

// @func 0x00855428 hkxAnimatedQuaternion::~hkxAnimatedQuaternion
// @func 0x00855710 hkxAnimatedVector::~hkxAnimatedVector
// @func 0x0085BFA0 hkxVertexVectorDataChannel::~hkxVertexVectorDataChannel
void destroyHkxVectorArrayObject(void* obj) { destroyImage<OwnedArrayImage<Vector4, 8>>(obj); }

// @func 0x00855340 hkxAnimatedQuaternion::~hkxAnimatedQuaternion (deleting)
// @func 0x00855628 hkxAnimatedVector::~hkxAnimatedVector (deleting)
// @func 0x0085BEB8 hkxVertexVectorDataChannel::~hkxVertexVectorDataChannel (deleting)
void destroyAndFreeHkxVectorArrayObject(void* obj) { destroyAndFreeImage<OwnedArrayImage<Vector4, 8>>(obj); }

// hkxEnum: its items (a value and a name each).
namespace {
struct EnumItemImage {
    std::int32_t value;
    StringPtr name;
};
struct EnumImage {
    ObjectHeader header;
    Array<EnumItemImage> items;   // +0x08
};
// hkxSparselyAnimatedString: the strings and the times they start at.
struct SparselyAnimatedStringImage {
    ObjectHeader header;
    Array<StringPtr> strings;     // +0x08
    Array<float> times;           // +0x14
};
} // namespace
// @func 0x00859A80 hkxEnum::~hkxEnum
void destroyHkxEnum(void* obj) { destroyImage<EnumImage>(obj); }
// @func 0x00859CB8 hkxEnum::~hkxEnum (deleting)
void destroyAndFreeHkxEnum(void* obj) { destroyAndFreeImage<EnumImage>(obj); }
// @func 0x0085A2D0 hkxSparselyAnimatedString::~hkxSparselyAnimatedString
void destroySparselyAnimatedString(void* obj) { destroyImage<SparselyAnimatedStringImage>(obj); }
// @func 0x0085A418 hkxSparselyAnimatedString::~hkxSparselyAnimatedString (deleting)
void destroyAndFreeSparselyAnimatedString(void* obj) { destroyAndFreeImage<SparselyAnimatedStringImage>(obj); }

// hkxAttributeHolder: attribute groups, each a name and its attributes (a name and a
// counted value each). The node selection set and the mesh user-channel info build
// on it.
namespace {
struct AttributeImage {
    StringPtr name;
    OptionalRef value;
};
struct AttributeGroupImage {
    StringPtr name;
    Array<AttributeImage> attributes;
};
struct AttributeHolderImage {
    ObjectHeader header;
    Array<AttributeGroupImage> attributeGroups;   // +0x08
};
struct NodeSelectionSetImage : AttributeHolderImage {
    Array<OptionalRef> selectedNodes;   // +0x14
    StringPtr name;                     // +0x20
};
struct MeshUserChannelInfoImage : AttributeHolderImage {
    StringPtr name;        // +0x14
    StringPtr className;   // +0x18
};
// hkxMaterialEffect: a name, the effect type and its source data.
struct MaterialEffectImage {
    ObjectHeader header;
    StringPtr name;              // +0x08
    std::uint32_t type;          // +0x0C
    Array<std::uint8_t> data;    // +0x10
};
// hkxMaterialShader: names of the shader and its entry points, then the code.
struct MaterialShaderImage {
    ObjectHeader header;
    StringPtr name;                  // +0x08
    std::uint32_t type;              // +0x0C
    StringPtr vertexEntryName;       // +0x10
    StringPtr geomEntryName;         // +0x14
    StringPtr pixelEntryName;        // +0x18
    Array<std::uint8_t> data;        // +0x1C
};
// hkxTextureFile: file name, texture name and original file name.
struct TextureFileImage {
    ObjectHeader header;
    StringPtr filename;           // +0x08
    StringPtr name;               // +0x0C
    StringPtr originalFilename;   // +0x10
};
// hkxTextureInplace: the image bytes, their name and original file name.
struct TextureInplaceImage {
    ObjectHeader header;
    char fileType[4];             // +0x08
    Array<std::uint8_t> data;     // +0x0C
    StringPtr name;               // +0x18
    StringPtr originalFilename;   // +0x1C
};
// hkxSkinBinding: the mesh, the bound node names and their bind poses.
struct SkinBindingImage {
    ObjectHeader header;
    OptionalRef mesh;                 // +0x08
    Array<StringPtr> nodeNames;       // +0x0C
    Array<Matrix4> bindPose;          // +0x18
    // (initSkinTransform follows: plain data)
};
} // namespace
// @func 0x0085EA28 hkxAttributeHolder::~hkxAttributeHolder
// @func 0x0085E608 hkxAttributeHolder::~hkxAttributeHolder (out-of-line base copy)
void destroyAttributeHolder(void* obj) { destroyImage<AttributeHolderImage>(obj); }
// @func 0x0085E7F8 hkxAttributeHolder::~hkxAttributeHolder (deleting)
void destroyAndFreeAttributeHolder(void* obj) { destroyAndFreeImage<AttributeHolderImage>(obj); }
// @func 0x008588F8 hkxNodeSelectionSet::~hkxNodeSelectionSet
void destroyNodeSelectionSet(void* obj) { destroyImage<NodeSelectionSetImage>(obj); }
// @func 0x00858A28 hkxNodeSelectionSet::~hkxNodeSelectionSet (deleting)
void destroyAndFreeNodeSelectionSet(void* obj) { destroyAndFreeImage<NodeSelectionSetImage>(obj); }
// @func 0x00857C94 hkxMesh::UserChannelInfo::~UserChannelInfo
void destroyMeshUserChannelInfo(void* obj) { destroyImage<MeshUserChannelInfoImage>(obj); }
// @func 0x00857F10 hkxMesh::UserChannelInfo::~UserChannelInfo (deleting)
void destroyAndFreeMeshUserChannelInfo(void* obj) { destroyAndFreeImage<MeshUserChannelInfoImage>(obj); }
// @func 0x008570A0 hkxMaterialEffect::~hkxMaterialEffect
void destroyMaterialEffect(void* obj) { destroyImage<MaterialEffectImage>(obj); }
// @func 0x0085714C hkxMaterialEffect::~hkxMaterialEffect (deleting)
void destroyAndFreeMaterialEffect(void* obj) { destroyAndFreeImage<MaterialEffectImage>(obj); }
// @func 0x00857750 hkxMaterialShader::~hkxMaterialShader
void destroyMaterialShader(void* obj) { destroyImage<MaterialShaderImage>(obj); }
// @func 0x0085782C hkxMaterialShader::~hkxMaterialShader (deleting)
void destroyAndFreeMaterialShader(void* obj) { destroyAndFreeImage<MaterialShaderImage>(obj); }
// @func 0x0085A704 hkxTextureFile::~hkxTextureFile
void destroyTextureFile(void* obj) { destroyImage<TextureFileImage>(obj); }
// @func 0x0085A650 hkxTextureFile::~hkxTextureFile (deleting)
void destroyAndFreeTextureFile(void* obj) { destroyAndFreeImage<TextureFileImage>(obj); }
// @func 0x0085A944 hkxTextureInplace::~hkxTextureInplace
void destroyTextureInplace(void* obj) { destroyImage<TextureInplaceImage>(obj); }
// @func 0x0085AA04 hkxTextureInplace::~hkxTextureInplace (deleting)
void destroyAndFreeTextureInplace(void* obj) { destroyAndFreeImage<TextureInplaceImage>(obj); }
// @func 0x00858F98 hkxSkinBinding::~hkxSkinBinding
void destroySkinBinding(void* obj) { destroyImage<SkinBindingImage>(obj); }
// @func 0x00859100 hkxSkinBinding::~hkxSkinBinding (deleting)
void destroyAndFreeSkinBinding(void* obj) { destroyAndFreeImage<SkinBindingImage>(obj); }

// hkxMeshSection: vertex buffer, index buffers, material and user channels.
namespace {
struct MeshSectionImage {
    ObjectHeader header;
    OptionalRef vertexBuffer;            // +0x08
    Array<OptionalRef> indexBuffers;     // +0x0C
    OptionalRef material;                // +0x18
    Array<OptionalRef> userChannels;     // +0x1C
};
// hkpShapeInfo: the shape, then its child shape names and transforms.
struct ShapeInfoImage {
    ObjectHeader header;
    OptionalRef shape;                   // +0x08
    bool isHierarchicalCompound;         // +0x0C
    bool hkdShapesCollected;
    Array<StringPtr> childShapeNames;    // +0x10
    Array<Matrix4> childTransforms;      // +0x1C
};
// A list of counted references released explicitly (front to back) by the owner's
// destructor body; the storage goes with the member.
struct ReferenceList : Array<const ReferencedObject*> {
    void releaseAll()
    {
        for (int i = 0; i < size(); ++i) {
            if ((*this)[i])
                (*this)[i]->removeReference();
        }
    }
};
// hkpPhysicsData: the world construction info and the physics systems.
struct PhysicsDataImage {
    ObjectHeader header;
    const ReferencedObject* worldCinfo;   // +0x08
    ReferenceList systems;                // +0x0C
    ~PhysicsDataImage()
    {
        if (worldCinfo)
            worldCinfo->removeReference();
        systems.releaseAll();
    }
};
// hkpPhysicsSystem: bodies, constraints, actions and phantoms (released in the
// order bodies, phantoms, constraints, actions), then its name.
struct PhysicsSystemImage {
    ObjectHeader header;
    ReferenceList rigidBodies;   // +0x08
    ReferenceList constraints;   // +0x14
    ReferenceList actions;       // +0x20
    ReferenceList phantoms;      // +0x2C
    StringPtr name;              // +0x38
    ~PhysicsSystemImage()
    {
        rigidBodies.releaseAll();
        phantoms.releaseAll();
        constraints.releaseAll();
        actions.releaseAll();
    }
};
} // namespace
// @func 0x00858150 hkxMeshSection::~hkxMeshSection
void destroyMeshSection(void* obj) { destroyImage<MeshSectionImage>(obj); }
// @func 0x00858358 hkxMeshSection::~hkxMeshSection (deleting)
void destroyAndFreeMeshSection(void* obj) { destroyAndFreeImage<MeshSectionImage>(obj); }
// @func 0x0087F9E0 hkpShapeInfo::~hkpShapeInfo
void destroyShapeInfo(void* obj) { destroyImage<ShapeInfoImage>(obj); }
// @func 0x0087FB48 hkpShapeInfo::~hkpShapeInfo (deleting)
void destroyAndFreeShapeInfo(void* obj) { destroyAndFreeImage<ShapeInfoImage>(obj); }
// @func 0x009DF0A8 hkpPhysicsData::~hkpPhysicsData
void destroyPhysicsData(void* obj) { destroyImage<PhysicsDataImage>(obj); }
// @func 0x009DEF78 hkpPhysicsData::~hkpPhysicsData (deleting)
void destroyAndFreePhysicsData(void* obj) { destroyAndFreeImage<PhysicsDataImage>(obj); }
// @func 0x0092CC88 hkpPhysicsSystem::~hkpPhysicsSystem
void destroyPhysicsSystem(void* obj) { destroyImage<PhysicsSystemImage>(obj); }
// @func 0x0092C960 hkpPhysicsSystem::~hkpPhysicsSystem (deleting)
void destroyAndFreePhysicsSystem(void* obj) { destroyAndFreeImage<PhysicsSystemImage>(obj); }

// @func 0x0085516C hkxAnimatedMatrix::~hkxAnimatedMatrix
void destroyHkxAnimatedMatrix(void* obj) { destroyImage<OwnedArrayImage<Matrix4, 8>>(obj); }

// @func 0x00855084 hkxAnimatedMatrix::~hkxAnimatedMatrix (deleting)
void destroyAndFreeHkxAnimatedMatrix(void* obj) { destroyAndFreeImage<OwnedArrayImage<Matrix4, 8>>(obj); }

// @func 0x00855F48 hkxBlob::~hkxBlob
void destroyHkxBlob(void* obj) { destroyImage<OwnedArrayImage<std::uint8_t, 8>>(obj); }

// @func 0x00855E64 hkxBlob::~hkxBlob (deleting)
void destroyAndFreeHkxBlob(void* obj) { destroyAndFreeImage<OwnedArrayImage<std::uint8_t, 8>>(obj); }

// --- collision agents with a partner list ------------------------------------------------

// hkpBvTreeAgent and the agents built on it (and their symmetric wrappers) own the list
// of child collision partners.
// @func 0x008B757C hkpBvTreeAgent::~hkpBvTreeAgent
// @func 0x008BA3D8 hkpSymmetricAgent<hkpBvTreeAgent>::~hkpSymmetricAgent
// @func 0x008BA594 hkpSymmetricAgentLinearCast<hkpBvTreeAgent>::~hkpSymmetricAgentLinearCast
// @func 0x008BF938 hkpMoppAgent::~hkpMoppAgent
// @func 0x008BF4D8 hkpSymmetricAgent<hkpMoppAgent>::~hkpSymmetricAgent
// @func 0x008BFEC0 hkpSymmetricAgentLinearCast<hkpMoppAgent>::~hkpSymmetricAgentLinearCast
// @func 0x008B5F0C hkpBvCompressedMeshAgent::~hkpBvCompressedMeshAgent
// @func 0x008B5D50 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::~hkpSymmetricAgent
// @func 0x008B6700 hkpSymmetricAgentLinearCast<hkpBvCompressedMeshAgent>::~hkpSymmetricAgentLinearCast
void destroyBvTreeAgent(void* obj) { destroyImage<OwnedArrayImage<BvTreeCollisionPartner, 0xC>>(obj); }

// @func 0x008B7744 hkpBvTreeAgent::~hkpBvTreeAgent (deleting)
// @func 0x008B763C hkpSymmetricAgent<hkpBvTreeAgent>::~hkpSymmetricAgent (deleting)
// @func 0x008BA498 hkpSymmetricAgentLinearCast<hkpBvTreeAgent>::~hkpSymmetricAgentLinearCast (deleting)
// @func 0x008BF83C hkpMoppAgent::~hkpMoppAgent (deleting)
// @func 0x008BF734 hkpSymmetricAgent<hkpMoppAgent>::~hkpSymmetricAgent (deleting)
// @func 0x008BF9EC hkpSymmetricAgentLinearCast<hkpMoppAgent>::~hkpSymmetricAgentLinearCast (deleting)
// @func 0x008B5E10 hkpBvCompressedMeshAgent::~hkpBvCompressedMeshAgent (deleting)
// @func 0x008B5FC0 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::~hkpSymmetricAgent (deleting)
// @func 0x008B60C8 hkpSymmetricAgentLinearCast<hkpBvCompressedMeshAgent>::~hkpSymmetricAgentLinearCast (deleting)
void destroyAndFreeBvTreeAgent(void* obj) { destroyAndFreeImage<OwnedArrayImage<BvTreeCollisionPartner, 0xC>>(obj); }

// hkpHeightFieldAgent owns the contact point ids of its sphere-rep contacts.
// @func 0x0085FFC4 hkpHeightFieldAgent::~hkpHeightFieldAgent
// @func 0x00860EA8 hkpSymmetricAgent<hkpHeightFieldAgent>::~hkpSymmetricAgent
// @func 0x00861044 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::~hkpSymmetricAgentLinearCast
void destroyHeightFieldAgent(void* obj) { destroyImage<OwnedArrayImage<ContactPointIdValue, 0xC>>(obj); }

// @func 0x0085FED8 hkpHeightFieldAgent::~hkpHeightFieldAgent (deleting)
// @func 0x0085F790 hkpSymmetricAgent<hkpHeightFieldAgent>::~hkpSymmetricAgent (deleting)
// @func 0x00860F58 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::~hkpSymmetricAgentLinearCast (deleting)
void destroyAndFreeHeightFieldAgent(void* obj) { destroyAndFreeImage<OwnedArrayImage<ContactPointIdValue, 0xC>>(obj); }

// --- shapes wrapping a child shape -------------------------------------------------------

// @func 0x00898F0C hkpConvexTransformShapeBase::~hkpConvexTransformShapeBase
// @func 0x0089AC04 hkpConvexTransformShape::~hkpConvexTransformShape
// @func 0x0089C490 hkpConvexTranslateShape::~hkpConvexTranslateShape
// @func 0x008B2630 hkpTriSampledHeightFieldBvTreeShape::~hkpTriSampledHeightFieldBvTreeShape
void destroyConvexWrapperShape(void* obj) { destroyImage<ConvexWrapperShapeImage>(obj); }

// @func 0x00899004 hkpConvexTransformShapeBase::~hkpConvexTransformShapeBase (deleting)
// @func 0x0089AB48 hkpConvexTransformShape::~hkpConvexTransformShape (deleting)
// @func 0x0089C3D4 hkpConvexTranslateShape::~hkpConvexTranslateShape (deleting)
// @func 0x008B26B0 hkpTriSampledHeightFieldBvTreeShape::~hkpTriSampledHeightFieldBvTreeShape (deleting)
void destroyAndFreeConvexWrapperShape(void* obj) { destroyAndFreeImage<ConvexWrapperShapeImage>(obj); }

// @func 0x008B4BA0 hkpTransformShape::~hkpTransformShape
void destroyTransformShape(void* obj) { destroyImage<TransformShapeImage>(obj); }

// @func 0x008B4F58 hkpTransformShape::~hkpTransformShape (deleting)
void destroyAndFreeTransformShape(void* obj) { destroyAndFreeImage<TransformShapeImage>(obj); }

// @func 0x008B440C hkpBvShape::~hkpBvShape
void destroyBvShape(void* obj) { destroyImage<BvShapeImage>(obj); }

// @func 0x008B449C hkpBvShape::~hkpBvShape (deleting)
void destroyAndFreeBvShape(void* obj) { destroyAndFreeImage<BvShapeImage>(obj); }

// @func 0x00898760 hkpMoppBvTreeShape::~hkpMoppBvTreeShape
void destroyMoppBvTreeShape(void* obj) { destroyImage<MoppBvTreeShapeImage>(obj); }

// @func 0x00898698 hkpMoppBvTreeShape::~hkpMoppBvTreeShape (deleting)
void destroyAndFreeMoppBvTreeShape(void* obj) { destroyAndFreeImage<MoppBvTreeShapeImage>(obj); }

// @func 0x008985A4 hkMoppBvTreeShapeBase::~hkMoppBvTreeShapeBase (deleting)
void destroyAndFreeMoppBvTreeShapeBase(void* obj) { destroyAndFreeImage<MoppBvTreeShapeBaseImage>(obj); }

// @func 0x008A31F0 hkpConvexPieceMeshShape::~hkpConvexPieceMeshShape
void destroyConvexPieceMeshShape(void* obj) { destroyImage<ConvexPieceMeshShapeImage>(obj); }

// @func 0x008A3628 hkpConvexPieceMeshShape::~hkpConvexPieceMeshShape (deleting)
void destroyAndFreeConvexPieceMeshShape(void* obj) { destroyAndFreeImage<ConvexPieceMeshShapeImage>(obj); }

// The container interface on its own: the child shape, then the 8-byte object itself.
// @func 0x0088CC5C hkpSingleShapeContainer::~hkpSingleShapeContainer (deleting)
void destroyAndFreeSingleShapeContainer(void* obj)
{
    static_cast<SingleShapeContainerImage*>(obj)->~SingleShapeContainerImage();
    MemoryRouter::getInstance().heap().blockFree(obj, 8);
}

// --- further single-purpose teardowns (members named by offset) ----------------------

// Owns: optional reference at 0x8.
namespace {
struct DefaultClassWrapperImage {
    ObjectHeader header;
    OptionalRef field_8;
};
} // namespace
// @func 0x008081B8 hkDefaultClassWrapper::~hkDefaultClassWrapper
void destroyDefaultClassWrapper(void* obj) { destroyImage<DefaultClassWrapperImage>(obj); }
// @func 0x00808230 hkDefaultClassWrapper::~hkDefaultClassWrapper (deleting)
void destroyAndFreeDefaultClassWrapper(void* obj) { destroyAndFreeImage<DefaultClassWrapperImage>(obj); }

// Owns: counted reference at 0x8.
namespace {
struct IArchiveImage {
    ObjectHeader header;
    RequiredRef field_8;
};
} // namespace
// @func 0x00A7E79C hkIArchive::~hkIArchive
void destroyIArchive(void* obj) { destroyImage<IArchiveImage>(obj); }
// @func 0x007DED50 hkOArchive::~hkOArchive (deleting)
// @func 0x00A7E704 hkIArchive::~hkIArchive (deleting)
// @func 0x00A7E90C hkIstream::~hkIstream (deleting)
void destroyAndFreeIArchive(void* obj) { destroyAndFreeImage<IArchiveImage>(obj); }

// Owns: array of 1-byte elements at 0x18C.
namespace {
struct MemoryMeshVertexBufferImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18C - 0x8];
    Array<std::uint8_t> field_18C;
};
} // namespace
// @func 0x00A09914 hkMemoryMeshVertexBuffer::~hkMemoryMeshVertexBuffer
void destroyMemoryMeshVertexBuffer(void* obj) { destroyImage<MemoryMeshVertexBufferImage>(obj); }
// @func 0x00A09828 hkMemoryMeshVertexBuffer::~hkMemoryMeshVertexBuffer (deleting)
void destroyAndFreeMemoryMeshVertexBuffer(void* obj) { destroyAndFreeImage<MemoryMeshVertexBufferImage>(obj); }

// Owns: array of 1-byte elements at 0x14, counted reference at 0x20.
namespace {
struct ParserBufferImage {
    ObjectHeader header;
    std::uint8_t pad8[0x14 - 0x8];
    Array<std::uint8_t> field_14;
    RequiredRef field_20;
};
} // namespace
// @func 0x0084B2A4 hkParserBuffer::~hkParserBuffer
void destroyParserBuffer(void* obj) { destroyImage<ParserBufferImage>(obj); }
// @func 0x0084B350 hkParserBuffer::~hkParserBuffer (deleting)
void destroyAndFreeParserBuffer(void* obj) { destroyAndFreeImage<ParserBufferImage>(obj); }

// Owns: array of 4-byte elements at 0x8.
namespace {
struct AnimationPreviewColorContainerImage {
    ObjectHeader header;
    Array<std::uint32_t> field_8;
};
} // namespace
// @func 0x00A64BD8 hkaAnimationPreviewColorContainer::~hkaAnimationPreviewColorContainer
void destroyAnimationPreviewColorContainer(void* obj) { destroyImage<AnimationPreviewColorContainerImage>(obj); }
// @func 0x00A64AF0 hkaAnimationPreviewColorContainer::~hkaAnimationPreviewColorContainer (deleting)
void destroyAndFreeAnimationPreviewColorContainer(void* obj) { destroyAndFreeImage<AnimationPreviewColorContainerImage>(obj); }

// Owns: array of 16-byte elements at 0x34.
namespace {
struct DefaultAnimatedReferenceFrameImage {
    ObjectHeader header;
    std::uint8_t pad8[0x34 - 0x8];
    Array<Vector4> field_34;
};
} // namespace
// @func 0x00A43FEC hkaDefaultAnimatedReferenceFrame::~hkaDefaultAnimatedReferenceFrame
void destroyDefaultAnimatedReferenceFrame(void* obj) { destroyImage<DefaultAnimatedReferenceFrameImage>(obj); }
// @func 0x00A440A8 hkaDefaultAnimatedReferenceFrame::~hkaDefaultAnimatedReferenceFrame (deleting)
void destroyAndFreeDefaultAnimatedReferenceFrame(void* obj) { destroyAndFreeImage<DefaultAnimatedReferenceFrameImage>(obj); }

// Owns: counted reference at 0x8, array of 2-byte elements at 0xC, array of 2-byte elements at 0x18, array of 2-byte elements at 0x24.
namespace {
struct DefaultAnimationControlMapperDataImage {
    ObjectHeader header;
    RequiredRef field_8;
    Array<std::uint16_t> field_C;
    Array<std::uint16_t> field_18;
    Array<std::uint16_t> field_24;
};
} // namespace
// @func 0x00A4CB08 hkaDefaultAnimationControlMapperData::~hkaDefaultAnimationControlMapperData
void destroyDefaultAnimationControlMapperData(void* obj) { destroyImage<DefaultAnimationControlMapperDataImage>(obj); }

// Owns: array of 32-byte elements at 0x18.
namespace {
struct BallSocketChainDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    Array<Record<32>> field_18;
};
} // namespace
// @func 0x00911D4C hkpBallSocketChainData::~hkpBallSocketChainData
void destroyBallSocketChainData(void* obj) { destroyImage<BallSocketChainDataImage>(obj); }
// @func 0x00911C3C hkpBallSocketChainData::~hkpBallSocketChainData (deleting)
void destroyAndFreeBallSocketChainData(void* obj) { destroyAndFreeImage<BallSocketChainDataImage>(obj); }

// Owns: optional reference at 0x10.
namespace {
struct BreakableMaterialImage {
    ObjectHeader header;
    std::uint8_t pad8[0x10 - 0x8];
    OptionalRef field_10;
};
} // namespace
// @func 0x00982CC4 hkpBreakableMaterial::~hkpBreakableMaterial
// @func 0x0091A020 hkpSimpleBreakableMaterial::~hkpSimpleBreakableMaterial
void destroyBreakableMaterial(void* obj) { destroyImage<BreakableMaterialImage>(obj); }
// @func 0x00982D28 hkpBreakableMaterial::~hkpBreakableMaterial (deleting)
// @func 0x0091A16C hkpSimpleBreakableMaterial::~hkpSimpleBreakableMaterial (deleting)
void destroyAndFreeBreakableMaterial(void* obj) { destroyAndFreeImage<BreakableMaterialImage>(obj); }

// Owns: optional reference at 0x8, optional reference at 0xC.
namespace {
struct BreakableShapeImage {
    ObjectHeader header;
    OptionalRef field_8;
    OptionalRef field_C;
};
} // namespace
// @func 0x00901414 hkpBreakableShape::~hkpBreakableShape
void destroyBreakableShape(void* obj) { destroyImage<BreakableShapeImage>(obj); }
// @func 0x009014A0 hkpBreakableShape::~hkpBreakableShape (deleting)
void destroyAndFreeBreakableShape(void* obj) { destroyAndFreeImage<BreakableShapeImage>(obj); }

// Owns: array of 4-byte elements at 0x8, array of 4-byte elements at 0x14, array of 4-byte elements at 0x20.
namespace {
struct ConvexPieceStreamDataImage {
    ObjectHeader header;
    Array<std::uint32_t> field_8;
    Array<std::uint32_t> field_14;
    Array<std::uint32_t> field_20;
};
} // namespace
// @func 0x0099CDD0 hkpConvexPieceStreamData::~hkpConvexPieceStreamData
void destroyConvexPieceStreamData(void* obj) { destroyImage<ConvexPieceStreamDataImage>(obj); }

// Owns: array of 2-byte elements at 0x8, array of 1-byte elements at 0x14.
namespace {
struct ConvexVerticesConnectivityImage {
    ObjectHeader header;
    Array<std::uint16_t> field_8;
    Array<std::uint8_t> field_14;
};
} // namespace
// @func 0x0089C514 hkpConvexVerticesConnectivity::~hkpConvexVerticesConnectivity
void destroyConvexVerticesConnectivity(void* obj) { destroyImage<ConvexVerticesConnectivityImage>(obj); }
// @func 0x0089C618 hkpConvexVerticesConnectivity::~hkpConvexVerticesConnectivity (deleting)
void destroyAndFreeConvexVerticesConnectivity(void* obj) { destroyAndFreeImage<ConvexVerticesConnectivityImage>(obj); }

// Owns: array of 48-byte elements at 0x40, array of 16-byte elements at 0x54, optional reference at 0x60.
namespace {
struct ConvexVerticesShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x40 - 0x8];
    Array<Record<48>> field_40;
    std::uint8_t pad4C[0x54 - 0x4C];
    Array<Vector4> field_54;
    OptionalRef field_60;
};
} // namespace
// @func 0x0089E238 hkpConvexVerticesShape::~hkpConvexVerticesShape
void destroyConvexVerticesShape(void* obj) { destroyImage<ConvexVerticesShapeImage>(obj); }
// @func 0x0089E374 hkpConvexVerticesShape::~hkpConvexVerticesShape (deleting)
void destroyAndFreeConvexVerticesShape(void* obj) { destroyAndFreeImage<ConvexVerticesShapeImage>(obj); }

// Owns: array of 12-byte elements at 0x14, array of 16-byte elements at 0x20, array of 12-byte elements at 0x2C.
namespace {
struct EndOfStepCallbackUtilImage {
    ObjectHeader header;
    std::uint8_t pad8[0x14 - 0x8];
    Array<Record<12>> field_14;
    Array<Vector4> field_20;
    Array<Record<12>> field_2C;
};
} // namespace
// @func 0x0097C538 hkpEndOfStepCallbackUtil::~hkpEndOfStepCallbackUtil
void destroyEndOfStepCallbackUtil(void* obj) { destroyImage<EndOfStepCallbackUtilImage>(obj); }
// @func 0x0097BC44 hkpEndOfStepCallbackUtil::~hkpEndOfStepCallbackUtil (deleting)
void destroyAndFreeEndOfStepCallbackUtil(void* obj) { destroyAndFreeImage<EndOfStepCallbackUtilImage>(obj); }

// hkpCollisionCallbackUtil: world extension header, constraint listener interface, then
// the embedded hkpEndOfStepCallbackUtil at 0x18.
namespace {
struct CollisionCallbackUtilImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    EndOfStepCallbackUtilImage endOfStepCallbackUtil;
};
} // namespace
// @func 0x0097B7F8 hkpCollisionCallbackUtil::~hkpCollisionCallbackUtil
void destroyCollisionCallbackUtil(void* obj) { destroyImage<CollisionCallbackUtilImage>(obj); }
// @func 0x0097B9C8 hkpCollisionCallbackUtil::~hkpCollisionCallbackUtil (deleting)
void destroyAndFreeCollisionCallbackUtil(void* obj) { destroyAndFreeImage<CollisionCallbackUtilImage>(obj); }

// Owns: array of 56-byte elements at 0x34, array of 2-byte elements at 0x40.
namespace {
struct FastMeshShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x34 - 0x8];
    Array<Record<56>> field_34;
    Array<std::uint16_t> field_40;
};
} // namespace
// @func 0x008A4450 hkpFastMeshShape::~hkpFastMeshShape
// @func 0x008A53C0 hkpMeshShape::~hkpMeshShape
void destroyFastMeshShape(void* obj) { destroyImage<FastMeshShapeImage>(obj); }
// @func 0x008A5250 hkpMeshShape::~hkpMeshShape (deleting)
// @func 0x008A4580 hkpFastMeshShape::~hkpFastMeshShape (deleting)
void destroyAndFreeFastMeshShape(void* obj) { destroyAndFreeImage<FastMeshShapeImage>(obj); }

// Owns: counted reference at 0x118.
namespace {
struct KeyframedRigidMotionImage {
    ObjectHeader header;
    std::uint8_t pad8[0x118 - 0x8];
    RequiredRef field_118;
};
} // namespace
// @func 0x00924128 hkpKeyframedRigidMotion::~hkpKeyframedRigidMotion
// @func 0x0092418C hkpKeyframedRigidMotion::~hkpKeyframedRigidMotion (base object copy)
void destroyKeyframedRigidMotion(void* obj) { destroyImage<KeyframedRigidMotionImage>(obj); }
// @func 0x009241F0 hkpKeyframedRigidMotion::~hkpKeyframedRigidMotion (deleting)
void destroyAndFreeKeyframedRigidMotion(void* obj) { destroyAndFreeImage<KeyframedRigidMotionImage>(obj); }

// Owns: counted reference at 0xC0.
namespace {
struct LimitedHingeConstraintDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0xC0 - 0x8];
    RequiredRef field_C0;
};
} // namespace
// @func 0x0090D12C hkpLimitedHingeConstraintData::~hkpLimitedHingeConstraintData
void destroyLimitedHingeConstraintData(void* obj) { destroyImage<LimitedHingeConstraintDataImage>(obj); }
// @func 0x0090D08C hkpLimitedHingeConstraintData::~hkpLimitedHingeConstraintData (deleting)
void destroyAndFreeLimitedHingeConstraintData(void* obj) { destroyAndFreeImage<LimitedHingeConstraintDataImage>(obj); }

// Owns: array of 16-byte elements at 0x20, array of 4-byte elements at 0x2C.
namespace {
struct LinearParametricCurveImage {
    ObjectHeader header;
    std::uint8_t pad8[0x20 - 0x8];
    Array<Vector4> field_20;
    Array<std::uint32_t> field_2C;
};
} // namespace
// @func 0x0090D448 hkpLinearParametricCurve::~hkpLinearParametricCurve
void destroyLinearParametricCurve(void* obj) { destroyImage<LinearParametricCurveImage>(obj); }
// @func 0x0090DDA0 hkpLinearParametricCurve::~hkpLinearParametricCurve (deleting)
void destroyAndFreeLinearParametricCurve(void* obj) { destroyAndFreeImage<LinearParametricCurveImage>(obj); }

// Owns: counted reference at 0xC.
namespace {
struct MalleableConstraintDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0xC - 0x8];
    RequiredRef field_C;
};
} // namespace
// @func 0x00915A4C hkpMalleableConstraintData::~hkpMalleableConstraintData (deleting)
void destroyAndFreeMalleableConstraintData(void* obj) { destroyAndFreeImage<MalleableConstraintDataImage>(obj); }

// Owns: array of 1-byte elements at 0x20.
namespace {
struct MoppCodeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x20 - 0x8];
    Array<std::uint8_t> field_20;
};
} // namespace
// @func 0x0099D1BC hkpMoppCode::~hkpMoppCode
void destroyMoppCode(void* obj) { destroyImage<MoppCodeImage>(obj); }
// @func 0x0099D258 hkpMoppCode::~hkpMoppCode (deleting)
void destroyAndFreeMoppCode(void* obj) { destroyAndFreeImage<MoppCodeImage>(obj); }

// Owns: counted reference at 0x18.
namespace {
struct PointToPathConstraintDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    RequiredRef field_18;
};
} // namespace
// @func 0x0090F340 hkpPointToPathConstraintData::~hkpPointToPathConstraintData
void destroyPointToPathConstraintData(void* obj) { destroyImage<PointToPathConstraintDataImage>(obj); }
// @func 0x00910CF4 hkpBreakableConstraintData::~hkpBreakableConstraintData (deleting)
// @func 0x0090F2A0 hkpPointToPathConstraintData::~hkpPointToPathConstraintData (deleting)
void destroyAndFreePointToPathConstraintData(void* obj) { destroyAndFreeImage<PointToPathConstraintDataImage>(obj); }

// Owns: counted reference at 0xAC.
namespace {
struct PrismaticConstraintDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0xAC - 0x8];
    RequiredRef field_AC;
};
} // namespace
// @func 0x0090F8F8 hkpPrismaticConstraintData::~hkpPrismaticConstraintData
void destroyPrismaticConstraintData(void* obj) { destroyImage<PrismaticConstraintDataImage>(obj); }
// @func 0x0090F858 hkpPrismaticConstraintData::~hkpPrismaticConstraintData (deleting)
void destroyAndFreePrismaticConstraintData(void* obj) { destroyAndFreeImage<PrismaticConstraintDataImage>(obj); }

// Owns: optional reference at 0xF0, optional reference at 0xF4, optional reference at 0xF8.
namespace {
struct RagdollConstraintDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0xF0 - 0x8];
    OptionalRef field_F0;
    OptionalRef field_F4;
    OptionalRef field_F8;
};
} // namespace
// @func 0x009100AC hkpRagdollConstraintData::~hkpRagdollConstraintData
void destroyRagdollConstraintData(void* obj) { destroyImage<RagdollConstraintDataImage>(obj); }
// @func 0x0090FFD0 hkpRagdollConstraintData::~hkpRagdollConstraintData (deleting)
void destroyAndFreeRagdollConstraintData(void* obj) { destroyAndFreeImage<RagdollConstraintDataImage>(obj); }

// Owns: array of 4-byte elements at 0xC.
namespace {
struct RemoveTerminalsMoppModifierImage {
    ObjectHeader header;
    std::uint8_t pad8[0xC - 0x8];
    Array<std::uint32_t> field_C;
};
} // namespace
// @func 0x00898A64 hkpRemoveTerminalsMoppModifier::~hkpRemoveTerminalsMoppModifier
void destroyRemoveTerminalsMoppModifier(void* obj) { destroyImage<RemoveTerminalsMoppModifierImage>(obj); }
// @func 0x00898958 hkpRemoveTerminalsMoppModifier::~hkpRemoveTerminalsMoppModifier (deleting)
void destroyAndFreeRemoveTerminalsMoppModifier(void* obj) { destroyAndFreeImage<RemoveTerminalsMoppModifierImage>(obj); }

// Owns: array of 12-byte elements at 0xC.
namespace {
struct StaticCompoundAgentImage {
    ObjectHeader header;
    std::uint8_t pad8[0xC - 0x8];
    Array<Record<12>> field_C;
};
} // namespace
// @func 0x008BFF80 hkpStaticCompoundAgent::~hkpStaticCompoundAgent
void destroyStaticCompoundAgent(void* obj) { destroyImage<StaticCompoundAgentImage>(obj); }
// @func 0x008C0510 hkpStaticCompoundAgent::~hkpStaticCompoundAgent (deleting)
void destroyAndFreeStaticCompoundAgent(void* obj) { destroyAndFreeImage<StaticCompoundAgentImage>(obj); }

// Owns: array of 48-byte elements at 0x18.
namespace {
struct StiffSpringChainDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    Array<Record<48>> field_18;
};
} // namespace
// @func 0x00913BA4 hkpStiffSpringChainData::~hkpStiffSpringChainData
void destroyStiffSpringChainData(void* obj) { destroyImage<StiffSpringChainDataImage>(obj); }
// @func 0x00913C64 hkpStiffSpringChainData::~hkpStiffSpringChainData (deleting)
void destroyAndFreeStiffSpringChainData(void* obj) { destroyAndFreeImage<StiffSpringChainDataImage>(obj); }

// Owns: array of 4-byte elements at 0x30.
namespace {
struct BvTreeStreamAgentImage {
    ObjectHeader header;
    std::uint8_t pad8[0x30 - 0x8];
    Array<std::uint32_t> field_30;
};
} // namespace
// @func 0x008C22D4 hkpSymmetricAgentLinearCast<hkpBvTreeStreamAgent>::~hkpSymmetricAgentLinearCast
// @func 0x008C1EE4 hkpBvTreeStreamAgent::~hkpBvTreeStreamAgent
// @func 0x008C237C hkpSymmetricAgent<hkpBvTreeStreamAgent>::~hkpSymmetricAgent
void destroyBvTreeStreamAgent(void* obj) { destroyImage<BvTreeStreamAgentImage>(obj); }
// @func 0x008C1DF4 hkpBvTreeStreamAgent::~hkpBvTreeStreamAgent (deleting)
// @func 0x008C21E4 hkpSymmetricAgentLinearCast<hkpBvTreeStreamAgent>::~hkpSymmetricAgentLinearCast (deleting)
// @func 0x008C0F2C hkpSymmetricAgent<hkpBvTreeStreamAgent>::~hkpSymmetricAgent (deleting)
void destroyAndFreeBvTreeStreamAgent(void* obj) { destroyAndFreeImage<BvTreeStreamAgentImage>(obj); }

// Owns: array of 4-byte elements at 0x10.
namespace {
struct ListAgentImage {
    ObjectHeader header;
    std::uint8_t pad8[0x10 - 0x8];
    Array<std::uint32_t> field_10;
};
} // namespace
// @func 0x008C4098 hkpSymmetricAgentLinearCast<hkpListAgent>::~hkpSymmetricAgentLinearCast
// @func 0x008C3808 hkpListAgent::~hkpListAgent
// @func 0x008C3EF4 hkpSymmetricAgent<hkpListAgent>::~hkpSymmetricAgent
void destroyListAgent(void* obj) { destroyImage<ListAgentImage>(obj); }
// @func 0x008C3B50 hkpListAgent::~hkpListAgent (deleting)
// @func 0x008C3FA8 hkpSymmetricAgentLinearCast<hkpListAgent>::~hkpSymmetricAgentLinearCast (deleting)
// @func 0x008C3A54 hkpSymmetricAgent<hkpListAgent>::~hkpSymmetricAgent (deleting)
void destroyAndFreeListAgent(void* obj) { destroyAndFreeImage<ListAgentImage>(obj); }

// Owns: array of 8-byte elements at 0xC.
namespace {
struct ShapeCollectionAgentImage {
    ObjectHeader header;
    std::uint8_t pad8[0xC - 0x8];
    Array<Record<8>> field_C;
};
} // namespace
// @func 0x008C213C hkpSymmetricAgentLinearCast<hkpShapeCollectionAgent>::~hkpSymmetricAgentLinearCast
// @func 0x008D2FE8 hkpSymmetricAgentLinearCast<hkpMultiSphereAgent>::~hkpSymmetricAgentLinearCast
// @func 0x008C1F98 hkpSymmetricAgent<hkpShapeCollectionAgent>::~hkpSymmetricAgent
// @func 0x008C68E8 hkpShapeCollectionAgent::~hkpShapeCollectionAgent
// @func 0x008D2E44 hkpMultiSphereAgent::~hkpMultiSphereAgent
// @func 0x008D3090 hkpSymmetricAgent<hkpMultiSphereAgent>::~hkpSymmetricAgent
void destroyShapeCollectionAgent(void* obj) { destroyImage<ShapeCollectionAgentImage>(obj); }
// @func 0x008C204C hkpSymmetricAgentLinearCast<hkpShapeCollectionAgent>::~hkpSymmetricAgentLinearCast (deleting)
// @func 0x008C67F8 hkpShapeCollectionAgent::~hkpShapeCollectionAgent (deleting)
// @func 0x008D2D54 hkpMultiSphereAgent::~hkpMultiSphereAgent (deleting)
// @func 0x008D2EF8 hkpSymmetricAgentLinearCast<hkpMultiSphereAgent>::~hkpSymmetricAgentLinearCast (deleting)
// @func 0x008C1CF8 hkpSymmetricAgent<hkpShapeCollectionAgent>::~hkpSymmetricAgent (deleting)
// @func 0x008D2C58 hkpSymmetricAgent<hkpMultiSphereAgent>::~hkpSymmetricAgent (deleting)
void destroyAndFreeShapeCollectionAgent(void* obj) { destroyAndFreeImage<ShapeCollectionAgentImage>(obj); }

// Owns: counted reference at 0x18, array of 2-byte elements at 0x24.
namespace {
struct TriSampledHeightFieldCollectionImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    RequiredRef field_18;
    std::uint8_t pad1C[0x24 - 0x1C];
    Array<std::uint16_t> field_24;
};
} // namespace
// @func 0x008B3F8C hkpTriSampledHeightFieldCollection::~hkpTriSampledHeightFieldCollection
void destroyTriSampledHeightFieldCollection(void* obj) { destroyImage<TriSampledHeightFieldCollectionImage>(obj); }
// @func 0x008B4064 hkpTriSampledHeightFieldCollection::~hkpTriSampledHeightFieldCollection (deleting)
void destroyAndFreeTriSampledHeightFieldCollection(void* obj) { destroyAndFreeImage<TriSampledHeightFieldCollectionImage>(obj); }

// Owns: array of 32-byte elements at 0x10.
namespace {
struct TyremarksWheelImage {
    ObjectHeader header;
    std::uint8_t pad8[0x10 - 0x8];
    Array<Record<32>> field_10;
};
} // namespace
// @func 0x009F747C hkpTyremarksWheel::~hkpTyremarksWheel
// @func 0x008B4858 hkpMultiRayShape::~hkpMultiRayShape
void destroyTyremarksWheel(void* obj) { destroyImage<TyremarksWheelImage>(obj); }
// @func 0x008B490C hkpMultiRayShape::~hkpMultiRayShape (deleting)
void destroyAndFreeTyremarksWheel(void* obj) { destroyAndFreeImage<TyremarksWheelImage>(obj); }

// Owns: array of 8-byte elements at 0x8C, array of 1-byte elements at 0x98.
namespace {
struct VehicleDataImage {
    ObjectHeader header;
    std::uint8_t pad8[0x8C - 0x8];
    Array<Record<8>> field_8C;
    Array<std::uint8_t> field_98;
};
} // namespace
// @func 0x009EC214 hkpVehicleData::~hkpVehicleData
void destroyVehicleData(void* obj) { destroyImage<VehicleDataImage>(obj); }
// @func 0x009EC0C4 hkpVehicleData::~hkpVehicleData (deleting)
void destroyAndFreeVehicleData(void* obj) { destroyAndFreeImage<VehicleDataImage>(obj); }

// Owns: array of 12-byte elements at 0x8.
namespace {
struct VehicleDefaultBrakeImage {
    ObjectHeader header;
    Array<Record<12>> field_8;
};
} // namespace
// @func 0x009F632C hkpVehicleDefaultBrake::~hkpVehicleDefaultBrake
void destroyVehicleDefaultBrake(void* obj) { destroyImage<VehicleDefaultBrakeImage>(obj); }
// @func 0x009F61C8 hkpVehicleDefaultBrake::~hkpVehicleDefaultBrake (deleting)
void destroyAndFreeVehicleDefaultBrake(void* obj) { destroyAndFreeImage<VehicleDefaultBrakeImage>(obj); }

// Owns: array of 1-byte elements at 0x10.
namespace {
struct VehicleDefaultSteeringImage {
    ObjectHeader header;
    std::uint8_t pad8[0x10 - 0x8];
    Array<std::uint8_t> field_10;
};
} // namespace
// @func 0x009FDA30 hkpVehicleDefaultSteering::~hkpVehicleDefaultSteering (deleting)
void destroyAndFreeVehicleDefaultSteering(void* obj) { destroyAndFreeImage<VehicleDefaultSteeringImage>(obj); }

// Owns: array of 48-byte elements at 0x8, array of 12-byte elements at 0x14.
namespace {
struct VehicleDefaultSuspensionImage {
    ObjectHeader header;
    Array<Record<48>> field_8;
    Array<Record<12>> field_14;
};
} // namespace
// @func 0x009FDC78 hkpVehicleDefaultSuspension::~hkpVehicleDefaultSuspension
void destroyVehicleDefaultSuspension(void* obj) { destroyImage<VehicleDefaultSuspensionImage>(obj); }
// @func 0x009FDDA4 hkpVehicleDefaultSuspension::~hkpVehicleDefaultSuspension (deleting)
void destroyAndFreeVehicleDefaultSuspension(void* obj) { destroyAndFreeImage<VehicleDefaultSuspensionImage>(obj); }

// Owns: array of 4-byte elements at 0x1C, array of 4-byte elements at 0x28.
namespace {
struct VehicleDefaultTransmissionImage {
    ObjectHeader header;
    std::uint8_t pad8[0x1C - 0x8];
    Array<std::uint32_t> field_1C;
    Array<std::uint32_t> field_28;
};
} // namespace
// @func 0x009FE3B8 hkpVehicleDefaultTransmission::~hkpVehicleDefaultTransmission
void destroyVehicleDefaultTransmission(void* obj) { destroyImage<VehicleDefaultTransmissionImage>(obj); }
// @func 0x009FE4CC hkpVehicleDefaultTransmission::~hkpVehicleDefaultTransmission (deleting)
void destroyAndFreeVehicleDefaultTransmission(void* obj) { destroyAndFreeImage<VehicleDefaultTransmissionImage>(obj); }

// Owns: array of 2-byte elements at 0xC, array of 4-byte elements at 0x18.
namespace {
struct IndexBufferImage {
    ObjectHeader header;
    std::uint8_t pad8[0xC - 0x8];
    Array<std::uint16_t> field_C;
    Array<std::uint32_t> field_18;
};
} // namespace
// @func 0x00856AF8 hkxIndexBuffer::~hkxIndexBuffer
void destroyIndexBuffer(void* obj) { destroyImage<IndexBufferImage>(obj); }
// @func 0x00856D04 hkxIndexBuffer::~hkxIndexBuffer (deleting)
void destroyAndFreeIndexBuffer(void* obj) { destroyAndFreeImage<IndexBufferImage>(obj); }

// Owns: array of 1-byte elements at 0x8, array of 4-byte elements at 0x14.
namespace {
struct SparselyAnimatedBoolImage {
    ObjectHeader header;
    Array<std::uint8_t> field_8;
    Array<std::uint32_t> field_14;
};
} // namespace
// @func 0x008592F0 hkxSparselyAnimatedBool::~hkxSparselyAnimatedBool
void destroySparselyAnimatedBool(void* obj) { destroyImage<SparselyAnimatedBoolImage>(obj); }
// @func 0x008594D4 hkxSparselyAnimatedBool::~hkxSparselyAnimatedBool (deleting)
void destroyAndFreeSparselyAnimatedBool(void* obj) { destroyAndFreeImage<SparselyAnimatedBoolImage>(obj); }

// Owns: array of 4-byte elements at 0x8, array of 4-byte elements at 0x14, optional reference at 0x20.
namespace {
struct SparselyAnimatedEnumImage {
    ObjectHeader header;
    Array<std::uint32_t> field_8;
    Array<std::uint32_t> field_14;
    OptionalRef field_20;
};
} // namespace
// @func 0x00859944 hkxSparselyAnimatedEnum::~hkxSparselyAnimatedEnum
void destroySparselyAnimatedEnum(void* obj) { destroyImage<SparselyAnimatedEnumImage>(obj); }
// @func 0x00859EE8 hkxSparselyAnimatedEnum::~hkxSparselyAnimatedEnum (deleting)
void destroyAndFreeSparselyAnimatedEnum(void* obj) { destroyAndFreeImage<SparselyAnimatedEnumImage>(obj); }

// Owns: array of 4-byte elements at 0x8, array of 4-byte elements at 0x14.
namespace {
struct SparselyAnimatedIntImage {
    ObjectHeader header;
    Array<std::uint32_t> field_8;
    Array<std::uint32_t> field_14;
};
} // namespace
// @func 0x00859DE8 hkxSparselyAnimatedInt::~hkxSparselyAnimatedInt
void destroySparselyAnimatedInt(void* obj) { destroyImage<SparselyAnimatedIntImage>(obj); }
// @func 0x00859B70 hkxSparselyAnimatedInt::~hkxSparselyAnimatedInt (deleting)
void destroyAndFreeSparselyAnimatedInt(void* obj) { destroyAndFreeImage<SparselyAnimatedIntImage>(obj); }

// hkpListShape: hkpShapeCollection header, then the child infos (16 bytes each, the
// child shape first), each holding a reference to its shape.
namespace {
struct ListShapeChildInfo {
    RequiredRef shape;
    std::uint8_t rest[12];
};
struct ListShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    Array<ListShapeChildInfo> childInfo;
};
// hkpConvexListShape: convex header and container, then the child shape references.
struct ConvexListShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x44 - 0x8];
    Array<RequiredRef> childShapes;
};
} // namespace
// @func 0x008943C0 hkpListShape::~hkpListShape
void destroyListShape(void* obj) { destroyImage<ListShapeImage>(obj); }
// @func 0x00894278 hkpListShape::~hkpListShape (deleting)
void destroyAndFreeListShape(void* obj) { destroyAndFreeImage<ListShapeImage>(obj); }
// @func 0x008A2D88 hkpConvexListShape::~hkpConvexListShape
void destroyConvexListShape(void* obj) { destroyImage<ConvexListShapeImage>(obj); }
// @func 0x008A2C30 hkpConvexListShape::~hkpConvexListShape (deleting)
void destroyAndFreeConvexListShape(void* obj) { destroyAndFreeImage<ConvexListShapeImage>(obj); }

// hkpStorageMeshShape: hkpMeshShape's subparts and welding info, then the storage
// subparts it owns (one counted reference each).
namespace {
struct StorageMeshShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x34 - 0x8];
    Array<Record<56>> subparts;
    Array<std::uint16_t> weldingInfo;
    std::uint8_t pad4C[0x60 - 0x4C];
    Array<RequiredRef> storage;
};
// hkpSimpleMeshShape: vertices, triangles (16 bytes each) and per-triangle materials.
struct SimpleMeshShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x18 - 0x8];
    Array<Record<16>> vertices;
    Array<Record<16>> triangles;
    Array<std::uint8_t> materialIndices;
};
} // namespace
// @func 0x008A75A8 hkpStorageMeshShape::~hkpStorageMeshShape (deleting)
void destroyAndFreeStorageMeshShape(void* obj) { destroyAndFreeImage<StorageMeshShapeImage>(obj); }
// @func 0x00895164 hkpSimpleMeshShape::~hkpSimpleMeshShape (deleting)
void destroyAndFreeSimpleMeshShape(void* obj) { destroyAndFreeImage<SimpleMeshShapeImage>(obj); }

// hkpExtendedMeshShape: triangle subparts (112 bytes), shape subparts (64 bytes, each
// owning its child-shape references) and the welding info.
namespace {
struct ExtendedMeshShapesSubpartImage {
    std::uint8_t subpartHeader[0x14];
    Array<OptionalRef> childShapes;
    std::uint8_t transform[0x40 - 0x20];   // rotation + translation
};
struct ExtendedMeshShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0xB8 - 0x8];
    Array<Record<112>> trianglesSubparts;
    Array<ExtendedMeshShapesSubpartImage> shapesSubparts;
    Array<std::uint16_t> weldingInfo;
};
} // namespace
// @func 0x00891270 hkpExtendedMeshShape::~hkpExtendedMeshShape
// @func 0x00891518 hkpExtendedMeshShape::~hkpExtendedMeshShape (base object copy)
void destroyExtendedMeshShape(void* obj) { destroyImage<ExtendedMeshShapeImage>(obj); }

} // namespace hk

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
namespace {
// hkxNode: name, object, keyframes, children, annotations and user properties.
struct NodeAnnotationImage {
    float time;
    StringPtr description;
};
struct NodeImage : AttributeHolderImage {
    StringPtr name;                              // +0x14
    OptionalRef object;                          // +0x18
    Array<Matrix4> keyFrames;                    // +0x1C
    Array<OptionalRef> children;                 // +0x28
    Array<NodeAnnotationImage> annotations;      // +0x34
    StringPtr userProperties;                    // +0x40
};
// hkxMaterial: name, texture stages, colours, sub-materials, extra data, properties.
struct TextureStageImage {
    OptionalRef texture;
    std::int32_t usageHint;
    std::int32_t tcoordChannel;
};
struct MaterialPropertyImage {
    std::uint32_t key;
    std::uint32_t value;
};
struct MaterialImage : AttributeHolderImage {
    StringPtr name;                              // +0x14
    Array<TextureStageImage> stages;             // +0x18
    Vector4 diffuseColor;                        // +0x30
    Vector4 ambientColor;
    Vector4 specularColor;
    Vector4 emissiveColor;
    Array<OptionalRef> subMaterials;             // +0x70
    OptionalRef extraData;                       // +0x7C
    Array<MaterialPropertyImage> properties;     // +0x80
};
// hkxScene: names, root node and the scene's object lists.
struct SceneImage {
    ObjectHeader header;
    StringPtr modeller;                          // +0x08
    StringPtr asset;                             // +0x0C
    float sceneLength;                           // +0x10
    OptionalRef rootNode;                        // +0x14
    Array<OptionalRef> selectionSets;            // +0x18
    Array<OptionalRef> cameras;                  // +0x24
    Array<OptionalRef> lights;                   // +0x30
    Array<OptionalRef> meshes;                   // +0x3C
    Array<OptionalRef> materials;                // +0x48
    Array<OptionalRef> inplaceTextures;          // +0x54
    Array<OptionalRef> externalTextures;         // +0x60
    Array<OptionalRef> skinBindings;             // +0x6C
};
} // namespace
// @func 0x0085C298 hkxNode::~hkxNode
void destroyHkxNode(void* obj) { destroyImage<NodeImage>(obj); }
// @func 0x0085C4F0 hkxNode::~hkxNode (deleting)
void destroyAndFreeHkxNode(void* obj) { destroyAndFreeImage<NodeImage>(obj); }
// @func 0x0085CA38 hkxMaterial::~hkxMaterial
void destroyHkxMaterial(void* obj) { destroyImage<MaterialImage>(obj); }
// @func 0x0085C790 hkxMaterial::~hkxMaterial (deleting)
void destroyAndFreeHkxMaterial(void* obj) { destroyAndFreeImage<MaterialImage>(obj); }
namespace {
// hkxEnvironment: name/value variables.
struct EnvironmentVariableImage {
    StringPtr name;
    StringPtr value;
};
struct EnvironmentImage {
    ObjectHeader header;
    Array<EnvironmentVariableImage> variables;   // +0x08
};
// hkxMaterialShaderSet: the shaders.
struct MaterialShaderSetImage {
    ObjectHeader header;
    Array<OptionalRef> shaders;                  // +0x08
};
// hkxMesh: sections and user channel descriptions.
struct HkxMeshImage {
    ObjectHeader header;
    Array<OptionalRef> sections;                 // +0x08
    Array<OptionalRef> userChannelInfos;         // +0x14
};
// hkxVertexBuffer: the vertex data channels and the vertex description.
struct VertexBufferImage {
    ObjectHeader header;
    Array<Record<16>> vectorData;                // +0x08
    Array<float> floatData;                      // +0x14
    Array<std::uint32_t> uint32Data;             // +0x20
    Array<std::uint16_t> uint16Data;             // +0x2C
    Array<std::uint8_t> uint8Data;               // +0x38
    std::uint32_t numVertsAndStrides[6];         // +0x44
    Array<Record<16>> vertexDescDecls;           // +0x5C
};
} // namespace
// @func 0x0085C198 hkxEnvironment::~hkxEnvironment
void destroyHkxEnvironment(void* obj) { destroyImage<EnvironmentImage>(obj); }
// @func 0x0085C060 hkxEnvironment::~hkxEnvironment (deleting)
void destroyAndFreeHkxEnvironment(void* obj) { destroyAndFreeImage<EnvironmentImage>(obj); }
// @func 0x0085CCB8 hkxMaterialShaderSet::~hkxMaterialShaderSet
void destroyMaterialShaderSet(void* obj) { destroyImage<MaterialShaderSetImage>(obj); }
// @func 0x0085CDD0 hkxMaterialShaderSet::~hkxMaterialShaderSet (deleting)
void destroyAndFreeMaterialShaderSet(void* obj) { destroyAndFreeImage<MaterialShaderSetImage>(obj); }
// @func 0x0085D148 hkxMesh::~hkxMesh
void destroyHkxMesh(void* obj) { destroyImage<HkxMeshImage>(obj); }
// @func 0x0085CF40 hkxMesh::~hkxMesh (deleting)
void destroyAndFreeHkxMesh(void* obj) { destroyAndFreeImage<HkxMeshImage>(obj); }
// @func 0x0085D350 hkxVertexBuffer::~hkxVertexBuffer
void destroyHkxVertexBuffer(void* obj) { destroyImage<VertexBufferImage>(obj); }
// @func 0x0085D590 hkxVertexBuffer::~hkxVertexBuffer (deleting)
void destroyAndFreeHkxVertexBuffer(void* obj) { destroyAndFreeImage<VertexBufferImage>(obj); }
// @func 0x0085D838 hkxScene::~hkxScene
void destroyHkxScene(void* obj) { destroyImage<SceneImage>(obj); }
// @func 0x0085DE60 hkxScene::~hkxScene (deleting)
void destroyAndFreeHkxScene(void* obj) { destroyAndFreeImage<SceneImage>(obj); }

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
// @func 0x0092CF78 hkpPhysicsSystem::~hkpPhysicsSystem (out-of-line copy called by subclasses)
void destroyPhysicsSystem(void* obj) { destroyImage<PhysicsSystemImage>(obj); }
// @func 0x0092C960 hkpPhysicsSystem::~hkpPhysicsSystem (deleting)
void destroyAndFreePhysicsSystem(void* obj) { destroyAndFreeImage<PhysicsSystemImage>(obj); }

namespace {
// hkpPhysicsSystemWithContacts: a physics system plus the saved contact agents
// (hkpSerializedAgentNnEntry references) between its bodies.
struct PhysicsSystemWithContactsImage : PhysicsSystemImage {
    std::uint32_t userData;      // +0x3C
    bool active;                 // +0x40
    ReferenceList contacts;      // +0x44
    ~PhysicsSystemWithContactsImage() { contacts.releaseAll(); }
};
} // namespace
// @func 0x009DD840 hkpPhysicsSystemWithContacts::~hkpPhysicsSystemWithContacts
void destroyPhysicsSystemWithContacts(void* obj) { destroyImage<PhysicsSystemWithContactsImage>(obj); }
// @func 0x009DD928 hkpPhysicsSystemWithContacts::~hkpPhysicsSystemWithContacts (deleting)
void destroyAndFreePhysicsSystemWithContacts(void* obj) { destroyAndFreeImage<PhysicsSystemWithContactsImage>(obj); }

namespace {
// hkpSerializedDisplayMarkerList: the display markers.
struct SerializedDisplayMarkerListImage {
    ObjectHeader header;
    Array<RequiredRef> markers;   // +0x08
};
// hkpSerializedDisplayRbTransforms: per rigid body, its display transform.
struct DisplayTransformPair {
    RequiredRef rigidBody;
    std::uint8_t pad04[0xC];
    Matrix4 localToDisplay;       // +0x10
};
struct SerializedDisplayRbTransformsImage {
    ObjectHeader header;
    Array<DisplayTransformPair> transforms;   // +0x08
};
// hkpTyremarksInfo: one tyremark strip per wheel.
struct TyremarksInfoImage {
    ObjectHeader header;
    std::uint8_t pad08[8];        // minTyremarkEnergy, maxTyremarkEnergy
    Array<RequiredRef> tyremarkWheel;   // +0x10
};
// hkMemoryMeshTexture: its file name and the image bytes.
struct MemoryMeshTextureImage {
    ObjectHeader header;
    StringPtr filename;           // +0x08
    Array<std::uint8_t> data;     // +0x0C
};
} // namespace
// @func 0x009D8368 hkpSerializedDisplayMarkerList::~hkpSerializedDisplayMarkerList
void destroySerializedDisplayMarkerList(void* obj) { destroyImage<SerializedDisplayMarkerListImage>(obj); }
// @func 0x009D8250 hkpSerializedDisplayMarkerList::~hkpSerializedDisplayMarkerList (deleting)
void destroyAndFreeSerializedDisplayMarkerList(void* obj)
{
    destroyAndFreeImage<SerializedDisplayMarkerListImage>(obj);
}
// @func 0x009DF5F8 hkpSerializedDisplayRbTransforms::~hkpSerializedDisplayRbTransforms
void destroySerializedDisplayRbTransforms(void* obj) { destroyImage<SerializedDisplayRbTransformsImage>(obj); }
// @func 0x009DF4C0 hkpSerializedDisplayRbTransforms::~hkpSerializedDisplayRbTransforms (deleting)
void destroyAndFreeSerializedDisplayRbTransforms(void* obj)
{
    destroyAndFreeImage<SerializedDisplayRbTransformsImage>(obj);
}
// @func 0x009FE7C8 hkpTyremarksInfo::~hkpTyremarksInfo
void destroyTyremarksInfo(void* obj) { destroyImage<TyremarksInfoImage>(obj); }
// @func 0x009FE6B0 hkpTyremarksInfo::~hkpTyremarksInfo (deleting)
void destroyAndFreeTyremarksInfo(void* obj) { destroyAndFreeImage<TyremarksInfoImage>(obj); }
// @func 0x00A0927C hkMemoryMeshTexture::~hkMemoryMeshTexture
void destroyMemoryMeshTexture(void* obj) { destroyImage<MemoryMeshTextureImage>(obj); }
// @func 0x00A0933C hkMemoryMeshTexture::~hkMemoryMeshTexture (deleting)
void destroyAndFreeMemoryMeshTexture(void* obj) { destroyAndFreeImage<MemoryMeshTextureImage>(obj); }

namespace {
// hkpDisplayBindingData and its parts: which display object shows which rigid body,
// grouped per physics system.
struct DisplayRigidBodyBindingImage {
    ObjectHeader header;
    OptionalRef rigidBody;          // +0x08
    OptionalRef displayObject;      // +0x0C
};
struct DisplaySystemBindingImage {
    ObjectHeader header;
    Array<OptionalRef> bindings;    // +0x08
    OptionalRef system;             // +0x14
};
struct DisplayBindingDataImage {
    ObjectHeader header;
    Array<OptionalRef> rigidBodyBindings;       // +0x08
    Array<OptionalRef> physicsSystemBindings;   // +0x14
};
// hkpPoweredChainMapper: per link its limit constraint, the motor targets and the
// chains; the destructor body drops the links' constraints, then the chains.
struct PoweredChainLinkInfo {
    std::int32_t firstTargetIdx;
    std::int32_t numTargets;
    const ReferencedObject* limitConstraint;
};
struct PoweredChainTarget {
    const void* chain;
    std::int32_t infoIndex;
};
struct PoweredChainMapperImage {
    ObjectHeader header;
    Array<PoweredChainLinkInfo> links;   // +0x08
    Array<PoweredChainTarget> targets;   // +0x14
    ReferenceList chains;                // +0x20
    ~PoweredChainMapperImage()
    {
        for (int i = 0; i < links.size(); ++i) {
            if (links[i].limitConstraint)
                links[i].limitConstraint->removeReference();
        }
        chains.releaseAll();
    }
};
} // namespace
// @func 0x009D6254 hkpDisplayBindingData::RigidBody::~RigidBody
void destroyDisplayRigidBodyBinding(void* obj) { destroyImage<DisplayRigidBodyBindingImage>(obj); }
// @func 0x009D6180 hkpDisplayBindingData::RigidBody::~RigidBody (deleting)
void destroyAndFreeDisplayRigidBodyBinding(void* obj) { destroyAndFreeImage<DisplayRigidBodyBindingImage>(obj); }
// @func 0x009D6048 hkpDisplayBindingData::PhysicsSystem::~PhysicsSystem
void destroyDisplaySystemBinding(void* obj) { destroyImage<DisplaySystemBindingImage>(obj); }
// @func 0x009D62E0 hkpDisplayBindingData::PhysicsSystem::~PhysicsSystem (deleting)
void destroyAndFreeDisplaySystemBinding(void* obj) { destroyAndFreeImage<DisplaySystemBindingImage>(obj); }
// @func 0x009D6660 hkpDisplayBindingData::~hkpDisplayBindingData
void destroyDisplayBindingData(void* obj) { destroyImage<DisplayBindingDataImage>(obj); }
// @func 0x009D6458 hkpDisplayBindingData::~hkpDisplayBindingData (deleting)
void destroyAndFreeDisplayBindingData(void* obj) { destroyAndFreeImage<DisplayBindingDataImage>(obj); }
// @func 0x009DAAE8 hkpPoweredChainMapper::~hkpPoweredChainMapper
void destroyPoweredChainMapper(void* obj) { destroyImage<PoweredChainMapperImage>(obj); }
// @func 0x009DA8B8 hkpPoweredChainMapper::~hkpPoweredChainMapper (deleting)
void destroyAndFreePoweredChainMapper(void* obj) { destroyAndFreeImage<PoweredChainMapperImage>(obj); }

namespace {
// hkaAnimationBinding: the skeleton name, the animation and the track mappings.
struct AnimationBindingImage {
    ObjectHeader header;
    StringPtr originalSkeletonName;                      // +0x08
    OptionalRef animation;                               // +0x0C
    Array<std::int16_t> transformTrackToBoneIndices;     // +0x10
    Array<std::int16_t> floatTrackToFloatSlotIndices;    // +0x1C
};
// hkaAnimationContainer: skeletons, animations, bindings, attachments and skins.
struct AnimationContainerImage {
    ObjectHeader header;
    Array<OptionalRef> skeletons;     // +0x08
    Array<OptionalRef> animations;    // +0x14
    Array<OptionalRef> bindings;      // +0x20
    Array<OptionalRef> attachments;   // +0x2C
    Array<OptionalRef> skins;         // +0x38
};
// hkaSkeleton: name, hierarchy, bones, reference pose, float slots and local frames.
struct SkeletonBoneImage {
    StringPtr name;
    bool lockTranslation;
};
struct SkeletonLocalFrameImage {
    OptionalRef localFrame;
    std::int32_t boneIndex;
};
struct SkeletonImage {
    ObjectHeader header;
    StringPtr name;                                  // +0x08
    Array<std::int16_t> parentIndices;               // +0x0C
    Array<SkeletonBoneImage> bones;                  // +0x18
    Array<QsTransform> referencePose;                // +0x24
    Array<float> referenceFloats;                    // +0x30
    Array<StringPtr> floatSlots;                     // +0x3C
    Array<SkeletonLocalFrameImage> localFrames;      // +0x48
};
// hkaMeshBinding: mesh, names, skeleton, the bone mappings and bind transforms.
struct MeshBindingImage {
    ObjectHeader header;
    OptionalRef mesh;                            // +0x08
    StringPtr originalSkeletonName;              // +0x0C
    StringPtr name;                              // +0x10
    OptionalRef skeleton;                        // +0x14
    Array<Array<std::int16_t>> mappings;         // +0x18
    Array<Matrix4> boneFromSkinMeshTransforms;   // +0x24
};
// hkaFootstepAnalysisInfo: the names of a foot's bone and annotations, and the range of its
// position and velocity over the clip.
struct FootstepAnalysisInfoImage {
    ObjectHeader header;
    Array<char> name;               // +0x08
    Array<char> nameStrike;         // +0x14
    Array<char> nameLift;           // +0x20
    Array<char> nameLock;           // +0x2C
    Array<char> nameUnlock;         // +0x38
    Array<float> minPos;            // +0x44
    Array<float> maxPos;            // +0x50
    Array<float> minVel;            // +0x5C
    Array<float> maxVel;            // +0x68
    Array<float> allBonesDown;      // +0x74
    Array<float> anyBonesDown;      // +0x80
};
// hkaFootstepAnalysisInfoContainer: the analysis infos.
struct FootstepAnalysisInfoContainerImage {
    ObjectHeader header;
    Array<OptionalRef> previewInfo;   // +0x08
};
// hkIndexedTransformSet: matrices, inverses, bone order, bone names and index mappings.
struct MeshBoneIndexMappingImage {
    Array<std::int16_t> mapping;
};
struct IndexedTransformSetImage {
    ObjectHeader header;
    Array<Record<0x40>> matrices;                      // +0x08
    Array<Record<0x40>> inverseMatrices;               // +0x14
    Array<std::int16_t> matricesOrder;                 // +0x20
    Array<StringPtr> matricesNames;                    // +0x2C
    Array<MeshBoneIndexMappingImage> indexMappings;    // +0x38
};
// hkMemoryMeshBody: transform, transform set, shape, vertex buffers and name; the
// destructor body drops the vertex buffers first.
struct MemoryMeshBodyImage {
    ObjectHeader header;
    std::uint8_t pad08[0x50 - 0x08];   // base mesh body, transform
    OptionalRef transformSet;          // +0x50
    OptionalRef shape;                 // +0x54
    ReferenceList vertexBuffers;       // +0x58
    StringPtr name;                    // +0x64
    ~MemoryMeshBodyImage() { vertexBuffers.releaseAll(); }
};
} // namespace
// @func 0x00A3948C hkaAnimationBinding::~hkaAnimationBinding
void destroyAnimationBinding(void* obj) { destroyImage<AnimationBindingImage>(obj); }
// @func 0x00A396E8 hkaAnimationBinding::~hkaAnimationBinding (deleting)
void destroyAndFreeAnimationBinding(void* obj) { destroyAndFreeImage<AnimationBindingImage>(obj); }
// @func 0x00A39998 hkaAnimationContainer::~hkaAnimationContainer
void destroyAnimationContainer(void* obj) { destroyImage<AnimationContainerImage>(obj); }
// @func 0x00A39D70 hkaAnimationContainer::~hkaAnimationContainer (deleting)
void destroyAndFreeAnimationContainer(void* obj) { destroyAndFreeImage<AnimationContainerImage>(obj); }
// @func 0x00A3BB48 hkaSkeleton::~hkaSkeleton
void destroySkeleton(void* obj) { destroyImage<SkeletonImage>(obj); }
// @func 0x00A3BED8 hkaSkeleton::~hkaSkeleton (deleting)
void destroyAndFreeSkeleton(void* obj) { destroyAndFreeImage<SkeletonImage>(obj); }
// @func 0x00A3C738 hkaMeshBinding::~hkaMeshBinding
void destroyMeshBinding(void* obj) { destroyImage<MeshBindingImage>(obj); }
// @func 0x00A3C960 hkaMeshBinding::~hkaMeshBinding (deleting)
void destroyAndFreeMeshBinding(void* obj) { destroyAndFreeImage<MeshBindingImage>(obj); }
// @func 0x00A44A20 hkaFootstepAnalysisInfo::~hkaFootstepAnalysisInfo
void destroyFootstepAnalysisInfo(void* obj) { destroyImage<FootstepAnalysisInfoImage>(obj); }
// @func 0x00A45060 hkaFootstepAnalysisInfo::~hkaFootstepAnalysisInfo (deleting)
void destroyAndFreeFootstepAnalysisInfo(void* obj) { destroyAndFreeImage<FootstepAnalysisInfoImage>(obj); }
// @func 0x00A44F48 hkaFootstepAnalysisInfoContainer::~hkaFootstepAnalysisInfoContainer
void destroyFootstepAnalysisInfoContainer(void* obj) { destroyImage<FootstepAnalysisInfoContainerImage>(obj); }
// @func 0x00A44DF0 hkaFootstepAnalysisInfoContainer::~hkaFootstepAnalysisInfoContainer (deleting)
void destroyAndFreeFootstepAnalysisInfoContainer(void* obj)
{
    destroyAndFreeImage<FootstepAnalysisInfoContainerImage>(obj);
}
// @func 0x00A077B8 hkIndexedTransformSet::~hkIndexedTransformSet
void destroyIndexedTransformSet(void* obj) { destroyImage<IndexedTransformSetImage>(obj); }
// @func 0x00A07AA8 hkIndexedTransformSet::~hkIndexedTransformSet (deleting)
void destroyAndFreeIndexedTransformSet(void* obj) { destroyAndFreeImage<IndexedTransformSetImage>(obj); }
// @func 0x00A08200 hkMemoryMeshBody::~hkMemoryMeshBody
void destroyMemoryMeshBody(void* obj) { destroyImage<MemoryMeshBodyImage>(obj); }
// @func 0x00A08080 hkMemoryMeshBody::~hkMemoryMeshBody (deleting)
void destroyAndFreeMemoryMeshBody(void* obj) { destroyAndFreeImage<MemoryMeshBodyImage>(obj); }

namespace {
// hkaAnimation: the extracted motion and the annotation tracks (each a name and its
// timed annotations); the animation kinds add their sample storage after it.
struct AnnotationImage {
    float time;
    StringPtr text;
};
struct AnnotationTrackImage {
    StringPtr trackName;
    Array<AnnotationImage> annotations;
};
struct AnimationImage {
    ObjectHeader header;
    std::int32_t type;                          // +0x08
    float duration;                             // +0x0C
    std::int32_t numberOfTransformTracks;       // +0x10
    std::int32_t numberOfFloatTracks;           // +0x14
    OptionalRef extractedMotion;                // +0x18
    Array<AnnotationTrackImage> annotationTracks;   // +0x1C
};
struct InterleavedUncompressedAnimationImage : AnimationImage {
    Array<QsTransform> transforms;   // +0x28
    Array<float> floats;             // +0x34
};
struct QuantizedAnimationImage : AnimationImage {
    Array<std::uint8_t> data;        // +0x28
};
struct SplineCompressedAnimationImage : AnimationImage {
    std::uint8_t blockInfo[0x44 - 0x28];          // frame/block counts and durations
    Array<std::uint32_t> blockOffsets;            // +0x44
    Array<std::uint32_t> floatBlockOffsets;       // +0x50
    Array<std::uint32_t> transformOffsets;        // +0x5C
    Array<std::uint32_t> floatOffsets;            // +0x68
    Array<std::uint8_t> data;                     // +0x74
};
struct PredictiveCompressedAnimationImage : AnimationImage {
    Array<std::uint8_t> compressedData;           // +0x28
    Array<std::uint16_t> intData;                 // +0x34
    std::int32_t intArrayOffsets[9];              // +0x40
    Array<float> floatData;                       // +0x64
};
} // namespace
// @func 0x00A65170 hkaAnimation::~hkaAnimation
void destroyAnimation(void* obj) { destroyImage<AnimationImage>(obj); }
// @func 0x00A65348 hkaAnimation::~hkaAnimation (deleting)
void destroyAndFreeAnimation(void* obj) { destroyAndFreeImage<AnimationImage>(obj); }
// @func 0x00A59B58 hkaInterleavedUncompressedAnimation::~hkaInterleavedUncompressedAnimation
void destroyInterleavedUncompressedAnimation(void* obj) { destroyImage<InterleavedUncompressedAnimationImage>(obj); }
// @func 0x00A59F98 hkaInterleavedUncompressedAnimation::~hkaInterleavedUncompressedAnimation (deleting)
void destroyAndFreeInterleavedUncompressedAnimation(void* obj)
{
    destroyAndFreeImage<InterleavedUncompressedAnimationImage>(obj);
}
// @func 0x00A5F078 hkaQuantizedAnimation::~hkaQuantizedAnimation
void destroyQuantizedAnimation(void* obj) { destroyImage<QuantizedAnimationImage>(obj); }
// @func 0x00A5EDF0 hkaQuantizedAnimation::~hkaQuantizedAnimation (deleting)
void destroyAndFreeQuantizedAnimation(void* obj) { destroyAndFreeImage<QuantizedAnimationImage>(obj); }
// @func 0x00A5FBA0 hkaSplineCompressedAnimation::~hkaSplineCompressedAnimation
void destroySplineCompressedAnimation(void* obj) { destroyImage<SplineCompressedAnimationImage>(obj); }
// @func 0x00A5F728 hkaSplineCompressedAnimation::~hkaSplineCompressedAnimation (deleting)
void destroyAndFreeSplineCompressedAnimation(void* obj) { destroyAndFreeImage<SplineCompressedAnimationImage>(obj); }
// @func 0x00A659C8 hkaPredictiveCompressedAnimation::~hkaPredictiveCompressedAnimation
void destroyPredictiveCompressedAnimation(void* obj) { destroyImage<PredictiveCompressedAnimationImage>(obj); }
// @func 0x00A65DB0 hkaPredictiveCompressedAnimation::~hkaPredictiveCompressedAnimation (deleting)
void destroyAndFreePredictiveCompressedAnimation(void* obj)
{
    destroyAndFreeImage<PredictiveCompressedAnimationImage>(obj);
}

namespace {
// hkStorageSkinnedMeshShape: the bone sections (each with its mesh shape), the bone
// set transforms and the name.
struct SkinnedMeshBoneSectionImage {
    OptionalRef meshBuffer;
    std::int16_t startBoneSetId;
    std::int16_t numBoneSets;
};
struct StorageSkinnedMeshShapeImage {
    ObjectHeader header;
    Array<SkinnedMeshBoneSectionImage> boneSections;   // +0x08
    Array<QsTransform> boneSetTransforms;              // +0x14
    StringPtr name;                                    // +0x20
};
} // namespace
// @func 0x00A0D608 hkStorageSkinnedMeshShape::~hkStorageSkinnedMeshShape
void destroyStorageSkinnedMeshShape(void* obj) { destroyImage<StorageSkinnedMeshShapeImage>(obj); }
// @func 0x00A0D7A8 hkStorageSkinnedMeshShape::~hkStorageSkinnedMeshShape (deleting)
void destroyAndFreeStorageSkinnedMeshShape(void* obj) { destroyAndFreeImage<StorageSkinnedMeshShapeImage>(obj); }

namespace {
// hkpFirstPersonGun: its name and the gun listeners.
struct FirstPersonGunImage {
    ObjectHeader header;
    std::uint8_t type;                   // +0x08
    StringPtr name;                      // +0x0C
    std::int32_t keyboardKey;            // +0x10
    Array<OptionalRef> listeners;        // +0x14
};
} // namespace
// @func 0x009E1040 hkpFirstPersonGun::~hkpFirstPersonGun
// @func 0x009E0BE8 hkpFirstPersonGun::~hkpFirstPersonGun (out-of-line copy called by the gun subclasses)
void destroyFirstPersonGun(void* obj) { destroyImage<FirstPersonGunImage>(obj); }
// @func 0x009E0F18 hkpFirstPersonGun::~hkpFirstPersonGun (deleting)
void destroyAndFreeFirstPersonGun(void* obj) { destroyAndFreeImage<FirstPersonGunImage>(obj); }

// hkaRagdollInstance: its rigid bodies and constraints (referenced), the bone to body
// map and the ragdoll skeleton (referenced).
namespace {
struct RagdollInstanceImage {
    ObjectHeader header;
    Array<OptionalRef> rigidBodies;             // +0x08
    Array<OptionalRef> constraints;             // +0x14
    Array<std::int32_t> boneToRigidBodyMap;     // +0x20
    OptionalRef skeleton;                       // +0x2C
};
} // namespace
// @func 0x00A697D0 hkaRagdollInstance::~hkaRagdollInstance
void destroyRagdollInstance(void* obj) { destroyImage<RagdollInstanceImage>(obj); }
// @func 0x00A69598 hkaRagdollInstance::~hkaRagdollInstance (deleting)
void destroyAndFreeRagdollInstance(void* obj) { destroyAndFreeImage<RagdollInstanceImage>(obj); }

// hkpGravityGun: the gun plus its list of grabbed bodies (not referenced).
namespace {
struct GravityGunImage : FirstPersonGunImage {
    Array<std::uint32_t> grabbedBodies;   // +0x20
};
} // namespace
// @func 0x009E13D4 hkpGravityGun::~hkpGravityGun
void destroyGravityGun(void* obj) { destroyImage<GravityGunImage>(obj); }
// @func 0x009E14F0 hkpGravityGun::~hkpGravityGun (deleting)
void destroyAndFreeGravityGun(void* obj) { destroyAndFreeImage<GravityGunImage>(obj); }

// hkRefCountedProperties: (object reference, key, flags) entries; each reference is
// released.
namespace {
struct RefCountedPropertyImage {
    OptionalRef object;
    std::uint16_t key;
    std::uint16_t flags;
};
struct RefCountedPropertiesImage {
    ObjectHeader header;
    Array<RefCountedPropertyImage> entries;   // +0x08
};
} // namespace
// @func 0x007EED30 hkRefCountedProperties::~hkRefCountedProperties
void destroyRefCountedProperties(void* obj) { destroyImage<RefCountedPropertiesImage>(obj); }
// @func 0x007EEBD8 hkRefCountedProperties::~hkRefCountedProperties (deleting)
void destroyAndFreeRefCountedProperties(void* obj) { destroyAndFreeImage<RefCountedPropertiesImage>(obj); }

namespace {
// hkMonitorStreamColorTable: named colours.
struct ColorPairImage {
    StringPtr colorName;
    std::int32_t color;
};
struct MonitorStreamColorTableImage {
    ObjectHeader header;
    Array<ColorPairImage> colorPairs;   // +0x08
};
// hkxBlobMeshShape: an embedded hkxBlob (its own object header, then the bytes) and
// the name.
struct EmbeddedBlobImage {
    ObjectHeader header;
    Array<std::uint8_t> data;
};
struct BlobMeshShapeImage {
    ObjectHeader header;
    EmbeddedBlobImage blob;   // +0x08
    StringPtr name;           // +0x1C
};
} // namespace
// @func 0x007CB698 hkMonitorStreamColorTable::~hkMonitorStreamColorTable
void destroyMonitorStreamColorTable(void* obj) { destroyImage<MonitorStreamColorTableImage>(obj); }
// @func 0x007CB788 hkMonitorStreamColorTable::~hkMonitorStreamColorTable (deleting)
void destroyAndFreeMonitorStreamColorTable(void* obj) { destroyAndFreeImage<MonitorStreamColorTableImage>(obj); }
// @func 0x00856178 hkxBlobMeshShape::~hkxBlobMeshShape
void destroyBlobMeshShape(void* obj) { destroyImage<BlobMeshShapeImage>(obj); }
// @func 0x00856060 hkxBlobMeshShape::~hkxBlobMeshShape (deleting)
void destroyAndFreeBlobMeshShape(void* obj) { destroyAndFreeImage<BlobMeshShapeImage>(obj); }
// @func 0x00855D38 hkxBlobMeshShape::setName
void setBlobMeshShapeName(void* obj, const char* name) { static_cast<BlobMeshShapeImage*>(obj)->name = name; }

namespace {
// hkSimpleLocalFrame: its transform, child frames (counted), parent (not counted),
// group (counted) and name. The destructor body drops the children, then the group.
struct SimpleLocalFrameImage {
    ObjectHeader header;
    std::uint8_t pad08[0x10 - 0x08];
    Matrix4 transform;                       // +0x10
    ReferenceList children;                  // +0x50
    const void* parentFrame;                 // +0x5C
    const ReferencedObject* group;           // +0x60
    StringPtr name;                          // +0x64
    ~SimpleLocalFrameImage()
    {
        children.releaseAll();
        if (group)
            group->removeReference();
    }
};
} // namespace
// @func 0x007EEAA0 hkSimpleLocalFrame::~hkSimpleLocalFrame
void destroySimpleLocalFrame(void* obj) { destroyImage<SimpleLocalFrameImage>(obj); }
// @func 0x007EE940 hkSimpleLocalFrame::~hkSimpleLocalFrame (deleting)
void destroyAndFreeSimpleLocalFrame(void* obj) { destroyAndFreeImage<SimpleLocalFrameImage>(obj); }

namespace {
// hkMemoryMeshMaterial: its name and textures.
struct MemoryMeshMaterialImage {
    ObjectHeader header;
    StringPtr materialName;          // +0x08
    Array<OptionalRef> textures;     // +0x0C
};
} // namespace
// @func 0x00A08A18 hkMemoryMeshMaterial::~hkMemoryMeshMaterial
void destroyMemoryMeshMaterial(void* obj) { destroyImage<MemoryMeshMaterialImage>(obj); }
// @func 0x00A08840 hkMemoryMeshMaterial::~hkMemoryMeshMaterial (deleting)
void destroyAndFreeMemoryMeshMaterial(void* obj) { destroyAndFreeImage<MemoryMeshMaterialImage>(obj); }

namespace {
// hkpSampledHeightFieldShape: the coarse min/max tree levels (each a grid of
// min/max vectors); the compressed and storage variants add their height samples.
struct CoarseMinMaxLevelImage {
    Array<Vector4> minMax;
    std::int32_t xRes;
    std::int32_t zRes;
};
struct SampledHeightFieldImage {
    ObjectHeader header;
    std::uint8_t pad08[0x10 - 0x08];
    Array<CoarseMinMaxLevelImage> coarseTreeData;   // +0x10
};
struct CompressedSampledHeightFieldImage : SampledHeightFieldImage {
    std::uint8_t pad1C[0x80 - 0x1C];
    Array<std::uint16_t> storage;                   // +0x80
};
struct StorageSampledHeightFieldImage : SampledHeightFieldImage {
    std::uint8_t pad1C[0x80 - 0x1C];
    Array<float> storage;                           // +0x80
};
} // namespace
// @func 0x008A8ED8 hkpSampledHeightFieldShape::~hkpSampledHeightFieldShape
// @func 0x008A9480 hkpSampledHeightFieldShape::~hkpSampledHeightFieldShape (out-of-line base copy)
void destroySampledHeightField(void* obj) { destroyImage<SampledHeightFieldImage>(obj); }
// @func 0x008A9058 hkpSampledHeightFieldShape::~hkpSampledHeightFieldShape (deleting)
void destroyAndFreeSampledHeightField(void* obj) { destroyAndFreeImage<SampledHeightFieldImage>(obj); }
// @func 0x008A7AE8 hkpCompressedSampledHeightFieldShape::~hkpCompressedSampledHeightFieldShape
void destroyCompressedSampledHeightField(void* obj) { destroyImage<CompressedSampledHeightFieldImage>(obj); }
// @func 0x008A7A00 hkpCompressedSampledHeightFieldShape::~hkpCompressedSampledHeightFieldShape (deleting)
void destroyAndFreeCompressedSampledHeightField(void* obj)
{
    destroyAndFreeImage<CompressedSampledHeightFieldImage>(obj);
}
// @func 0x008B1B08 hkpStorageSampledHeightFieldShape::~hkpStorageSampledHeightFieldShape
void destroyStorageSampledHeightField(void* obj) { destroyImage<StorageSampledHeightFieldImage>(obj); }
// @func 0x008B1BAC hkpStorageSampledHeightFieldShape::~hkpStorageSampledHeightFieldShape (deleting)
void destroyAndFreeStorageSampledHeightField(void* obj) { destroyAndFreeImage<StorageSampledHeightFieldImage>(obj); }

namespace {
// hkpStorageExtendedMeshShape::MeshSubpartStorage / ShapeSubpartStorage: the arrays a
// storage extended mesh's subparts point into.
struct StorageMeshMaterialImage {
    std::uint32_t filterInfo;
    float restitution;
    float friction;
};
struct NamedMeshMaterialImage {
    std::uint32_t filterInfo;
    StringPtr name;
};
struct MeshSubpartStorageImage {
    ObjectHeader header;
    Array<Vector4> vertices;                         // +0x08
    Array<std::uint8_t> indices8;                    // +0x14
    Array<std::uint16_t> indices16;                  // +0x20
    Array<std::uint32_t> indices32;                  // +0x2C
    Array<std::uint8_t> materialIndices;             // +0x38
    Array<StorageMeshMaterialImage> materials;       // +0x44
    Array<NamedMeshMaterialImage> namedMaterials;    // +0x50
    Array<std::uint16_t> materialIndices16;          // +0x5C
};
struct ShapeSubpartStorageImage {
    ObjectHeader header;
    Array<std::uint8_t> materialIndices;             // +0x08
    Array<StorageMeshMaterialImage> materials;       // +0x14
    Array<std::uint16_t> materialIndices16;          // +0x20
};
} // namespace
namespace {
// hkpStorageMeshShape::SubpartStorage: the same for a plain storage mesh.
struct PlainMeshSubpartStorageImage {
    ObjectHeader header;
    Array<float> vertices;                    // +0x08
    Array<std::uint16_t> indices16;           // +0x14
    Array<std::uint32_t> indices32;           // +0x20
    Array<std::uint8_t> materialIndices;      // +0x2C
    Array<std::uint32_t> materials;           // +0x38
    Array<std::uint16_t> materialIndices16;   // +0x44
};
} // namespace
// @func 0x008A70F0 hkpStorageMeshShape::SubpartStorage::~SubpartStorage
void destroyPlainMeshSubpartStorage(void* obj) { destroyImage<PlainMeshSubpartStorageImage>(obj); }
// @func 0x008A7324 hkpStorageMeshShape::SubpartStorage::~SubpartStorage (deleting)
void destroyAndFreePlainMeshSubpartStorage(void* obj) { destroyAndFreeImage<PlainMeshSubpartStorageImage>(obj); }
// @func 0x00897898 hkpStorageExtendedMeshShape::MeshSubpartStorage::~MeshSubpartStorage
void destroyMeshSubpartStorage(void* obj) { destroyImage<MeshSubpartStorageImage>(obj); }
// @func 0x00897520 hkpStorageExtendedMeshShape::MeshSubpartStorage::~MeshSubpartStorage (deleting)
void destroyAndFreeMeshSubpartStorage(void* obj) { destroyAndFreeImage<MeshSubpartStorageImage>(obj); }
// @func 0x008973C4 hkpStorageExtendedMeshShape::ShapeSubpartStorage::~ShapeSubpartStorage
void destroyShapeSubpartStorage(void* obj) { destroyImage<ShapeSubpartStorageImage>(obj); }
// @func 0x00897220 hkpStorageExtendedMeshShape::ShapeSubpartStorage::~ShapeSubpartStorage (deleting)
void destroyAndFreeShapeSubpartStorage(void* obj) { destroyAndFreeImage<ShapeSubpartStorageImage>(obj); }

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
// @func 0x00A4C964 hkaDefaultAnimationControlMapperData::~hkaDefaultAnimationControlMapperData (deleting)
void destroyAndFreeDefaultAnimationControlMapperData(void* obj)
{
    destroyAndFreeImage<DefaultAnimationControlMapperDataImage>(obj);
}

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
// @func 0x0099CC30 hkpConvexPieceStreamData::~hkpConvexPieceStreamData (deleting)
void destroyAndFreeConvexPieceStreamData(void* obj) { destroyAndFreeImage<ConvexPieceStreamDataImage>(obj); }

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
// @func 0x00923C58 hkpFixedRigidMotion::~hkpFixedRigidMotion (adds nothing to the keyframed motion)
// @func 0x00903CCC hkpMaxSizeMotion::~hkpMaxSizeMotion (adds nothing either)
void destroyKeyframedRigidMotion(void* obj) { destroyImage<KeyframedRigidMotionImage>(obj); }
// @func 0x009241F0 hkpKeyframedRigidMotion::~hkpKeyframedRigidMotion (deleting)
// @func 0x00923DC0 hkpFixedRigidMotion::~hkpFixedRigidMotion (deleting)
// @func 0x00903A74 hkpMaxSizeMotion::~hkpMaxSizeMotion (deleting)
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
// @func 0x009F751C hkpTyremarksWheel::~hkpTyremarksWheel (deleting)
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
// @func 0x008A77B0 hkpStorageMeshShape::~hkpStorageMeshShape
// @func 0x008A77A8 hkpStorageMeshShape::~hkpStorageMeshShape (thunk via hkpShapeContainer)
void destroyStorageMeshShape(void* obj) { destroyImage<StorageMeshShapeImage>(obj); }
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
// @func 0x00890AD8 hkpExtendedMeshShape::~hkpExtendedMeshShape (deleting)
// @func 0x00890ACC hkpExtendedMeshShape::~hkpExtendedMeshShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeExtendedMeshShape(void* obj) { destroyAndFreeImage<ExtendedMeshShapeImage>(obj); }

// hkpStorageExtendedMeshShape: the extended mesh plus the storage objects its subparts
// point into (both arrays hold references).
namespace {
struct StorageExtendedMeshShapeImage : ExtendedMeshShapeImage {
    std::uint8_t padDC[0xF0 - 0xDC];
    Array<OptionalRef> meshStorage;    // +0xF0
    Array<OptionalRef> shapeStorage;   // +0xFC
};
} // namespace
// hkpBvCompressedMeshShape: material palettes, the static mesh tree (packed nodes and
// 0x60-byte sections that each own a node array), the primitive / shared-vertex /
// data-run arrays and the user-data and collision-filter tables.
namespace {
struct BvMeshSectionImage {
    Array<std::uint32_t> nodes;
    std::uint8_t rest[0x60 - 0x0C];
};
// The tree on its own (hkcdStaticMeshTree / hkpBvCompressedMeshShapeTree).
struct BvMeshTreeImage {
    Array<Record<5>> nodes;                            // +0x00
    std::uint8_t pad0C[0x3C - 0x0C];
    Array<BvMeshSectionImage> sections;                // +0x3C
    Array<std::uint32_t> primitives;                   // +0x48
    Array<std::uint16_t> sharedVerticesIndex;          // +0x54
    Array<std::uint32_t> packedVertices;               // +0x60
    Array<Record<8>> sharedVertices;                   // +0x6C
    Array<Record<8>> primitiveDataRuns;                // +0x78
};
struct BvCompressedMeshShapeImage {
    ObjectHeader header;
    std::uint8_t pad8[0x20 - 0x08];
    Array<std::uint32_t> collisionFilterInfoPalette;   // +0x20
    Array<std::uint32_t> userStringPalette;            // +0x2C (string pointers, not owned)
    std::uint8_t pad38[0x40 - 0x38];
    Array<Record<5>> treeNodes;                        // +0x40
    std::uint8_t pad4C[0x7C - 0x4C];
    Array<BvMeshSectionImage> sections;                // +0x7C
    Array<std::uint32_t> primitives;                   // +0x88
    Array<std::uint16_t> sharedVerticesIndex;          // +0x94
    Array<std::uint32_t> packedVertices;               // +0xA0
    Array<Record<8>> sharedVertices;                   // +0xAC
    Array<Record<8>> primitiveDataRuns;                // +0xB8
};
} // namespace
// @func 0x0099D738 hkcdStaticMeshTree<hkpBvCompressedMeshShapeTree config>::cleanupLoadedObject
// @func 0x0099DC48 hkpBvCompressedMeshShapeTree::cleanupLoadedObject
void destroyBvMeshTree(void* tree) { destroyImage<BvMeshTreeImage>(tree); }
// @func 0x0099E6E8 hkpBvCompressedMeshShape::~hkpBvCompressedMeshShape
// @func 0x0099E6E0 hkpBvCompressedMeshShape::~hkpBvCompressedMeshShape (thunk via hkpShapeContainer)
void destroyBvCompressedMeshShape(void* obj) { destroyImage<BvCompressedMeshShapeImage>(obj); }
// @func 0x0099E268 hkpBvCompressedMeshShape::~hkpBvCompressedMeshShape (deleting)
// @func 0x0099E260 hkpBvCompressedMeshShape::~hkpBvCompressedMeshShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeBvCompressedMeshShape(void* obj) { destroyAndFreeImage<BvCompressedMeshShapeImage>(obj); }

// @func 0x00896DD8 hkpStorageExtendedMeshShape::~hkpStorageExtendedMeshShape
// @func 0x00896DD0 hkpStorageExtendedMeshShape::~hkpStorageExtendedMeshShape (thunk via hkpShapeContainer)
void destroyStorageExtendedMeshShape(void* obj) { destroyImage<StorageExtendedMeshShapeImage>(obj); }
// @func 0x00896BA0 hkpStorageExtendedMeshShape::~hkpStorageExtendedMeshShape (deleting)
// @func 0x00896B98 hkpStorageExtendedMeshShape::~hkpStorageExtendedMeshShape (deleting, thunk via hkpShapeContainer)
void destroyAndFreeStorageExtendedMeshShape(void* obj) { destroyAndFreeImage<StorageExtendedMeshShapeImage>(obj); }

namespace {
// hkMemoryMeshShape: its sections (each holding its vertex buffer and, optionally, its
// material), the 16- and 32-bit index pools and the name.
struct MemoryMeshSectionImage {
    RequiredRef vertexBuffer;
    OptionalRef material;
    Record<0x18> description;   // primitive type, counts, index type and pointer
};
struct MemoryMeshShapeImage {
    ObjectHeader header;
    Array<MemoryMeshSectionImage> sections;   // +0x08
    Array<std::uint16_t> indices16;           // +0x14
    Array<std::uint32_t> indices32;           // +0x20
    StringPtr name;                           // +0x2C
};

// hkSkinnedRefMeshShape: the shared skinned mesh, the bones it uses, their
// local-from-root transforms and the name.
struct SkinnedRefMeshShapeImage {
    ObjectHeader header;
    OptionalRef skinnedMeshShape;             // +0x08
    Array<std::int16_t> bones;                // +0x0C
    Array<Record<0x20>> localFromRootTransforms;   // +0x18
    StringPtr name;                           // +0x24
};

// hkMultipleVertexBuffer: the lock bookkeeping, the locked vertices, the element map
// and the vertex buffers it combines.
struct MultipleVertexBufferInfoImage {
    OptionalRef vertexBuffer;
    Record<8> lockState;
};
struct MultipleVertexBufferImage {
    ObjectHeader header;
    std::uint8_t format[0x10C - 0x08];        // hkVertexFormat (no owned memory)
    Array<Record<7>> lockedElements;          // +0x10C
    OptionalRef lockedBuffer;                 // +0x118
    Array<Record<2>> elementInfos;            // +0x11C
    Array<MultipleVertexBufferInfoImage> vertexBufferInfos;   // +0x128
};
} // namespace
// @func 0x00A08FE0 hkMemoryMeshShape::~hkMemoryMeshShape
void destroyMemoryMeshShape(void* obj) { destroyImage<MemoryMeshShapeImage>(obj); }
// @func 0x00A08DE0 hkMemoryMeshShape::~hkMemoryMeshShape (deleting)
void destroyAndFreeMemoryMeshShape(void* obj) { destroyAndFreeImage<MemoryMeshShapeImage>(obj); }
// @func 0x00A0E510 hkSkinnedRefMeshShape::~hkSkinnedRefMeshShape
void destroySkinnedRefMeshShape(void* obj) { destroyImage<SkinnedRefMeshShapeImage>(obj); }
// @func 0x00A0E6C0 hkSkinnedRefMeshShape::~hkSkinnedRefMeshShape (deleting)
void destroyAndFreeSkinnedRefMeshShape(void* obj) { destroyAndFreeImage<SkinnedRefMeshShapeImage>(obj); }
// @func 0x00A0A348 hkMultipleVertexBuffer::~hkMultipleVertexBuffer
void destroyMultipleVertexBuffer(void* obj) { destroyImage<MultipleVertexBufferImage>(obj); }
// @func 0x00A0A550 hkMultipleVertexBuffer::~hkMultipleVertexBuffer (deleting)
void destroyAndFreeMultipleVertexBuffer(void* obj) { destroyAndFreeImage<MultipleVertexBufferImage>(obj); }

} // namespace hk

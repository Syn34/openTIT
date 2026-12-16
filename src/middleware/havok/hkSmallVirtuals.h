// Small virtual methods of Havok 2011.3 classes (getters through members and pointers,
// bitfield accessors, resets of hit collectors, ...), attributed via the vtables and RTTI
// names in the EBOOT. Members are named from their use; NOTE: where the reflection data does
// not name a runtime member its name is a best guess from the accessor and the class.
#pragma once
#include <cstdint>
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkString.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkMemory.h"   // hk::MemoryStatistics

namespace hk::small {

struct hkSimpleLocalFrame {
    std::uint8_t pad0[0x50];
    void** m_children;   // +0x50
    std::uint8_t pad54[0x10];
    StringPtr m_name;   // +0x64

    const char* getName() const;
    void* getChildFrame(int i) const;
};

struct hkMemoryResourceContainer {
    std::uint8_t pad0[0x8];
    StringPtr m_name;   // +0x8

    const char* getName() const;
};

struct hkxBlobMeshShape {
    std::uint8_t pad0[0x1C];
    StringPtr m_name;   // +0x1C

    const char* getName() const;
};

struct hkpFirstPersonGun {
    std::uint8_t pad0[0xC];
    StringPtr m_name;   // +0xC

    const char* getName() const;
};

// NOTE: the three hkMemoryMeshBody getters that read through the member at +0x50 are in hkMemoryMeshBodyShapeView below.
struct hkMemoryMeshBody {
    std::uint8_t pad0[0x50];
    void** m_shape;   // +0x50
    std::uint8_t pad54[0x4];
    void** m_vertexBuffers;   // +0x58
    std::uint8_t pad5C[0x8];
    StringPtr m_name;   // +0x64

    const char* getName() const;
    void* getVertexBuffer(int i) const;
    void setName(const char* name);
};

// The object hkMemoryMeshBody points to at +0x50 (its mesh shape description).
struct hkMemoryMeshBodyShapeView {
    std::uint8_t pad0[0x20];
    std::uint32_t m_value20;   // +0x20
    std::uint8_t pad24[0x8];
    std::uint32_t m_value2C;   // +0x2C
    std::uint8_t pad30[0x8];
    std::uint32_t m_value38;   // +0x38

};

// Same object as hkMemoryMeshBody, viewed through its shape-info pointer.
struct hkMemoryMeshBodyRef {
    std::uint8_t pad0[0x50];
    hkMemoryMeshBodyShapeView* m_shapeInfo;   // +0x50

    std::uint32_t slot12() const;
    std::uint32_t slot13() const;
    std::uint32_t slot14() const;
};

struct hkMemoryMeshMaterial {
    std::uint8_t pad0[0x8];
    StringPtr m_name;   // +0x8
    void** m_textures;   // +0xC
    std::int32_t m_numTextures;   // +0x10
    std::uint8_t pad14[0xC];
    float m_colors[4][4];   // +0x20 diffuse, ambient, specular, emissive

    // Same name, the very same textures in the same order and equal colours.
    // `other` is null when the other material is not an hkMemoryMeshMaterial (the
    // console checks its class type).
    bool equals(const hkMemoryMeshMaterial* other) const;
    const char* getName() const;
    void* getTexture(int i) const;
    void setName(const char* name);
};

// hkMeshSectionCinfo: one section of a mesh shape as it is stored (0x20 bytes).
struct hkMeshSectionCinfo {
    const void* m_vertexBuffer;      // +0x00 hkMeshVertexBuffer
    const void* m_material;          // +0x04 hkMeshMaterial
    std::uint8_t m_primitiveType;    // +0x08 MeshPrimitiveUtil::PrimitiveType
    std::int32_t m_numPrimitives;    // +0x0C
    std::uint8_t m_indexType;        // +0x10 0: no index buffer
    const void* m_indices;           // +0x14
    std::int32_t m_vertexStartIndex; // +0x18
    std::int32_t m_transformIndex;   // +0x1C
};

// hkMeshSection: a locked section, as handed to the caller.
struct hkMeshSection {
    std::uint8_t m_primitiveType;
    std::int32_t m_numPrimitives;
    std::int32_t m_numIndices;
    std::int32_t m_vertexStartIndex;
    std::int32_t m_transformIndex;
    std::uint8_t m_indexType;
    const void* m_indices;           // only with kAccessIndices
    const void* m_vertexBuffer;      // only with kAccessVertexBuffer
    const void* m_material;
    std::int32_t m_sectionIndex;
};

struct hkMemoryMeshShape {
    // hkMeshShape::AccessFlags
    static constexpr std::uint8_t kAccessIndices = 1;
    static constexpr std::uint8_t kAccessVertexBuffer = 2;

    std::uint8_t pad0[0x8];
    const hkMeshSectionCinfo* m_sections;   // +0x08 (hkArray data)
    std::uint8_t padC[0x2C - 0xC];
    StringPtr m_name;   // +0x2C

    // Describes section `sectionIndex`; the index and vertex buffers are handed out
    // only when `accessFlags` asks for them (indices only if the section has some).
    void lockSection(int sectionIndex, std::uint8_t accessFlags, hkMeshSection& sectionOut) const;
    const char* getName() const;
    void setName(const char* name);
};

struct hkMemoryMeshTexture {
    std::uint8_t pad0[0x8];
    StringPtr m_filename;   // +0x8
    std::uint8_t padC[0xD];
    std::uint8_t m_hasMipMaps;   // +0x19
    std::int8_t m_filterMode;   // +0x1A
    std::int8_t m_usageHint;   // +0x1B

    const char* getFilename() const;
    void setFilename(const char* name);
    bool getHasMipMaps() const;
    int getFilterMode() const;
    int getUsageHint() const;
};

struct hkStorageSkinnedMeshShape {
    std::uint8_t pad0[0x20];
    StringPtr m_name;   // +0x20

    const char* getName() const;
    void setName(const char* name);
};

struct hkSkinnedRefMeshShape {
    std::uint8_t pad0[0x24];
    StringPtr m_name;   // +0x24

    const char* getName() const;
    void setName(const char* name);
};

// hkMemoryResourceHandle: a named, counted reference to a loaded object.
struct hkMemoryResourceHandle {
    std::uint8_t pad0[0x8];
    RefPtr<ReferencedObject> m_variant;   // +0x8
    StringPtr m_name;                     // +0xC

    void setName(const char* name);
    void setObject(ReferencedObject* object);
};

struct hkMemoryMeshVertexBuffer {
    std::uint8_t pad0[0x1A0];
    std::int32_t m_numVertices;   // +0x1A0
    std::uint8_t pad1A4[0x1];
    std::uint8_t m_isSharable;   // +0x1A5

    bool isSharable() const;
    int getNumVertices() const;
};

struct hkMultipleVertexBuffer {
    std::uint8_t pad0[0x141];
    std::uint8_t m_isSharable;   // +0x141

    bool isSharable() const;
};

struct DataClassInfo {
    std::uint8_t pad0[0x8];
    std::uint32_t m_name;   // +0x8

};

struct hkDataClassDict {
    std::uint8_t pad0[0x10];
    DataClassInfo* m_impl;   // +0x10

    std::uint32_t getName() const;
};

// One 16-byte member record of an hkDataObjectDict.
struct DataMemberRecord {
    std::uint32_t m_name;   // +0x0
    std::uint32_t m_type;   // +0x4
    std::uint32_t m_value;   // +0x8
    std::uint32_t m_extra;   // +0xC

};

// Declaration of one member in an hkDataClassDict (what an hkDataObject::MemberHandle
// points to).
struct DataClassMemberDecl {
    std::uint32_t m_name;      // +0x0 interned name
    std::uint8_t pad4[0xC];
    std::uint32_t m_type;      // +0x10
    std::uint32_t m_default;   // +0x14 non-zero when the class supplies a default value
};

// hkDataObject::Value: the object plus the member it refers to.
struct DataObjectValue {
    const void* m_impl;
    std::uint32_t m_handle;
};

// hkDataClass::MemberInfo as filled from a declaration.
struct DataMemberInfo {
    std::uint32_t m_name;
    std::uint32_t m_owner;     // not known from a bare declaration: 0
    std::uint32_t m_type;
    std::uint32_t m_default;
};

struct hkDataObjectDict {
    std::uint8_t pad0[0x10];
    DataMemberRecord* m_members;   // +0x10
    int m_numMembers;              // +0x14

    std::uint32_t getMemberName(int i) const;
    static int getNextMemberHandle(int handle);
    bool isValid(int iterator) const;
    DataObjectValue getMemberValue(int iterator) const;
    bool isSet(const DataClassMemberDecl* member) const;
    static void getMemberInfo(const DataClassMemberDecl* member, DataMemberInfo& infoOut);
};

struct MemberHandleRange {
    std::uint32_t first;   // +0x0
    std::uint32_t second;   // +0x4

    static MemberHandleRange make(std::uint32_t first);
};

struct StructArrayImplementation {
    static int getNextMemberHandle(int handle);
};

struct hkDataWorldDict {
    std::uint8_t pad0[0x10];
    std::uint32_t m_tracker;   // +0x10

    void* getTracker();
};

struct DataObjectHandle {
    std::uint8_t pad0[0x14];
    std::uint32_t m_userData;   // +0x14

    static void setUserData(DataObjectHandle** handle, std::uint32_t value);
};

struct DataSmallEnum16 {
    std::uint16_t value;   // +0x0

    static DataSmallEnum16 zero();
};

struct DataSmallEnum32 {
    std::uint32_t value;   // +0x0

    static DataSmallEnum32 one();
};

struct ArrayArrayImplementation {
    static float asReal(int);
};

// One 16-byte entry of hkpListShape::m_childInfo.
struct hkpListShapeChildInfo {
    const void* m_shape;   // +0x0
    std::uint32_t m_collisionFilterInfo;   // +0x4
    std::uint16_t m_shapeInfo;             // +0x8
    std::int16_t m_shapeSize;              // +0xA bytes the child needs on an SPU
    std::int32_t m_numChildShapes;         // +0xC
};

// hkpShape::CalcSizeForSpuInput as the list shape reads it.
struct CalcSizeForSpuInputView {
    bool midphaseAgent3Registered;
    bool isFixedOrKeyframed;
    bool hasDynamicMotionSaved;
};

struct hkpListShape {
    std::uint8_t pad0[0x10];
    const void* containerBase;   // +0x10: hkpShapeContainer vtable
    std::uint8_t pad14[0x4];
    hkpListShapeChildInfo* m_childInfo;   // +0x18
    std::int32_t m_childInfoSize;   // +0x1C
    std::uint8_t pad20[0x6];
    std::uint16_t m_numDisabledChildren;   // +0x26
    std::uint8_t pad28[0x28];
    std::uint32_t m_enabledChildren[8];   // +0x50: one bit per child, for the first 256

    static constexpr int kMaxDisableableChildren = 256;
    static constexpr std::uint32_t kInvalidKey = 0xFFFFFFFFu;
    bool isChildEnabled(int index) const;
    std::uint32_t getFirstKey() const;
    std::uint32_t getNextKey(std::uint32_t oldKey) const;
    static std::uint32_t getFirstKeyViaContainer(const void* const* container);
    static std::uint32_t getNextKeyViaContainer(const void* const* container, std::uint32_t oldKey);

    const void* getChildShape(int key) const;
    std::uint32_t getCollisionFilterInfo(int key) const;
    int getNumChildShapes() const;
    void setCollisionFilterInfo(int index, std::uint32_t filterInfo);
    // Clears the child's enabled bit (only the first 256 children can be disabled),
    // counting it as disabled if it was enabled.
    void disableChild(int index);
    // Bytes the list needs on an SPU, or -1 when it cannot go there (too many children,
    // or a child that cannot). Each child's size is recorded in its child info.
    int calcSizeForSpu(const struct CalcSizeForSpuInputView& input) const;

    // The same queries entered through the hkpShapeContainer base.
    static const hkpListShape* fromContainer(const void* const* container);
    static const void* getChildShapeViaContainer(const void* const* container, int key);
    static std::uint32_t getCollisionFilterInfoViaContainer(const void* const* container, int key);
    static int getNumChildShapesViaContainer(const void* const* container);
};

struct hkpSimpleMeshTriangle {
    std::uint32_t m_a;   // +0x0
    std::uint32_t m_b;   // +0x4
    std::uint32_t m_c;   // +0x8
    std::uint16_t m_weldingInfo;   // +0xC

};

struct hkpSimpleMeshShape {
    std::uint8_t pad0[0x24];
    hkpSimpleMeshTriangle* m_triangles;   // +0x24

    void setWeldingInfo(int key, std::uint16_t info);
};

struct hkpConvexListShape {
    std::uint8_t pad0[0x14];
    const void* containerBase;   // +0x14: hkpShapeContainer vtable
    std::uint8_t pad18[0x2C];
    const void** m_childShapes;   // +0x44
    std::int32_t m_numChildShapes;   // +0x48

    const void* getChildShape(int key) const;
    std::uint32_t getNextKey(std::uint32_t oldKey) const;
    static std::uint32_t getNextKeyViaContainer(const void* const* container, std::uint32_t oldKey);
    static const void* getChildShapeViaContainer(const void* const* container, int key);
};

struct hkpSingleShapeContainer {
    static std::uint32_t getNextKey(std::uint32_t);
};

struct hkp3AxisSweep {
    std::uint8_t pad0[0xA4];
    std::int32_t m_numMarkers;   // +0xA4

    int getNumMarkers() const;
};

struct hkpBroadPhase {
    std::uint8_t pad0[0xC];
    std::uint32_t m_caps;   // +0xC

    hkpBroadPhase* getCapabilityDelegate(std::uint32_t caps);
};

struct hkpAllCdBodyPairCollector {
    std::uint8_t pad0[0x4];
    std::uint8_t m_earlyOut;   // +0x4
    std::uint8_t pad5[0x7];
    std::int32_t m_hitsSize;   // +0xC

    void reset();
};

struct hkpFixedBufferCdPointCollector {
    std::uint8_t pad0[0x4];
    float m_earlyOutDistance;   // +0x4
    std::uint8_t pad8[0x28];
    std::int32_t m_numHits;   // +0x30

    void reset();
};

struct hkpClosestCdPointCollector {
    std::uint8_t pad0[0x4];
    float m_earlyOutDistance;   // +0x4
    std::uint8_t pad8[0x24];
    float m_hitDistance;   // +0x2C
    std::uint32_t m_hitBody;   // +0x30

    void reset();
};

struct hkpSimpleClosestContactCollector {
    std::uint8_t pad0[0x4];
    float m_earlyOutDistance;   // +0x4
    std::uint8_t m_hasHit;   // +0x8
    std::uint8_t pad9[0x23];
    float m_hitDistance;   // +0x2C

    void reset();
};

struct hkpConvexVerticesConnectivity {
    std::uint8_t pad0[0xC];
    std::int32_t m_numVerticesPerFaceSize;   // +0xC
    std::uint8_t pad10[0x8];
    std::int32_t m_vertexIndicesSize;   // +0x18

    void clear();
};

struct hkpSampledHeightFieldResolution {
    std::uint8_t pad0[0x8C];
    std::uint8_t m_value;   // +0x8C

};

struct HeightFieldByte {
    std::uint8_t value;   // +0x0

    static HeightFieldByte from(const hkpSampledHeightFieldResolution& shape);
};

struct hkpGskfAgent {
    std::uint8_t pad0[0x18];
    float m_timeOfSeparatingNormal;   // +0x18
    std::uint8_t pad1C[0x4];
    Vector4 m_separatingNormal;   // +0x20

    void invalidateTim();
};

struct hkpConvexPieceShape {
    std::uint8_t pad0[0x14];
    const void* containerBase;   // +0x14: hkpShapeContainer vtable
    const Vector4* m_vertices;   // +0x18
    std::uint8_t pad1C[0xC];
    std::int32_t m_numDisplayShapeKeys;   // +0x28: one key per triangle of the piece

    void getFirstVertex(Vector4& out) const;
    std::uint32_t getNextKey(std::uint32_t oldKey) const;
    static std::uint32_t getNextKeyViaContainer(const void* const* container, std::uint32_t oldKey);
};

// The word at +0x0C: flags, bits per subpart, and the material type in the high nibble of the last byte.
struct hkpBreakableMaterial {
    std::uint8_t pad0[0xC];
    std::uint16_t m_flags;   // +0xC
    std::uint8_t m_numBitsPerSubpart;   // +0xE
    std::uint8_t m_typeAndFlags;   // +0xF

    void setDefaultType();
    void setSimpleType();
    void setStaticCompoundType();
    void setListShapeType();
    void setExtendedMeshType();
    std::uint32_t getSubShapeId(std::uint32_t key) const;
    std::uint32_t getSubpartBits(std::uint32_t key) const;
};

struct hkpMotion {
    std::uint8_t pad0[0xD0];
    Vector4 m_linearVelocity;   // +0xD0
    Vector4 m_angularVelocity;   // +0xE0

    void setLinearVelocity(const Vector4& v);
    void setAngularVelocity(const Vector4& v);
};

struct hkpRigidBody {
    std::uint8_t pad0[0xE8];
    std::uint8_t m_motionType;   // +0xE8 hkpMotion::MotionType
    std::uint8_t pad1[0xF0 - 0xE9];
    std::uint32_t m_motion;   // +0xF0
    std::uint8_t pad2[0x1F8 - 0xF4];
    void* m_savedMotion = nullptr;   // +0x1F8 the dynamic motion kept while keyframed / fixed

    void* getMotion();
    // hkpEntity::getStoredDynamicMotion: the dynamic motion put aside while the body
    // is keyframed or fixed; null for a body that is dynamic.
    void* getStoredDynamicMotion() const;
};

struct hkpShapePhantom {
    std::uint8_t pad0[0xA0];
    std::uint32_t m_motionState;   // +0xA0

    void* getMotionState();
};

struct hkpNullContactMgrFactory {
    std::uint8_t pad0[0x8];
    std::uint32_t m_contactMgr;   // +0x8

    void* createContactMgr();
};

struct hkpMultiThreadedSimulation {
    std::uint8_t pad0[0xE8];
    std::uint32_t m_value;   // +0xE8

    void getValue(std::uint32_t* out) const;
    void setValue(const std::uint32_t* in);
};

struct hkpDeferredConstraintOwner {
    std::uint8_t pad0[0x20];
    std::int32_t m_numConstraints;   // +0x20
    std::uint8_t pad24[0xC];
    void* m_lastConstraint;   // +0x30
    std::uint8_t pad34[0x1C];
    std::int32_t m_callbackRequestForAddConstraint;   // +0x50

    // The parts of a constraint instance a callback request touches.
    struct ConstraintInternalView {
        std::uint8_t pad0[0x12];
        std::uint8_t m_callbackRequest;   // +0x12
    };
    struct ConstraintInstanceView {
        std::uint8_t pad0[0x30];
        ConstraintInternalView* m_internal;   // +0x30 (null until the constraint is added)
    };

    void addConstraint(void* constraint);
    void removeConstraint(void* constraint);
    // hkpConstraintOwner::addCallbackRequest: a constraint already in the solver
    // carries the request itself; one still waiting to be added leaves it with the
    // owner for when it is.
    void addCallbackRequest(ConstraintInstanceView* constraint, int request);
};

struct IslandFlags {
    std::uint8_t pad0[0x12];
    std::uint8_t m_flags;   // +0x12

};

struct IslandOwner {
    std::uint8_t pad0[0x30];
    IslandFlags* m_island;   // +0x30

};

struct hkpSimulationIsland {
    static void markEntity(IslandOwner* entity, std::uint8_t flags);
};

// hkpConstraintInfo: the solver resources a set of constraints needs.
struct hkpConstraintInfo {
    int m_maxSizeOfSchema;
    int m_sizeOfSchemas;
    int m_numSolverResults;
    int m_numSolverElemTemps;
};

// hkpConstraintOwner as island merging sees it: its constraint info at +0x8.
struct hkpConstraintOwnerInfo {
    std::uint8_t header[0x8];
    hkpConstraintInfo m_constraintInfo;   // +0x8

    // Adds another owner's needs to this one's (largest schema, summed totals),
    // as when two islands merge.
    void mergeConstraintInfo(const hkpConstraintOwnerInfo& other);
};

struct hkpLinearParametricCurve {
    std::uint8_t pad0[0xC];
    std::uint8_t m_closedLoop;   // +0xC

    static float getStart();
};

struct CurveByte {
    std::uint8_t value;   // +0x0

    static CurveByte isClosedLoop(const hkpLinearParametricCurve& c);
};

struct hkStatsAllocator {
    std::uint8_t pad0[0x40];
    std::int32_t m_inUse;   // +0x40
    std::int32_t m_peakInUse;   // +0x44

    void resetPeakMemoryStatistics();
};

struct hkSolverAllocator {
    std::uint8_t pad0[0x4];
    std::int32_t m_bufferStart;   // +0x4
    std::int32_t m_bufferEnd;   // +0x8
    std::int32_t m_currentEnd;   // +0xC
    std::uint8_t pad10[0x4];
    std::int32_t m_peakUse;   // +0x14

    void resetPeakMemoryStatistics();
    // Whether the solver buffer is large enough for one block of numBytes.
    bool canAllocSingleBlock(int numBytes) const;
    // Buffer size, used part (start..current), free part and the peak use.
    void getMemoryStatistics(MemoryStatistics& stats) const;
};

struct hkTypeManager {
    std::uint8_t pad0[0x18];
    std::uint32_t m_value18;   // +0x18

    std::uint32_t slot18() const;
};

// Object hkaAnimationControl points to at +0x0C of its binding (the animation).
struct hkaAnimationBinding {
    std::uint8_t pad0[0x10];
    std::uint32_t m_value10;   // +0x10
    std::int32_t m_value14;   // +0x14

};

// Object hkaAnimationControl points to at +0x28 (its animation binding).
struct hkaControlBinding {
    std::uint8_t pad0[0x6];
    std::uint16_t m_numberOfPoses;   // +0x6
    std::uint8_t pad8[0x4];
    hkaAnimationBinding* m_animation;   // +0xC
    std::uint32_t m_value10;   // +0x10
    std::int32_t m_numTransformTracks;   // +0x14
    std::uint8_t pad18[0x4];
    std::uint32_t m_value1C;   // +0x1C
    std::int32_t m_numFloatTracks;   // +0x20

};

// NOTE: slots read counts through the binding; names follow the 2011.3 control API where clear.
struct hkaAnimationControl {
    std::uint8_t pad0[0x28];
    hkaControlBinding* m_binding;   // +0x28

    int slot11() const;
    std::uint32_t slot12() const;
    int slot13() const;
    std::uint32_t slot14() const;
    int slot10() const;
    std::uint32_t slot9() const;
};

struct hkaQuantizedAnimation {
    std::uint8_t pad0[0x28];
    hkaControlBinding* m_data;   // +0x28

    int getNumberOfPoses() const;
};

} // namespace hk::small

#include "middleware/havok/hkSmallVirtuals.h"
#include "middleware/havok/hkVertexFormat.h"
#include "middleware/havok/hkShapeContainer.h"
#include <cstddef>
#include <cstring>

#include <cfloat>

namespace hk::small {

// name of the frame
// @func 0x007EE370 hkSimpleLocalFrame::getName
const char* hkSimpleLocalFrame::getName() const
{
    return m_name.cString();
}

// child frame i (m_children array)
// @func 0x007EE868 hkSimpleLocalFrame::getChildFrame
void* hkSimpleLocalFrame::getChildFrame(int i) const
{
    return m_children[i];
}

// @func 0x007FF1F4 hkMemoryResourceContainer::getName
const char* hkMemoryResourceContainer::getName() const
{
    return m_name.cString();
}

// @func 0x00855CA0 hkxBlobMeshShape::getName
const char* hkxBlobMeshShape::getName() const
{
    return m_name.cString();
}

// gun name (same slot in hkpBallGun and hkpGravityGun, which inherit it)
// @func 0x009E0B98 hkpFirstPersonGun::getName
const char* hkpFirstPersonGun::getName() const
{
    return m_name.cString();
}

// @func 0x00A07E54 hkMemoryMeshBody::getName
const char* hkMemoryMeshBody::getName() const
{
    return m_name.cString();
}

// @func 0x00A07EB4 hkMemoryMeshBody::getVertexBuffer
void* hkMemoryMeshBody::getVertexBuffer(int i) const
{
    return m_vertexBuffers[i];
}

// NOTE: three counts read from the mesh shape the body refers to
// @func 0x00A07EE4 hkMemoryMeshBody::slot12
std::uint32_t hkMemoryMeshBodyRef::slot12() const
{
    return m_shapeInfo->m_value20;
}

// @func 0x00A07ED8 hkMemoryMeshBody::slot13
std::uint32_t hkMemoryMeshBodyRef::slot13() const
{
    return m_shapeInfo->m_value2C;
}

// @func 0x00A07ECC hkMemoryMeshBody::slot14
std::uint32_t hkMemoryMeshBodyRef::slot14() const
{
    return m_shapeInfo->m_value38;
}

// @func 0x00A083D4 hkMemoryMeshMaterial::getName
const char* hkMemoryMeshMaterial::getName() const
{
    return m_name.cString();
}

// @func 0x00A083EC hkMemoryMeshMaterial::getTexture
void* hkMemoryMeshMaterial::getTexture(int i) const
{
    return m_textures[i];
}

// @func 0x00A08500 hkMemoryMeshMaterial::equals
bool hkMemoryMeshMaterial::equals(const hkMemoryMeshMaterial* other) const
{
    if (!other)
        return false;
    const char* name = m_name.cString();
    const char* otherName = other->m_name.cString();
    if ((name == nullptr) != (otherName == nullptr))
        return false;
    if (name && std::strcmp(name, otherName) != 0)
        return false;
    if (m_numTextures != other->m_numTextures)
        return false;
    for (int i = m_numTextures - 1; i >= 0; --i) {
        if (m_textures[i] != other->m_textures[i])
            return false;
    }
    for (int c = 0; c < 4; ++c) {
        for (int k = 0; k < 4; ++k) {
            if (m_colors[c][k] != other->m_colors[c][k])
                return false;
        }
    }
    return true;
}

// @func 0x00A08B94 hkMemoryMeshShape::lockSection
void hkMemoryMeshShape::lockSection(int sectionIndex, std::uint8_t accessFlags, hkMeshSection& sectionOut) const
{
    const hkMeshSectionCinfo& section = m_sections[sectionIndex];
    sectionOut.m_primitiveType = section.m_primitiveType;
    sectionOut.m_numPrimitives = section.m_numPrimitives;
    sectionOut.m_numIndices = hk::MeshPrimitiveUtil::calculateNumIndices(
        hk::MeshPrimitiveUtil::PrimitiveType(section.m_primitiveType), section.m_numPrimitives);
    sectionOut.m_vertexStartIndex = section.m_vertexStartIndex;
    sectionOut.m_indexType = section.m_indexType;
    sectionOut.m_transformIndex = section.m_transformIndex;
    sectionOut.m_vertexBuffer = (accessFlags & kAccessVertexBuffer) ? section.m_vertexBuffer : nullptr;
    sectionOut.m_indices = ((accessFlags & kAccessIndices) && section.m_indexType != 0) ? section.m_indices : nullptr;
    sectionOut.m_material = section.m_material;
    sectionOut.m_sectionIndex = sectionIndex;
}

// @func 0x00A08B58 hkMemoryMeshShape::getName
const char* hkMemoryMeshShape::getName() const
{
    return m_name.cString();
}

// @func 0x00A091A8 hkMemoryMeshTexture::getFilename
const char* hkMemoryMeshTexture::getFilename() const
{
    return m_filename.cString();
}

// @func 0x00A091B4 hkMemoryMeshTexture::getHasMipMaps
bool hkMemoryMeshTexture::getHasMipMaps() const
{
    return m_hasMipMaps != 0;
}

// @func 0x00A09220 hkMemoryMeshTexture::getFilterMode
int hkMemoryMeshTexture::getFilterMode() const
{
    return m_filterMode;
}

// @func 0x00A09238 hkMemoryMeshTexture::getUsageHint
int hkMemoryMeshTexture::getUsageHint() const
{
    return m_usageHint;
}

// @func 0x00A0D100 hkStorageSkinnedMeshShape::getName
const char* hkStorageSkinnedMeshShape::getName() const
{
    return m_name.cString();
}

// @func 0x00A0E488 hkSkinnedRefMeshShape::getName
const char* hkSkinnedRefMeshShape::getName() const
{
    return m_name.cString();
}

// @func 0x00A09554 hkMemoryMeshVertexBuffer::isSharable
bool hkMemoryMeshVertexBuffer::isSharable() const
{
    return m_isSharable != 0;
}

// @func 0x00A09438 hkMemoryMeshVertexBuffer::getNumVertices
int hkMemoryMeshVertexBuffer::getNumVertices() const
{
    return m_numVertices;
}

// @func 0x00A0A1C8 hkMultipleVertexBuffer::isSharable
bool hkMultipleVertexBuffer::isSharable() const
{
    return m_isSharable != 0;
}

// returns the name stored in the class implementation it wraps
// @func 0x0080EFC8 hkDataClassDict::getName
std::uint32_t hkDataClassDict::getName() const
{
    return m_impl->m_name;
}

// @func 0x008103AC hkDataObjectDict::getMemberName
std::uint32_t hkDataObjectDict::getMemberName(int i) const
{
    return m_members[i].m_name;
}

// member handles are plain indices
// @func 0x0080F008 hkDataObjectDict::getNextMemberHandle
int hkDataObjectDict::getNextMemberHandle(int handle)
{
    return handle + 1;
}

// iterators run over the member records in order
// @func 0x00810794 hkDataObjectDict::isValid
bool hkDataObjectDict::isValid(int iterator) const
{
    return iterator < m_numMembers;
}

// @func 0x00810CB0 hkDataObjectDict::getMemberValue
DataObjectValue hkDataObjectDict::getMemberValue(int iterator) const
{
    return DataObjectValue{this, m_members[iterator].m_name};
}

// a member counts as set if the class gives it a default or the object stores a value
// @func 0x00810720 hkDataObjectDict::isSet
bool hkDataObjectDict::isSet(const DataClassMemberDecl* member) const
{
    if (member->m_default != 0)
        return true;
    for (int i = 0; i < m_numMembers; ++i) {
        if (m_members[i].m_name == member->m_name)
            return true;
    }
    return false;
}

// NOTE: name by behaviour (vtable slot 26): copies a declaration into a MemberInfo.
// @func 0x008108FC hkDataObjectDict::getMemberInfo
void hkDataObjectDict::getMemberInfo(const DataClassMemberDecl* member, DataMemberInfo& infoOut)
{
    infoOut.m_name = member->m_name;
    infoOut.m_owner = 0;
    infoOut.m_type = member->m_type;
    infoOut.m_default = member->m_default;
}

// a (value, 0) pair returned by value
// @func 0x0080EFE8 hkDataObjectDict::getMemberHandle
// @func 0x0080FB40 StructArrayImplementation::getMemberHandle
MemberHandleRange MemberHandleRange::make(std::uint32_t first)
{
    return MemberHandleRange{first, 0};
}

// @func 0x0080FB60 StructArrayImplementation::getNextMemberHandle
int StructArrayImplementation::getNextMemberHandle(int handle)
{
    return handle + 1;
}

// address of the embedded object tracker
// @func 0x0080EFB4 hkDataWorldDict::getTracker
void* hkDataWorldDict::getTracker()
{
    return &m_tracker;
}

// stores a value in the object a handle refers to
// @func 0x00810384 hkDataWorldDict::setUserData
void DataObjectHandle::setUserData(DataObjectHandle** handle, std::uint32_t value)
{
    (*handle)->m_userData = value;
}

// type descriptor returned by value: always the "void" type (shared by Array/Vec/BasicArrayImplementation)
// @func 0x0080EF3C ArrayArrayImplementation::getType
DataSmallEnum16 DataSmallEnum16::zero()
{
    return DataSmallEnum16{0};
}

// returns the enumerator 1 by value (dictionary-backed world)
// @func 0x0080FE44 hkDataWorldDict::getContents
DataSmallEnum32 DataSmallEnum32::one()
{
    return DataSmallEnum32{1};
}

// nested arrays have no real value (slot shared with Vec/BasicArrayImplementation)
// @func 0x0080EF30 ArrayArrayImplementation::asReal
float ArrayArrayImplementation::asReal(int)
{
    return 0.0f;
}

// @func 0x00893AD8 hkpListShape::getChildShape
const void* hkpListShape::getChildShape(int key) const
{
    return m_childInfo[key].m_shape;
}

// @func 0x00893AB8 hkpListShape::getCollisionFilterInfo
std::uint32_t hkpListShape::getCollisionFilterInfo(int key) const
{
    return m_childInfo[key].m_collisionFilterInfo;
}

// @func 0x00893AF0 hkpListShape::setCollisionFilterInfo
void hkpListShape::setCollisionFilterInfo(int index, std::uint32_t filterInfo)
{
    const_cast<hkpListShapeChildInfo&>(m_childInfo[index]).m_collisionFilterInfo = filterInfo;
}

// @func 0x008938D8 hkpListShape::disableChild
void hkpListShape::disableChild(int index)
{
    std::uint32_t& word = m_enabledChildren[index >> 5];
    const std::uint32_t cleared = word & ~(1u << (index & 31));
    if (cleared == word)
        return;
    word = cleared;
    ++m_numDisabledChildren;
}

// @func 0x00893940 hkpListShape::calcSizeForSpu
int hkpListShape::calcSizeForSpu(const CalcSizeForSpuInputView& input) const
{
    constexpr int kMaxChildrenForMidphaseAgent3 = 252;
    constexpr int kMaxChildren = 1022;
    constexpr int kChildBufferSize = 256;
    constexpr int kListShapeSize = 0x70;
    if (input.midphaseAgent3Registered && !input.isFixedOrKeyframed && m_childInfoSize > kMaxChildrenForMidphaseAgent3)
        return -1;
    if (m_childInfoSize > kMaxChildren)
        return -1;
    hk::CalcSizeForSpuInput childInput;
    childInput.midphaseAgent3Registered = input.midphaseAgent3Registered;
    childInput.isFixedOrKeyframed = input.isFixedOrKeyframed;
    childInput.hasDynamicMotionSaved = input.hasDynamicMotionSaved;
    for (int i = 0; i < m_childInfoSize; ++i) {
        hkpListShapeChildInfo& info = m_childInfo[i];
        const int size = static_cast<const hk::Shape*>(info.m_shape)->calcSizeForSpu(childInput, kChildBufferSize);
        info.m_shapeSize = std::int16_t(size);
        info.m_numChildShapes = m_childInfoSize;
        if (std::int16_t(size) == -1)
            return -1;
    }
    return kListShapeSize;
}

// children minus the disabled ones
// @func 0x00893928 hkpListShape::getNumChildShapes
int hkpListShape::getNumChildShapes() const
{
    return m_childInfoSize - m_numDisabledChildren;
}

// @func 0x00894AE0 hkpSimpleMeshShape::setWeldingInfo
void hkpSimpleMeshShape::setWeldingInfo(int key, std::uint16_t info)
{
    m_triangles[key].m_weldingInfo = info;
}

// @func 0x008A22A8 hkpConvexListShape::getChildShape
const void* hkpConvexListShape::getChildShape(int key) const
{
    return m_childShapes[key];
}

// one child only: there is never a next key (HK_INVALID_SHAPE_KEY)
// @func 0x0088CADC hkpSingleShapeContainer::getNextKey
std::uint32_t hkpSingleShapeContainer::getNextKey(std::uint32_t)
{
    return 0xFFFFFFFFu;
}

// the marker array keeps one sentinel entry
// @func 0x00868218 hkp3AxisSweep::getNumMarkers
int hkp3AxisSweep::getNumMarkers() const
{
    return m_numMarkers - 1;
}

// this broad phase if it supports one of the given capabilities (also hkp3AxisSweep)
// @func 0x008680B0 hkpBroadPhase::getCapabilityDelegate
hkpBroadPhase* hkpBroadPhase::getCapabilityDelegate(std::uint32_t caps)
{
    return (caps & m_caps) ? this : nullptr;
}

// @func 0x008866C0 hkpAllCdBodyPairCollector::reset
void hkpAllCdBodyPairCollector::reset()
{
    m_earlyOut = 0;
    m_hitsSize = 0;
}

// @func 0x00888834 hkpFixedBufferCdPointCollector::reset
void hkpFixedBufferCdPointCollector::reset()
{
    m_earlyOutDistance = FLT_MAX;
    m_numHits = 0;
}

// @func 0x008ED700 hkpClosestCdPointCollector::reset
void hkpClosestCdPointCollector::reset()
{
    m_earlyOutDistance = FLT_MAX;
    m_hitBody = 0;
    m_hitDistance = FLT_MAX;
}

// @func 0x008ED7E0 hkpSimpleClosestContactCollector::reset
void hkpSimpleClosestContactCollector::reset()
{
    m_earlyOutDistance = FLT_MAX;
    m_hasHit = 0;
    m_hitDistance = FLT_MAX;
}

// empties both arrays (keeps their storage)
// @func 0x0089C504 hkpConvexVerticesConnectivity::clear
void hkpConvexVerticesConnectivity::clear()
{
    m_vertexIndicesSize = 0;
    m_numVerticesPerFaceSize = 0;
}

// returns, by value, the one-byte setting the sampled height field keeps at +0x8C (NOTE: likely its weld/collision setting)
// @func 0x008A7988 hkpCompressedSampledHeightFieldShape::getCollisionFilterByte
// @func 0x008B1AB0 hkpStorageSampledHeightFieldShape::getCollisionFilterByte
HeightFieldByte HeightFieldByte::from(const hkpSampledHeightFieldResolution& shape)
{
    return HeightFieldByte{shape.m_value};
}

// forgets the cached separating normal (also hkpGskfAgent, hkpPredGskfAgent)
// @func 0x008F1228 hkpGskBaseAgent::invalidateTim
void hkpGskfAgent::invalidateTim()
{
    m_timeOfSeparatingNormal = -1.0f;
    m_separatingNormal = Vector4{};
}

// NOTE: slot 18 (getSupportingVertex-style fallback)
// @func 0x008A36E0 hkpConvexPieceShape::getFirstVertex
void hkpConvexPieceShape::getFirstVertex(Vector4& out) const
{
    out = *m_vertices;
}

// base / multi material: type 0 (same slot in hkpBreakableMultiMaterial)
// @func 0x00982CB0 hkpBreakableMaterial::setDefaultType
void hkpBreakableMaterial::setDefaultType()
{
    m_typeAndFlags = static_cast<std::uint8_t>((m_typeAndFlags & 0x0Fu) | (0u << 4));
}

// @func 0x0091A004 hkpSimpleBreakableMaterial::setSimpleType
void hkpBreakableMaterial::setSimpleType()
{
    m_typeAndFlags = static_cast<std::uint8_t>((m_typeAndFlags & 0x0Fu) | (1u << 4));
}

// @func 0x00918BF8 hkpStaticCompoundShapeBreakableMaterial::setStaticCompoundType
void hkpBreakableMaterial::setStaticCompoundType()
{
    m_typeAndFlags = static_cast<std::uint8_t>((m_typeAndFlags & 0x0Fu) | (2u << 4));
}

// @func 0x00919C80 hkpListShapeBreakableMaterial::setListShapeType
void hkpBreakableMaterial::setListShapeType()
{
    m_typeAndFlags = static_cast<std::uint8_t>((m_typeAndFlags & 0x0Fu) | (3u << 4));
}

// @func 0x00919250 hkpExtendedMeshShapeBreakableMaterial::setExtendedMeshType
void hkpBreakableMaterial::setExtendedMeshType()
{
    m_typeAndFlags = static_cast<std::uint8_t>((m_typeAndFlags & 0x0Fu) | (4u << 4));
}

// instance part of a shape key
// @func 0x0091870C hkpStaticCompoundShapeBreakableMaterial::getSubShapeId
std::uint32_t hkpBreakableMaterial::getSubShapeId(std::uint32_t key) const
{
    return key >> m_numBitsPerSubpart;
}

// subpart bits of a shape key
// @func 0x009192C0 hkpExtendedMeshShapeBreakableMaterial::getSubpartBits
std::uint32_t hkpBreakableMaterial::getSubpartBits(std::uint32_t key) const
{
    return key & (0xFFFFFFFFu << m_numBitsPerSubpart);
}

// (also hkpMaxSizeMotion, hkpThinBoxMotion)
// @func 0x00922900 hkpMotion::setLinearVelocity
void hkpMotion::setLinearVelocity(const Vector4& v)
{
    m_linearVelocity = v;
}

// @func 0x00922B5C hkpMotion::setAngularVelocity
void hkpMotion::setAngularVelocity(const Vector4& v)
{
    m_angularVelocity = v;
}

// the embedded motion object
// @func 0x0091D65C hkpRigidBody::getMotion
void* hkpRigidBody::getMotion()
{
    return &m_motion;
}

// @func 0x0091D668 hkpEntity::getStoredDynamicMotion
void* hkpRigidBody::getStoredDynamicMotion() const
{
    constexpr std::uint8_t kKeyframed = 4, kFixed = 5;
    return (m_motionType == kKeyframed || m_motionType == kFixed) ? m_savedMotion : nullptr;
}

// (also hkpCachingShapePhantom)
// @func 0x00929E38 hkpShapePhantom::getMotionState
void* hkpShapePhantom::getMotionState()
{
    return &m_motionState;
}

// hands out its single embedded null contact manager
// @func 0x0092D290 hkpNullContactMgrFactory::createContactMgr
void* hkpNullContactMgrFactory::createContactMgr()
{
    return &m_contactMgr;
}

// NOTE: member at +0xE8 copied out / in by slots 10 and 11
// @func 0x00955668 hkpMultiThreadedSimulation::getValue
void hkpMultiThreadedSimulation::getValue(std::uint32_t* out) const
{
    *out = m_value;
}

// @func 0x00955674 hkpMultiThreadedSimulation::setValue
void hkpMultiThreadedSimulation::setValue(const std::uint32_t* in)
{
    m_value = *in;
}

// only records the request; applied later
// @func 0x0095C1A8 hkpDeferredConstraintOwner::addConstraint
void hkpDeferredConstraintOwner::addConstraint(void* constraint)
{
    m_lastConstraint = constraint;
    ++m_numConstraints;
}

// @func 0x0095C160 hkpDeferredConstraintOwner::removeConstraint
void hkpDeferredConstraintOwner::removeConstraint(void* constraint)
{
    m_lastConstraint = constraint;
    --m_numConstraints;
}

// @func 0x0095C174 hkpConstraintOwner::addCallbackRequest
void hkpDeferredConstraintOwner::addCallbackRequest(ConstraintInstanceView* constraint, int request)
{
    if (constraint->m_internal)
        constraint->m_internal->m_callbackRequest |= std::uint8_t(request);
    else
        m_callbackRequestForAddConstraint |= request;
}

// sets flags on the island an entity belongs to
// @func 0x009864E4 hkpSimulationIsland::markEntity
void hkpSimulationIsland::markEntity(IslandOwner* entity, std::uint8_t flags)
{
    entity->m_island->m_flags |= flags;
}

// @func 0x009864F8 hkpConstraintOwner::mergeConstraintInfo
void hkpConstraintOwnerInfo::mergeConstraintInfo(const hkpConstraintOwnerInfo& other)
{
    hkpConstraintInfo& info = m_constraintInfo;
    const hkpConstraintInfo& add = other.m_constraintInfo;
    if (add.m_maxSizeOfSchema > info.m_maxSizeOfSchema)
        info.m_maxSizeOfSchema = add.m_maxSizeOfSchema;
    info.m_sizeOfSchemas += add.m_sizeOfSchemas;
    info.m_numSolverResults += add.m_numSolverResults;
    info.m_numSolverElemTemps += add.m_numSolverElemTemps;
}

// curves start at parameter 0
// @func 0x0090D26C hkpLinearParametricCurve::getStart
float hkpLinearParametricCurve::getStart()
{
    return 0.0f;
}

// returned by value
// @func 0x0090D258 hkpLinearParametricCurve::isClosedLoop
CurveByte CurveByte::isClosedLoop(const hkpLinearParametricCurve& c)
{
    return CurveByte{c.m_closedLoop};
}

// @func 0x007FDEF8 hkStatsAllocator::resetPeakMemoryStatistics
void hkStatsAllocator::resetPeakMemoryStatistics()
{
    m_peakInUse = m_inUse;
}

// @func 0x007FD2F4 hkSolverAllocator::resetPeakMemoryStatistics
void hkSolverAllocator::resetPeakMemoryStatistics()
{
    m_peakUse = m_currentEnd - m_bufferStart;
}

// @func 0x007FD2B8 hkSolverAllocator::getMemoryStatistics
void hkSolverAllocator::getMemoryStatistics(MemoryStatistics& stats) const
{
    stats.allocated = m_bufferEnd - m_bufferStart;
    stats.inUse = m_currentEnd - m_bufferStart;
    stats.peakInUse = m_peakUse;
    stats.available = m_bufferEnd - m_currentEnd;
}

// @func 0x007FD294 hkSolverAllocator::canAllocSingleBlock
bool hkSolverAllocator::canAllocSingleBlock(int numBytes) const
{
    return m_bufferEnd - m_bufferStart >= numBytes;
}

// @func 0x00849900 hkTypeManager::slot18
std::uint32_t hkTypeManager::slot18() const
{
    return m_value18;
}

// @func 0x00A4AF1C hkaAnimationControl::slot11
int hkaAnimationControl::slot11() const
{
    return m_binding->m_numTransformTracks;
}

// @func 0x00A4AF2C hkaAnimationControl::slot12
std::uint32_t hkaAnimationControl::slot12() const
{
    return m_binding->m_value10;
}

// (also hkaDefaultAnimationControl)
// @func 0x00A4B1FC hkaAnimationControl::slot13
int hkaAnimationControl::slot13() const
{
    return m_binding->m_numFloatTracks;
}

// (also hkaDefaultAnimationControl)
// @func 0x00A4B20C hkaAnimationControl::slot14
std::uint32_t hkaAnimationControl::slot14() const
{
    return m_binding->m_value1C;
}

// @func 0x00A4B1D4 hkaAnimationControl::slot10
// @func 0x00A4BD74 hkaDefaultAnimationControl::slot10
int hkaAnimationControl::slot10() const
{
    return m_binding->m_animation->m_value14;
}

// @func 0x00A4B1E8 hkaAnimationControl::slot9
std::uint32_t hkaAnimationControl::slot9() const
{
    return m_binding->m_animation->m_value10;
}

// pose count from the quantized data header
// @func 0x00A5B198 hkaQuantizedAnimation::getNumberOfPoses
int hkaQuantizedAnimation::getNumberOfPoses() const
{
    return m_data->m_numberOfPoses;
}


// Shape-container queries entered through the hkpShapeContainer base subobject (the
// original this-adjusting thunks).
const hkpListShape* hkpListShape::fromContainer(const void* const* container)
{
    return reinterpret_cast<const hkpListShape*>(reinterpret_cast<const char*>(container) -
                                                 offsetof(hkpListShape, containerBase));
}

// @func 0x00893AD0 hkpListShape::getChildShape (thunk via hkpShapeContainer)
const void* hkpListShape::getChildShapeViaContainer(const void* const* container, int key)
{
    return fromContainer(container)->getChildShape(key);
}

// @func 0x00893AB0 hkpListShape::getCollisionFilterInfo (thunk via hkpShapeContainer)
std::uint32_t hkpListShape::getCollisionFilterInfoViaContainer(const void* const* container, int key)
{
    return fromContainer(container)->getCollisionFilterInfo(key);
}

// @func 0x00893920 hkpListShape::getNumChildShapes (thunk via hkpShapeContainer)
int hkpListShape::getNumChildShapesViaContainer(const void* const* container)
{
    return fromContainer(container)->getNumChildShapes();
}

// @func 0x008A22A0 hkpConvexListShape::getChildShape (thunk via hkpShapeContainer)
const void* hkpConvexListShape::getChildShapeViaContainer(const void* const* container, int key)
{
    auto* self = reinterpret_cast<const hkpConvexListShape*>(reinterpret_cast<const char*>(container) -
                                                             offsetof(hkpConvexListShape, containerBase));
    return self->getChildShape(key);
}


// Children past the first 256 cannot be disabled.
bool hkpListShape::isChildEnabled(int index) const
{
    if (index >= kMaxDisableableChildren)
        return true;
    return (m_enabledChildren[index >> 5] >> (index & 31)) & 1;
}

// Shape keys are child indices; disabled children are skipped.
// @func 0x008941F0 hkpListShape::getFirstKey
std::uint32_t hkpListShape::getFirstKey() const
{
    return getNextKey(kInvalidKey); // kInvalidKey + 1 == 0
}

// @func 0x00893838 hkpListShape::getNextKey
std::uint32_t hkpListShape::getNextKey(std::uint32_t oldKey) const
{
    for (int key = int(oldKey + 1); key < m_childInfoSize; ++key) {
        if (isChildEnabled(key))
            return std::uint32_t(key);
    }
    return kInvalidKey;
}

// @func 0x008941E8 hkpListShape::getFirstKey (thunk via hkpShapeContainer)
std::uint32_t hkpListShape::getFirstKeyViaContainer(const void* const* container)
{
    return fromContainer(container)->getFirstKey();
}

// @func 0x00893830 hkpListShape::getNextKey (thunk via hkpShapeContainer)
std::uint32_t hkpListShape::getNextKeyViaContainer(const void* const* container, std::uint32_t oldKey)
{
    return fromContainer(container)->getNextKey(oldKey);
}


// Keys are child indices 0..n-1.
// @func 0x008A2118 hkpConvexListShape::getNextKey
std::uint32_t hkpConvexListShape::getNextKey(std::uint32_t oldKey) const
{
    int key = int(oldKey) + 1;
    return key < m_numChildShapes ? std::uint32_t(key) : 0xFFFFFFFFu;
}

// @func 0x008A2110 hkpConvexListShape::getNextKey (thunk via hkpShapeContainer)
std::uint32_t hkpConvexListShape::getNextKeyViaContainer(const void* const* container, std::uint32_t oldKey)
{
    auto* self = reinterpret_cast<const hkpConvexListShape*>(reinterpret_cast<const char*>(container) -
                                                             offsetof(hkpConvexListShape, containerBase));
    return self->getNextKey(oldKey);
}

// @func 0x008A377C hkpConvexPieceShape::getNextKey
std::uint32_t hkpConvexPieceShape::getNextKey(std::uint32_t oldKey) const
{
    int key = int(oldKey) + 1;
    return key < m_numDisplayShapeKeys ? std::uint32_t(key) : 0xFFFFFFFFu;
}

// @func 0x008A3774 hkpConvexPieceShape::getNextKey (thunk via hkpShapeContainer)
std::uint32_t hkpConvexPieceShape::getNextKeyViaContainer(const void* const* container, std::uint32_t oldKey)
{
    auto* self = reinterpret_cast<const hkpConvexPieceShape*>(reinterpret_cast<const char*>(container) -
                                                              offsetof(hkpConvexPieceShape, containerBase));
    return self->getNextKey(oldKey);
}


// @func 0x00A07E88 hkMemoryMeshBody::setName
void hkMemoryMeshBody::setName(const char* name) { m_name = name; }
// @func 0x00A0843C hkMemoryMeshMaterial::setName
void hkMemoryMeshMaterial::setName(const char* name) { m_name = name; }
// @func 0x00A08B68 hkMemoryMeshShape::setName
void hkMemoryMeshShape::setName(const char* name) { m_name = name; }
// @func 0x00A0D17C hkStorageSkinnedMeshShape::setName
void hkStorageSkinnedMeshShape::setName(const char* name) { m_name = name; }
// @func 0x00A0E49C hkSkinnedRefMeshShape::setName
void hkSkinnedRefMeshShape::setName(const char* name) { m_name = name; }
// @func 0x007FF09C hkMemoryResourceHandle::setName
void hkMemoryResourceHandle::setName(const char* name) { m_name = name; }
// @func 0x007FF1A4 hkMemoryResourceHandle::setObject
void hkMemoryResourceHandle::setObject(ReferencedObject* object) { m_variant = object; }
// @func 0x00A09250 hkMemoryMeshTexture::setFilename
void hkMemoryMeshTexture::setFilename(const char* name) { m_filename = name; }

} // namespace hk::small

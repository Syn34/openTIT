#include "middleware/havok/hkFieldAccessors.h"
#include <cstddef>

namespace hk::accessors {

// returns the member at +0xC
// @func 0x0080EFC0 hkDataClassDict::slot2
std::uint32_t hkDataClassDict::slot2() const { return fieldC; }

// returns the member at +0x14
// @func 0x0080EFD4 hkDataClassDict::slot4
std::int32_t hkDataClassDict::slot4() const { return field14; }

// returns the member at +0x18
// @func 0x0080FB98 hkDataClassDict::slot5
std::uint32_t hkDataClassDict::slot5() const { return field18; }

// returns the member at +0x2C
// @func 0x0080FBA0 hkDataClassDict::slot7
std::int32_t hkDataClassDict::slot7() const { return field2C; }

// returns the member at +0xC
// @func 0x00810C50 hkDataObjectDict::getClass
std::uint32_t hkDataObjectDict::getClass() const { return fieldC; }

// returns the member at +0x1C
// @func 0x0080EFE0 hkDataObjectDict::slot28
std::uint32_t hkDataObjectDict::slot28() const { return field1C; }

// returns the member at +0x8 (slot shared with: hkDynamicClassNameRegistry)
// @func 0x008019B0 hkDefaultClassNameRegistry::slot4
std::uint32_t hkDefaultClassNameRegistry::slot4() const { return field8; }

// stores its argument in the member at +0x8 (slot shared with: hkDynamicClassNameRegistry)
// @func 0x008019B8 hkDefaultClassNameRegistry::slot7
void hkDefaultClassNameRegistry::slot7(std::uint32_t value) { field8 = value; }

// returns the member at +0x8
// @func 0x007FAF28 hkFixedSizeAllocator::blockFree
void hkFixedSizeAllocator::blockFree(void* block, int)
{
    auto* element = static_cast<FreeElement*>(block);
    element->next = freeListHead;
    freeListHead = element;
    ++numFreeElements;
}

// @func 0x007FABA4 hkFixedSizeAllocator::bufFree
void hkFixedSizeAllocator::bufFree(void* block, int numBytes) { blockFree(block, numBytes); }

// @func 0x007FAC48 hkFixedSizeAllocator::slot10
std::int32_t hkFixedSizeAllocator::slot10() const { return field8; }

// returns the member at +0xAD0
// @func 0x007F1A60 hkFreeListAllocator::slot15
std::uint32_t hkFreeListAllocator::slot15() const { return fieldAD0; }

// returns the member at +0xC
// @func 0x007F9044 hkFreeListMemorySystem::getUncachedLockedHeapAllocator
std::uint32_t hkFreeListMemorySystem::getUncachedLockedHeapAllocator() const { return fieldC; }

// returns the member at +0xD8
// @func 0x007F463C hkLargeBlockAllocator::slot18
std::uint32_t hkLargeBlockAllocator::slot18() const { return fieldD8; }

// returns the member at +0x54
// @func 0x00A07E60 hkMemoryMeshBody::slot4
std::uint32_t hkMemoryMeshBody::slot4() const { return field54; }

// returns the member at +0x10
// @func 0x00A083E0 hkMemoryMeshMaterial::slot10
std::int32_t hkMemoryMeshMaterial::slot10() const { return field10; }

// returns the member at +0xC
// @func 0x00A08C80 hkMemoryMeshShape::slot4
std::int32_t hkMemoryMeshShape::slot4() const { return fieldC; }

// stores its argument in the member at +0x19
// @func 0x00A091C4 hkMemoryMeshTexture::slot9
void hkMemoryMeshTexture::slot9(std::uint8_t value) { field19 = value; }

// stores its argument in the member at +0x1A
// @func 0x00A09230 hkMemoryMeshTexture::slot11
void hkMemoryMeshTexture::slot11(std::uint8_t value) { field1A = value; }

// stores its argument in the member at +0x1B
// @func 0x00A09248 hkMemoryMeshTexture::slot13
void hkMemoryMeshTexture::slot13(std::uint8_t value) { field1B = value; }

// returns the member at +0x1C
// @func 0x00A091CC hkMemoryMeshTexture::slot14
std::int32_t hkMemoryMeshTexture::slot14() const { return field1C; }

// stores its argument in the member at +0x1C
// @func 0x00A091D8 hkMemoryMeshTexture::slot15
void hkMemoryMeshTexture::slot15(std::int32_t value) { field1C = value; }

// resets the member at +0x19C to 0
// @func 0x00A09548 hkMemoryMeshVertexBuffer::slot14
void hkMemoryMeshVertexBuffer::slot14() { field19C = 0; }

// returns the member at +0x14
// @func 0x007FF060 hkMemoryResourceContainer::slot8
std::int32_t hkMemoryResourceContainer::slot8() const { return field14; }

// returns the member at +0xC
// @func 0x007FF050 hkMemoryResourceContainer::slot10
std::uint32_t hkMemoryResourceContainer::slot10() const { return fieldC; }

// returns the member at +0x20
// @func 0x007FF200 hkMemoryResourceContainer::slot13
std::int32_t hkMemoryResourceContainer::slot13() const { return field20; }

// returns the member at +0x8
// @func 0x007FF058 hkMemoryResourceHandle::slot7
std::uint32_t hkMemoryResourceHandle::slot7() const { return field8; }

// returns the member at +0xC
// @func 0x00A7EAD4 hkMemoryStreamReader::slot12
std::int32_t hkMemoryStreamReader::slot12() const { return fieldC; }

// returns the member at +0x134
// @func 0x00A0A1D8 hkMultipleVertexBuffer::slot7
std::int32_t hkMultipleVertexBuffer::slot7() const { return field134; }

// returns the member at +0xC
// @func 0x0082970C hkPackfileData::slot4
std::uint32_t hkPackfileData::slot4() const { return fieldC; }

// @func 0x00829714 hkPackfileData::setContentsWithName
void hkPackfileData::setContentsWithName(void* topLevelObject, const char* className)
{
    (void)className;
    m_topLevelObject = topLevelObject;
}

// returns the member at +0x5C
// @func 0x007EE37C hkSimpleLocalFrame::slot9
std::uint32_t hkSimpleLocalFrame::slot9() const { return field5C; }

// stores its argument in the member at +0x5C
// @func 0x007EE384 hkSimpleLocalFrame::slot10
void hkSimpleLocalFrame::slot10(std::uint32_t value) { field5C = value; }

// returns the member at +0x54
// @func 0x007EE698 hkSimpleLocalFrame::slot11
std::int32_t hkSimpleLocalFrame::slot11() const { return field54; }

// returns the member at +0x60
// @func 0x007EE38C hkSimpleLocalFrame::slot13
std::uint32_t hkSimpleLocalFrame::slot13() const { return field60; }

// returns the member at +0x10
// @func 0x007E1AA8 hkSpuJobThreadPool::slot6
std::uint8_t hkSpuJobThreadPool::slot6() const { return field10; }

// returns the member at +0xC
// @func 0x007E1AB0 hkSpuJobThreadPool::slot7
std::int32_t hkSpuJobThreadPool::slot7() const { return fieldC; }

// stores its argument in the member at +0xC
// @func 0x007E1ABC hkSpuJobThreadPool::slot8
void hkSpuJobThreadPool::slot8(std::int32_t value) { fieldC = value; }

// returns the member at +0x8
// @func 0x00805F48 hkStaticClassNameRegistry::slot4
std::uint32_t hkStaticClassNameRegistry::slot4() const { return field8; }

// returns the member at +0xC
// @func 0x00A0D10C hkStorageSkinnedMeshShape::slot4
std::int32_t hkStorageSkinnedMeshShape::slot4() const { return fieldC; }

// returns the member at +0x18
// @func 0x00A0D118 hkStorageSkinnedMeshShape::slot6
std::int32_t hkStorageSkinnedMeshShape::slot6() const { return field18; }

// returns the member at +0x30
// @func 0x00A0A1EC hkMultipleVertexBuffer element info sort predicate
bool hkMultipleVertexBuffer::elementInfoLess(const ElementInfo& a, const ElementInfo& b)
{
    if (a.vertexBufferIndex != b.vertexBufferIndex)
        return a.vertexBufferIndex < b.vertexBufferIndex;
    return a.elementIndex < b.elementIndex;
}

// @func 0x00A43E60 hkaDefaultAnimatedReferenceFrame::getReferenceFrame
void hkaDefaultAnimatedReferenceFrame::getReferenceFrame(float time, hk::QsTransform& motionOut) const
{
    const float duration = field30;
    const int last = m_numReferenceFrameSamples - 1;
    hk::Vector4 sample;
    if (time >= duration) {
        sample = m_referenceFrameSamples[last];
    } else if (time < 0.0f) {
        sample = m_referenceFrameSamples[0];
    } else {
        const float sampleTime = duration / float(last);
        const float position = time / sampleTime;
        int index = int(position);
        if (index > last - 1)
            index = last - 1;
        const float frac = position - float(index);
        const hk::Vector4& a = m_referenceFrameSamples[index];
        const hk::Vector4& b = m_referenceFrameSamples[index + 1];
        sample = a + (b - a) * frac;
    }
    motionOut.translation = sample;
    motionOut.rotation.setAxisAngle(m_up, sample.w);
    motionOut.scale = hk::Vector4{1.0f, 1.0f, 1.0f, 1.0f};
}

namespace {
// Rigid motions (unit scale) as used by reference-frame extraction.
hk::Quaternion quatMul(const hk::Quaternion& a, const hk::Quaternion& b)
{
    const hk::Vector4& p = a.vec;
    const hk::Vector4& q = b.vec;
    hk::Quaternion r;
    r.vec = q * p.w + p * q.w + p.cross(q);
    r.vec.w = p.w * q.w - p.dot3(q);
    return r;
}

hk::Quaternion quatConjugate(const hk::Quaternion& a)
{
    hk::Quaternion r;
    r.vec = {-a.vec.x, -a.vec.y, -a.vec.z, a.vec.w};
    return r;
}

hk::Vector4 quatRotate(const hk::Quaternion& q, const hk::Vector4& v)
{
    hk::Quaternion p;
    p.vec = {v.x, v.y, v.z, 0.0f};
    hk::Vector4 out = quatMul(quatMul(q, p), quatConjugate(q)).vec;
    out.w = 0.0f;
    return out;
}

// The motion that takes `from` to `to`: from^-1 * to.
hk::QsTransform motionBetween(const hk::QsTransform& from, const hk::QsTransform& to)
{
    const hk::Quaternion inverse = quatConjugate(from.rotation);
    hk::QsTransform r;
    r.translation = quatRotate(inverse, to.translation - from.translation);
    r.rotation = quatMul(inverse, to.rotation);
    return r;
}

// a followed by b (both in a's start frame): a * b.
hk::QsTransform appendMotion(const hk::QsTransform& a, const hk::QsTransform& b)
{
    hk::QsTransform r;
    r.translation = a.translation + quatRotate(a.rotation, b.translation);
    r.rotation = quatMul(a.rotation, b.rotation);
    return r;
}
} // namespace

// @func 0x00A44198 hkaAnimatedReferenceFrame::getDeltaReferenceFrame
void hkaDefaultAnimatedReferenceFrame::getDeltaReferenceFrame(float time, float nextTime, float cropStartAmount,
                                                              float cropEndAmount, int loops,
                                                              hk::QsTransform& deltaMotionOut) const
{
    const float clipEnd = field30 - cropEndAmount;
    if (cropStartAmount >= clipEnd) {
        deltaMotionOut = hk::QsTransform{};
        return;
    }
    hk::QsTransform atTime, atNextTime;
    getReferenceFrame(time, atTime);
    getReferenceFrame(nextTime, atNextTime);
    if (loops == 0) {
        deltaMotionOut = motionBetween(atTime, atNextTime);
        return;
    }

    hk::QsTransform atStart, atEnd;
    if (cropStartAmount != 0.0f)
        getReferenceFrame(cropStartAmount, atStart);
    getReferenceFrame(clipEnd, atEnd);

    // Forwards: to the clip end, whole cycles start->end, then start->nextTime.
    // Backwards the same with the ends swapped.
    const hk::QsTransform& exitFrame = loops > 0 ? atEnd : atStart;
    const hk::QsTransform& entryFrame = loops > 0 ? atStart : atEnd;
    const hk::QsTransform cycle = motionBetween(entryFrame, exitFrame);
    hk::QsTransform motion = motionBetween(atTime, exitFrame);
    const int wholeCycles = (loops > 0 ? loops : -loops) - 1;
    for (int i = 0; i < wholeCycles; ++i) {
        motion = appendMotion(motion, cycle);
        if ((i & 0xF) == 0xF)
            motion.rotation.normalize();   // keep long accumulations unit length
    }
    motion = appendMotion(motion, motionBetween(entryFrame, atNextTime));
    motion.rotation.normalize();
    deltaMotionOut = motion;
}

// @func 0x00A43E58 hkaDefaultAnimatedReferenceFrame::slot6
float hkaDefaultAnimatedReferenceFrame::slot6() const { return field30; }

// returns the member at +0x84
// @func 0x00A65900 hkaPredictiveCompressedAnimation::slot8
std::int32_t hkaPredictiveCompressedAnimation::slot8() const { return field84; }

// returns the member at +0x8C
// @func 0x00A65914 hkaPredictiveCompressedAnimation::slot18
std::uint32_t hkaPredictiveCompressedAnimation::slot18() const { return field8C; }

// stores its argument in the member at +0x8C
// @func 0x00A6591C hkaPredictiveCompressedAnimation::slot19
void hkaPredictiveCompressedAnimation::slot19(std::uint32_t value) { field8C = value; }

// returns the member at +0x38
// @func 0x00A5B148 hkaQuantizedAnimation::slot18
std::uint32_t hkaQuantizedAnimation::slot18() const { return field38; }

// stores its argument in the member at +0x38
// @func 0x00A5B150 hkaQuantizedAnimation::slot19
void hkaQuantizedAnimation::slot19(std::uint32_t value) { field38 = value; }

// returns the member at +0x28
// @func 0x00A5F308 hkaSplineCompressedAnimation::slot8
std::int32_t hkaSplineCompressedAnimation::slot8() const { return field28; }

// returns the member at +0x1C
// @func 0x009116D4 hkpBallSocketChainData::slot20
std::int32_t hkpBallSocketChainData::slot20() const { return field1C; }

// returns the member at +0x18 (slot shared with: hkpExtendedMeshShapeBreakableMaterial, hkpStaticCompoundShapeBreakableMaterial)
// @func 0x009179E0 hkpBreakableMultiMaterial::slot12
std::int32_t hkpBreakableMultiMaterial::slot12() const { return field18; }

// returns the member at +0x70
// @func 0x009C56DC hkpBvCompressedMeshShape::slot21
std::int32_t hkpBvCompressedMeshShape::slot21() const { return field70; }

// returns the member at +0x48
// @func 0x008A2144 hkpConvexListShape::slot19
std::int32_t hkpConvexListShape::slot19() const { return field48; }

// returns the member at +0x1C
// @func 0x008A36F0 hkpConvexPieceShape::slot12
std::int32_t hkpConvexPieceShape::slot12() const { return field1C; }

// returns the member at +0xC
// @func 0x009C52C8 hkpDefaultToiResourceMgr::slot8
std::int32_t hkpDefaultToiResourceMgr::slot8() const { return fieldC; }

// returns the member at +0x8
// @func 0x009431E0 hkpDefaultWorldMemoryWatchDog::slot4
std::int32_t hkpDefaultWorldMemoryWatchDog::slot4() const { return field8; }

// resets the member at +0x4 to 1
// @func 0x008ED5CC hkpFlagCdBodyPairCollector::slot2
void hkpFlagCdBodyPairCollector::slot2() { field4 = 1; }

// returns the member at +0x10
// @func 0x008A59B0 hkpMultiSphereShape::slot12
std::int32_t hkpMultiSphereShape::slot12() const { return field10; }

// returns the member at +0x1C
// @func 0x00912064 hkpPoweredChainData::slot20
std::int32_t hkpPoweredChainData::slot20() const { return field1C; }

// stores its argument in the member at +0x40
// @func 0x00894AF8 hkpSimpleMeshShape::slot19
void hkpSimpleMeshShape::slot19(std::uint8_t value) { field40 = value; }

// returns the member at +0x4
// @func 0x0088CB98 hkpSingleShapeContainer::slot6
std::uint32_t hkpSingleShapeContainer::slot6() const { return field4; }

// returns the member at +0x1C
// @func 0x009135E8 hkpStiffSpringChainData::slot20
std::int32_t hkpStiffSpringChainData::slot20() const { return field1C; }

// stores its argument in the member at +0xCC (slot shared with: hkpBoxMotion, hkpMotion)
// @func 0x009228F8 hkpThinBoxMotion::slot5
void hkpThinBoxMotion::slot5(float value) { fieldCC = value; }

// returns the member at +0xB8
// @func 0x009EC7DC hkpVehicleInstance::slot13
float hkpVehicleInstance::slot13() const { return fieldB8; }


// Interface entry points: the original this-adjusting thunks step back from the base
// subobject's vtable slot to the full object.
namespace {
template <class T>
const T* ownerFromBase(const void* const* base, std::size_t baseOffset)
{
    return reinterpret_cast<const T*>(reinterpret_cast<const char*>(base) - baseOffset);
}
} // namespace

// @func 0x007F1A58 hkFreeListAllocator::slot15 (thunk via second base)
std::uint32_t hkFreeListAllocator::slot15ViaSecondaryBase(const void* const* base)
{
    return ownerFromBase<hkFreeListAllocator>(base, offsetof(hkFreeListAllocator, secondaryBase))->slot15();
}

// @func 0x007F4634 hkLargeBlockAllocator::slot18 (thunk via second base)
std::uint32_t hkLargeBlockAllocator::slot18ViaSecondaryBase(const void* const* base)
{
    return ownerFromBase<hkLargeBlockAllocator>(base, offsetof(hkLargeBlockAllocator, secondaryBase))->slot18();
}

// @func 0x009C56D4 hkpBvCompressedMeshShape::slot21 (thunk via hkpShapeContainer)
std::int32_t hkpBvCompressedMeshShape::slot21ViaContainer(const void* const* container)
{
    return ownerFromBase<hkpBvCompressedMeshShape>(container, offsetof(hkpBvCompressedMeshShape, containerBase))->slot21();
}

// @func 0x008A213C hkpConvexListShape::slot19 (thunk via hkpShapeContainer)
std::int32_t hkpConvexListShape::slot19ViaContainer(const void* const* container)
{
    return ownerFromBase<hkpConvexListShape>(container, offsetof(hkpConvexListShape, containerBase))->slot19();
}

} // namespace hk::accessors

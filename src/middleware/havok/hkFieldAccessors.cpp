#include "middleware/havok/hkFieldAccessors.h"
#include <cstddef>

namespace hk::accessors {

// returns the member at +0x1C (slot shared with: BasicArrayImplementation_T_IP15hkDataArrayImplE)
// @func 0x0080FE58 ArrayArrayImplementation::slot2
std::uint32_t ArrayArrayImplementation::slot2() const { return field1C; }

// returns the member at +0x10 (slot shared with: BasicArrayImplementation_T_IP15hkDataArrayImplE)
// @func 0x008107B0 ArrayArrayImplementation::slot6
std::int32_t ArrayArrayImplementation::slot6() const { return field10; }

// returns the member at +0x18 (slot shared with: BasicArrayImplementation_T_IP15hkDataArrayImplE)
// @func 0x0080FE68 ArrayArrayImplementation::slot8
std::uint32_t ArrayArrayImplementation::slot8() const { return field18; }

// returns the member at +0xC
// @func 0x0080F86C ArrayOfTuplesImplementation::slot8
std::uint32_t ArrayOfTuplesImplementation::slot8() const { return fieldC; }

// resets the member at +0x10 to 0
// @func 0x0080FE70 BasicArrayImplementation_T_IP15hkDataArrayImplE::slot3
void BasicArrayImplementation_T_IP15hkDataArrayImplE::slot3() { field10 = 0; }

// returns the member at +0x1C (slot shared with: BasicArrayImplementation_T_IhE)
// @func 0x0080FEE8 ByteArrayImplementation::slot2
std::uint32_t ByteArrayImplementation::slot2() const { return field1C; }

// resets the member at +0x10 to 0 (slot shared with: BasicArrayImplementation_T_IhE)
// @func 0x0080FEF0 ByteArrayImplementation::slot3
void ByteArrayImplementation::slot3() { field10 = 0; }

// returns the member at +0x10 (slot shared with: BasicArrayImplementation_T_IhE)
// @func 0x00810C6C ByteArrayImplementation::slot6
std::int32_t ByteArrayImplementation::slot6() const { return field10; }

// returns the member at +0x18 (slot shared with: BasicArrayImplementation_T_IhE)
// @func 0x0080FF04 ByteArrayImplementation::slot8
std::uint32_t ByteArrayImplementation::slot8() const { return field18; }

// returns the member at +0x1C (slot shared with: BasicArrayImplementation_T_IPcE)
// @func 0x0080FE7C CstringArrayImplementation::slot2
std::uint32_t CstringArrayImplementation::slot2() const { return field1C; }

// resets the member at +0x10 to 0 (slot shared with: BasicArrayImplementation_T_IPcE)
// @func 0x0080FE84 CstringArrayImplementation::slot3
void CstringArrayImplementation::slot3() { field10 = 0; }

// returns the member at +0x10 (slot shared with: BasicArrayImplementation_T_IPcE)
// @func 0x00810BCC CstringArrayImplementation::slot6
std::int32_t CstringArrayImplementation::slot6() const { return field10; }

// returns the member at +0x18 (slot shared with: BasicArrayImplementation_T_IPcE)
// @func 0x0080FE98 CstringArrayImplementation::slot8
std::uint32_t CstringArrayImplementation::slot8() const { return field18; }

// returns the member at +0x1C (slot shared with: BasicArrayImplementation_T_IP16hkDataObjectImplE)
// @func 0x0080FEA0 PointerArrayImplementation::slot2
std::uint32_t PointerArrayImplementation::slot2() const { return field1C; }

// resets the member at +0x10 to 0 (slot shared with: BasicArrayImplementation_T_IP16hkDataObjectImplE)
// @func 0x0080FEA8 PointerArrayImplementation::slot3
void PointerArrayImplementation::slot3() { field10 = 0; }

// returns the member at +0x10 (slot shared with: BasicArrayImplementation_T_IP16hkDataObjectImplE)
// @func 0x0080FEB4 PointerArrayImplementation::slot6
std::int32_t PointerArrayImplementation::slot6() const { return field10; }

// returns the member at +0x18 (slot shared with: BasicArrayImplementation_T_IP16hkDataObjectImplE)
// @func 0x0080FEC8 PointerArrayImplementation::slot8
std::uint32_t PointerArrayImplementation::slot8() const { return field18; }

// returns the member at +0x1C (slot shared with: BasicArrayImplementation_T_IfE)
// @func 0x0080FED0 RealArrayImplementation::slot2
std::uint32_t RealArrayImplementation::slot2() const { return field1C; }

// resets the member at +0x10 to 0 (slot shared with: BasicArrayImplementation_T_IfE)
// @func 0x00810D50 RealArrayImplementation::slot3
void RealArrayImplementation::slot3() { field10 = 0; }

// returns the member at +0x10 (slot shared with: BasicArrayImplementation_T_IfE)
// @func 0x008107EC RealArrayImplementation::slot6
std::int32_t RealArrayImplementation::slot6() const { return field10; }

// returns the member at +0x18 (slot shared with: BasicArrayImplementation_T_IfE)
// @func 0x0080FEE0 RealArrayImplementation::slot8
std::uint32_t RealArrayImplementation::slot8() const { return field18; }

// returns the member at +0x14
// @func 0x0080FA40 RealArrayView::slot6
std::int32_t RealArrayView::slot6() const { return field14; }

// returns the member at +0xC
// @func 0x0080FA38 RealArrayView::slot8
std::uint32_t RealArrayView::slot8() const { return fieldC; }

// returns the member at +0x1C
// @func 0x0080FB7C StructArrayImplementation::slot2
std::uint32_t StructArrayImplementation::slot2() const { return field1C; }

// returns the member at +0x20
// @func 0x0080FB8C StructArrayImplementation::slot6
std::int32_t StructArrayImplementation::slot6() const { return field20; }

// returns the member at +0x18
// @func 0x0080FC28 StructArrayImplementation::slot7
std::uint32_t StructArrayImplementation::slot7() const { return field18; }

// returns the member at +0x24
// @func 0x0080FB84 StructArrayImplementation::slot8
std::uint32_t StructArrayImplementation::slot8() const { return field24; }

// returns the member at +0xC
// @func 0x0080F034 VariableIntArrayImplementation::slot8
std::uint32_t VariableIntArrayImplementation::slot8() const { return fieldC; }

// returns the member at +0x10
// @func 0x0080F110 VariableIntArrayImplementation::slot40
std::int32_t VariableIntArrayImplementation::slot40() const { return field10; }

// returns the member at +0x1C
// @func 0x0080FA94 VecArrayImplementation::slot2
std::uint32_t VecArrayImplementation::slot2() const { return field1C; }

// resets the member at +0x10 to 0
// @func 0x0080FE08 VecArrayImplementation::slot3
void VecArrayImplementation::slot3() { field10 = 0; }

// returns the member at +0x18
// @func 0x0080FA9C VecArrayImplementation::slot8
std::uint32_t VecArrayImplementation::slot8() const { return field18; }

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

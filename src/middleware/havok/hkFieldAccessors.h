// Field accessor virtuals of Havok 2011.3 classes: one-line getters and setters
// attributed via the vtables and RTTI names in the EBOOT.
// NOTE: the members are named by their offset in the PS3 layout (the reflection data does
// not name every runtime member) and the methods by vtable slot.
#pragma once
#include <cstdint>

namespace hk::accessors {

struct ArrayArrayImplementation {
    std::uint8_t pad0[0x10];
    std::int32_t field10;
    std::uint8_t pad14[0x4];
    std::uint32_t field18;
    std::uint32_t field1C;

    std::uint32_t slot2() const;
    std::int32_t slot6() const;
    std::uint32_t slot8() const;
};

struct ArrayOfTuplesImplementation {
    std::uint8_t pad0[0xC];
    std::uint32_t fieldC;

    std::uint32_t slot8() const;
};

struct BasicArrayImplementation_T_IP15hkDataArrayImplE {
    std::uint8_t pad0[0x10];
    std::uint32_t field10;

    void slot3();
};

struct ByteArrayImplementation {
    std::uint8_t pad0[0x10];
    std::int32_t field10;
    std::uint8_t pad14[0x4];
    std::uint32_t field18;
    std::uint32_t field1C;

    std::uint32_t slot2() const;
    void slot3();
    std::int32_t slot6() const;
    std::uint32_t slot8() const;
};

struct CstringArrayImplementation {
    std::uint8_t pad0[0x10];
    std::int32_t field10;
    std::uint8_t pad14[0x4];
    std::uint32_t field18;
    std::uint32_t field1C;

    std::uint32_t slot2() const;
    void slot3();
    std::int32_t slot6() const;
    std::uint32_t slot8() const;
};

struct PointerArrayImplementation {
    std::uint8_t pad0[0x10];
    std::int32_t field10;
    std::uint8_t pad14[0x4];
    std::uint32_t field18;
    std::uint32_t field1C;

    std::uint32_t slot2() const;
    void slot3();
    std::int32_t slot6() const;
    std::uint32_t slot8() const;
};

struct RealArrayImplementation {
    std::uint8_t pad0[0x10];
    std::int32_t field10;
    std::uint8_t pad14[0x4];
    std::uint32_t field18;
    std::uint32_t field1C;

    std::uint32_t slot2() const;
    void slot3();
    std::int32_t slot6() const;
    std::uint32_t slot8() const;
};

struct RealArrayView {
    std::uint8_t pad0[0xC];
    std::uint32_t fieldC;
    std::uint8_t pad10[0x4];
    std::int32_t field14;

    std::int32_t slot6() const;
    std::uint32_t slot8() const;
};

struct StructArrayImplementation {
    std::uint8_t pad0[0x18];
    std::uint32_t field18;
    std::uint32_t field1C;
    std::int32_t field20;
    std::uint32_t field24;

    std::uint32_t slot2() const;
    std::int32_t slot6() const;
    std::uint32_t slot7() const;
    std::uint32_t slot8() const;
};

struct VariableIntArrayImplementation {
    std::uint8_t pad0[0xC];
    std::uint32_t fieldC;
    std::int32_t field10;

    std::uint32_t slot8() const;
    std::int32_t slot40() const;
};

struct VecArrayImplementation {
    std::uint8_t pad0[0x10];
    std::uint32_t field10;
    std::uint8_t pad14[0x4];
    std::uint32_t field18;
    std::uint32_t field1C;

    std::uint32_t slot2() const;
    void slot3();
    std::uint32_t slot8() const;
};

struct hkDataClassDict {
    std::uint8_t pad0[0xC];
    std::uint32_t fieldC;
    std::uint8_t pad10[0x4];
    std::int32_t field14;
    std::uint32_t field18;
    std::uint8_t pad1C[0x10];
    std::int32_t field2C;

    std::uint32_t slot2() const;
    std::int32_t slot4() const;
    std::uint32_t slot5() const;
    std::int32_t slot7() const;
};

struct hkDataObjectDict {
    std::uint8_t pad0[0xC];
    std::uint32_t fieldC;
    std::uint8_t pad10[0xC];
    std::uint32_t field1C;

    std::uint32_t getClass() const;
    std::uint32_t slot28() const;
};

struct hkDefaultClassNameRegistry {
    std::uint8_t pad0[0x8];
    std::uint32_t field8;

    std::uint32_t slot4() const;
    void slot7(std::uint32_t value);
};

struct hkFixedSizeAllocator {
    // Free elements form an intrusive singly linked list (the first word of a free
    // element points at the next one).
    struct FreeElement { FreeElement* next; };

    std::uint8_t pad0[0x4];
    FreeElement* freeListHead;     // +0x4 (the embedded hkFreeList starts here)
    std::int32_t field8;           // +0x8 element size
    std::uint8_t padC[0x38 - 0xC];
    std::int32_t numFreeElements;  // +0x38

    std::int32_t slot10() const;
    // blockFree / bufFree: every block is one element; push it on the free list.
    void blockFree(void* block, int numBytes);
    void bufFree(void* block, int numBytes);
};

struct hkFreeListAllocator {
    std::uint8_t pad0[0x4];
    const void* secondaryBase;   // +0x4: vtable of the second base class
    std::uint8_t pad8[0xAC8];
    std::uint32_t fieldAD0;

    std::uint32_t slot15() const;
    static std::uint32_t slot15ViaSecondaryBase(const void* const* base);
};

struct hkFreeListMemorySystem {
    std::uint8_t pad0[0xC];
    std::uint32_t fieldC;

    std::uint32_t getUncachedLockedHeapAllocator() const;
};

struct hkLargeBlockAllocator {
    std::uint8_t pad0[0x4];
    const void* secondaryBase;   // +0x4: vtable of the second base class
    std::uint8_t pad8[0xD0];
    std::uint32_t fieldD8;

    std::uint32_t slot18() const;
    static std::uint32_t slot18ViaSecondaryBase(const void* const* base);
};

struct hkMemoryMeshBody {
    std::uint8_t pad0[0x54];
    std::uint32_t field54;

    std::uint32_t slot4() const;
};

struct hkMemoryMeshMaterial {
    std::uint8_t pad0[0x10];
    std::int32_t field10;

    std::int32_t slot10() const;
};

struct hkMemoryMeshShape {
    std::uint8_t pad0[0xC];
    std::int32_t fieldC;

    std::int32_t slot4() const;
};

struct hkMemoryMeshTexture {
    std::uint8_t pad0[0x19];
    std::uint8_t field19;
    std::uint8_t field1A;
    std::uint8_t field1B;
    std::int32_t field1C;

    void slot9(std::uint8_t value);
    void slot11(std::uint8_t value);
    void slot13(std::uint8_t value);
    std::int32_t slot14() const;
    void slot15(std::int32_t value);
};

struct hkMemoryMeshVertexBuffer {
    std::uint8_t pad0[0x19C];
    std::uint8_t field19C;

    void slot14();
};

struct hkMemoryResourceContainer {
    std::uint8_t pad0[0xC];
    std::uint32_t fieldC;
    std::uint8_t pad10[0x4];
    std::int32_t field14;
    std::uint8_t pad18[0x8];
    std::int32_t field20;

    std::int32_t slot8() const;
    std::uint32_t slot10() const;
    std::int32_t slot13() const;
};

struct hkMemoryResourceHandle {
    std::uint8_t pad0[0x8];
    std::uint32_t field8;

    std::uint32_t slot7() const;
};

struct hkMemoryStreamReader {
    std::uint8_t pad0[0xC];
    std::int32_t fieldC;

    std::int32_t slot12() const;
};

struct hkMultipleVertexBuffer {
    std::uint8_t pad0[0x134];
    std::int32_t field134;

    std::int32_t slot7() const;
};

struct hkPackfileData {
    std::uint8_t pad0[0x8];
    void* m_topLevelObject;     // +0x8
    std::uint32_t fieldC;

    std::uint32_t slot4() const;
    // The packfile's root object; the class name is only used by debug builds.
    void setContentsWithName(void* topLevelObject, const char* className);
};

struct hkSimpleLocalFrame {
    std::uint8_t pad0[0x54];
    std::int32_t field54;
    std::uint8_t pad58[0x4];
    std::uint32_t field5C;
    std::uint32_t field60;

    std::uint32_t slot9() const;
    void slot10(std::uint32_t value);
    std::int32_t slot11() const;
    std::uint32_t slot13() const;
};

struct hkSpuJobThreadPool {
    std::uint8_t pad0[0xC];
    std::int32_t fieldC;
    std::uint8_t field10;

    std::uint8_t slot6() const;
    std::int32_t slot7() const;
    void slot8(std::int32_t value);
};

struct hkStaticClassNameRegistry {
    std::uint8_t pad0[0x8];
    std::uint32_t field8;

    std::uint32_t slot4() const;
};

struct hkStorageSkinnedMeshShape {
    std::uint8_t pad0[0xC];
    std::int32_t fieldC;
    std::uint8_t pad10[0x8];
    std::int32_t field18;

    std::int32_t slot4() const;
    std::int32_t slot6() const;
};

struct hkaDefaultAnimatedReferenceFrame {
    std::uint8_t pad0[0x30];
    float field30;

    float slot6() const;
};

struct hkaPredictiveCompressedAnimation {
    std::uint8_t pad0[0x84];
    std::int32_t field84;
    std::uint8_t pad88[0x4];
    std::uint32_t field8C;

    std::int32_t slot8() const;
    std::uint32_t slot18() const;
    void slot19(std::uint32_t value);
};

struct hkaQuantizedAnimation {
    std::uint8_t pad0[0x38];
    std::uint32_t field38;

    std::uint32_t slot18() const;
    void slot19(std::uint32_t value);
};

struct hkaSplineCompressedAnimation {
    std::uint8_t pad0[0x28];
    std::int32_t field28;

    std::int32_t slot8() const;
};

struct hkpBallSocketChainData {
    std::uint8_t pad0[0x1C];
    std::int32_t field1C;

    std::int32_t slot20() const;
};

struct hkpBreakableMultiMaterial {
    std::uint8_t pad0[0x18];
    std::int32_t field18;

    std::int32_t slot12() const;
};

struct hkpBvCompressedMeshShape {
    std::uint8_t pad0[0x14];
    const void* containerBase;   // +0x14: hkpShapeContainer vtable
    std::uint8_t pad18[0x58];
    std::int32_t field70;

    std::int32_t slot21() const;
    static std::int32_t slot21ViaContainer(const void* const* container);
};

struct hkpConvexListShape {
    std::uint8_t pad0[0x14];
    const void* containerBase;   // +0x14: hkpShapeContainer vtable
    std::uint8_t pad18[0x30];
    std::int32_t field48;

    std::int32_t slot19() const;
    static std::int32_t slot19ViaContainer(const void* const* container);
};

struct hkpConvexPieceShape {
    std::uint8_t pad0[0x1C];
    std::int32_t field1C;

    std::int32_t slot12() const;
};

struct hkpDefaultToiResourceMgr {
    std::uint8_t pad0[0xC];
    std::int32_t fieldC;

    std::int32_t slot8() const;
};

struct hkpDefaultWorldMemoryWatchDog {
    std::uint8_t pad0[0x8];
    std::int32_t field8;

    std::int32_t slot4() const;
};

struct hkpFlagCdBodyPairCollector {
    std::uint8_t pad0[0x4];
    std::uint8_t field4;

    void slot2();
};

struct hkpMultiSphereShape {
    std::uint8_t pad0[0x10];
    std::int32_t field10;

    std::int32_t slot12() const;
};

struct hkpPoweredChainData {
    std::uint8_t pad0[0x1C];
    std::int32_t field1C;

    std::int32_t slot20() const;
};

struct hkpSimpleMeshShape {
    std::uint8_t pad0[0x40];
    std::uint8_t field40;

    void slot19(std::uint8_t value);
};

struct hkpSingleShapeContainer {
    std::uint8_t pad0[0x4];
    std::uint32_t field4;

    std::uint32_t slot6() const;
};

struct hkpStiffSpringChainData {
    std::uint8_t pad0[0x1C];
    std::int32_t field1C;

    std::int32_t slot20() const;
};

struct hkpThinBoxMotion {
    std::uint8_t pad0[0xCC];
    float fieldCC;

    void slot5(float value);
};

struct hkpVehicleInstance {
    std::uint8_t pad0[0xB8];
    float fieldB8;

    float slot13() const;
};

} // namespace hk::accessors

#include "middleware/navpower/NavSmall.h"

#include "middleware/navpower/NavRound8.h"
#include "platform/Platform.h"

namespace navpower::small {

void FreeNavObject(void* p) { r8::Memory().Free(p); }

// ---- empty base destructors ----------------------------------------------------------
// NOTE: "(deleting destructor)" tags are the compiler-generated variant (reset vptr,
// operator delete) that C++ derives from the virtual destructor below.
// @func 0x00A6D7B8 Base00F2C190::~Base00F2C190
// @func 0x00A6D788 Base00F2C190::~Base00F2C190  (deleting destructor)
Base00F2C190::~Base00F2C190() {}
// @func 0x00A6D800 Base00F2C1C8::~Base00F2C1C8
// @func 0x00A6D7C4 Base00F2C1C8::~Base00F2C1C8  (deleting destructor)
Base00F2C1C8::~Base00F2C1C8() {}
// @func 0x00A70114 Base00F2C238::~Base00F2C238
// @func 0x00A700D8 Base00F2C238::~Base00F2C238  (deleting destructor)
Base00F2C238::~Base00F2C238() {}
// @func 0x00A73370 Base00F2C278::~Base00F2C278
// @func 0x00A73340 Base00F2C278::~Base00F2C278  (deleting destructor)
Base00F2C278::~Base00F2C278() {}
// @func 0x00A75CD8 Base00F2C308::~Base00F2C308
// @func 0x00A75CA8 Base00F2C308::~Base00F2C308  (deleting destructor)
Base00F2C308::~Base00F2C308() {}
// @func 0x00A77418 Base00F2C4D8::~Base00F2C4D8
// @func 0x00A773E8 Base00F2C4D8::~Base00F2C4D8  (deleting destructor)
Base00F2C4D8::~Base00F2C4D8() {}
// @func 0x00A77454 Base00F2C508::~Base00F2C508
// @func 0x00A77424 Base00F2C508::~Base00F2C508  (deleting destructor)
Base00F2C508::~Base00F2C508() {}
// @func 0x00A7749C Base00F2C538::~Base00F2C538
// @func 0x00A77460 Base00F2C538::~Base00F2C538  (deleting destructor)
Base00F2C538::~Base00F2C538() {}
// @func 0x00A78A98 Base00F2C728::~Base00F2C728
// @func 0x00A78A68 Base00F2C728::~Base00F2C728  (deleting destructor)
Base00F2C728::~Base00F2C728() {}
// @func 0x00A78AE0 Base00F2C750::~Base00F2C750
// @func 0x00A78AA4 Base00F2C750::~Base00F2C750  (deleting destructor)
Base00F2C750::~Base00F2C750() {}
// @func 0x006C0540 Base00F2C960::~Base00F2C960
// @func 0x00A792B4 Base00F2C960::~Base00F2C960
// @func 0x00A79284 Base00F2C960::~Base00F2C960  (deleting destructor)
Base00F2C960::~Base00F2C960() {}
// @func 0x00A797BC Base00B6B738::~Base00B6B738
// @func 0x00A797CC Base00B6B738::~Base00B6B738
// @func 0x00A79908 Base00B6B738::~Base00B6B738  (deleting destructor)
// @func 0x00A79948 Base00B6B738::~Base00B6B738  (deleting destructor)
Base00B6B738::~Base00B6B738() {}
// ---- Holder / Owner accessors --------------------------------------------------------
// @func 0x00627C0C Holder::GetInnerField18
uint32_t Holder::GetInnerField18() const { return field_0->field_18; }
// @func 0x00627BFC Holder::ClearInnerByte1C
void Holder::ClearInnerByte1C() { field_0->byte_1C = 0; }
// @func 0x00614FF8 Holder::GetInnerSubBCField4
uint32_t Holder::GetInnerSubBCField4() const { return field_0->sub_BC->field_4; }

// @func 0x0066B4FC Owner::GetSub2CField18
uint32_t Owner::GetSub2CField18() const { return field_2C->field_18; }
// @func 0x0066B518 Owner::GetSub2CByte20
uint8_t Owner::GetSub2CByte20() const { return field_2C->byte_20; }
// @func 0x0066B508 Owner::GetSub2CField1CAddr
uint32_t* Owner::GetSub2CField1CAddr() const { return &field_2C->field_1C; }
// @func 0x0066BCB8 Owner::GetSub20Field4
uint32_t Owner::GetSub20Field4() const { return field_20->field_4; }
// @func 0x00686CF0 Owner::GetSubBCField10
uint32_t Owner::GetSubBCField10() const { return field_BC->field_10; }
// @func 0x0066BCA8 Owner::GetList410FirstField4
uint32_t Owner::GetList410FirstField4() const { return field_410->field_0->field_4; }
// @func 0x0066BCC4 Owner::GetList418FirstField4
uint32_t Owner::GetList418FirstField4() const { return field_418->field_0->field_4; }

// ---- SimpleFields --------------------------------------------------------------------
// @func 0x0066BBD8 SimpleFields::ClearField4
void SimpleFields::ClearField4() { field_4 = 0; }
// ---- small records -------------------------------------------------------------------
// @func 0x006A2000 TripleBytes::SetSecondOnly
void TripleBytes::SetSecondOnly() {
    b = 1;
    a = 0;
}
// @func 0x006A2014 TripleBytes::Clear
void TripleBytes::Clear() { a = b = c = 0; }
// @func 0x006A1D30 TripleBytes::CopyFrom
void TripleBytes::CopyFrom(const TripleBytes& o) {
    a = o.a;
    b = o.b;
    c = o.c;
}

// @func 0x0067FF50 Stopwatch::Start
void Stopwatch::Start() {
    uint64_t now;
    do {
        now = plat::GetTimeBase();
    } while (now == 0);  // zero means "not started"
    start = now;
    running = true;
}

// @func 0x0067FF6C Stopwatch::Stop
void Stopwatch::Stop() {
    uint64_t now;
    do {
        now = plat::GetTimeBase();
    } while (now == 0);
    elapsed += now - start;
    running = false;
}

float g_defaultValue = 3.4028235e38f;
Vec3 g_zeroVector = {0, 0, 0};
Vec3 g_defaultVector = {0, 0, 0};

// @func 0x006C0340 FlagAndValue::Reset
void FlagAndValue::Reset() {
    flag = false;
    value = g_defaultValue;
}

// @func 0x006A1FD8 VecAndCount::Reset
void VecAndCount::Reset() {
    v = g_zeroVector;
    count = 0;
}
void ResetToZeroVector(VecAndCount& v) { v.Reset(); }

// @func 0x00686EE0 CountAndVec::Set
void CountAndVec::Set(const Vec3& p) {
    v = p;
    count = 0;
}

// ---- AgentState ----------------------------------------------------------------------
// @func 0x006A6144 AgentState::SetFlag62
void AgentState::SetFlag62(bool on) {
    flags_388 = (flags_388 & ~(1ull << 62)) | (uint64_t(on) << 62);
}
// @func 0x006A6154 AgentState::SetFlag61
void AgentState::SetFlag61(bool on) {
    flags_388 = (flags_388 & ~(1ull << 61)) | (uint64_t(on) << 61);
}
// @func 0x006A61F8 AgentState::IsState4
bool AgentState::IsState4() const { return field_2F4 == 4; }
// @func 0x00A77390 AgentState::HasFlag
bool AgentState::HasFlag(int bit) const { return (field_14 & (1u << bit)) != 0; }
// @func 0x00A76AC8 AgentState::IsByte14Changed
bool AgentState::IsByte14Changed() const { return *field_10 != byte_14; }
// @func 0x00A6D478 AgentState::GetLinks
void AgentState::GetLinks(uint32_t** out, int* count) {
    *out = links_DC;
    *count = 6;
}
// ---- free helpers --------------------------------------------------------------------
static int CompareFloat(float a, float b) {
    if (a > b) return 1;
    if (a < b) return -1;
    return 0;
}
// @func 0x0069D998 CompareX
int CompareX(const Vec3& a, const Vec3& b) { return CompareFloat(a.x, b.x); }
// @func 0x0069D9C0 CompareY
int CompareY(const Vec3& a, const Vec3& b) { return CompareFloat(a.y, b.y); }

// Limits value to num/den when den is meaningfully positive.
// @func 0x0066D904 ClampToRatio
float ClampToRatio(float value, float num, float den) {
    const float kTiny = 1.0842022e-19f;
    if (den > kTiny) {
        float ratio = num / den;
        if (value > ratio) value = ratio;
    }
    return value;
}

// @func 0x0067A208 HashId16
uint16_t HashId16(uint32_t id) { return uint16_t(id * 0xDEADD011u + 0x1984u); }

// @func 0x006B4A64 GetMoverCommandName
const char* GetMoverCommandName(uint32_t id) {
    static const char* const kNames[48] = {
        "CreateMover", "DestroyMover", "Mover::GotoPos", "Mover::GotoPos", "Mover::Stop",
        "Mover::MoveInDirection", "Mover::ForceUseOfClientMotion",
        "Mover::void SetClientMotionSkidTurnAllowed",
        "Mover::ForceSnapToNavgraphForCreateAndTeleport", "Mover::FollowMover",
        "Mover::Freeze", "Mover::FreezeTranslation", "Mover::EnablePuppetMode",
        "Mover::SetPuppetPos", "Mover::SetPuppetRot", "Mover::EnableCustomLinkMode",
        "Mover::SetCustomLinkPos", "Mover::SetCustomLinkRot", "Mover::SwapToDefaultJump",
        "Mover::OrientInDirectionOfTravel", "Mover::OrientStrictlyInDirectionOfTravel",
        "Mover::OrientTowardsTargetPos", "Mover::OrientInDirection", "Mover::SetTune",
        "Mover::SetSpeedX", "Mover::SetSlowTime", "Mover::SetFlockID",
        "Mover::SetExternalForce", "Mover::ReachedGoal", "Mover::IsWaitingAtLink",
        "Mover::IsBlockedByRepulsor", "Mover::GetClosestReachablePos",
        "Mover::GetClosestReachablePos", "Mover::CalculateNextNCorners",
        "Mover::CalculatePathDistanceToGoal", "Mover::Teleport", "Mover::TeleportToSpace",
        "Mover::EnableRepulsor", "Mover::TurnToEnd", "Mover::SetDebug",
        "Mover::OverrideColor", "Mover::SetDebugName", "Mover::GetDesiredMotion",
        "Mover::ApplyClientMotion", "MoverGroundProbe", "EnableDistributedSteeringUpdates",
        "LogMoverReplayPosRecords", "LogSetMoverSystemParams"};
    return id < 48 ? kNames[id] : nullptr;
}

// @func 0x00677F28 GetIdOrInvalid
int GetIdOrInvalid(const SimpleFields* obj) { return obj ? int(obj->field_8) : -1; }

// @func 0x00677F40 DerefOrZero
uint32_t DerefOrZero(uint32_t* const* p) { return *p ? **p : 0; }

// @func 0x0066AC50 IsSlotUsed
bool IsSlotUsed(const int32_t* slots, int index) { return slots[index] != 0; }

// @func 0x0066AC28 SetSlotIfFree
void SetSlotIfFree(uint32_t* slots, uint32_t index, uint32_t value) {
    if (index < 8 && slots[index] == 0) slots[index] = value;
}

// @func 0x00A7BB34 SetBlendParams
void SetBlendParams(const void*, const void*, BlendTarget* out, float a, float b) {
    out->field_5C = b;
    out->field_4C = a;
}

NavSystem* g_navSystem = nullptr;

// @func 0x0067B44C GetSystemTime
float GetSystemTime() { return g_navSystem->simTime_1C; }

// NOTE: the original list head sits a few objects deep inside the system singleton.
// @func 0x00667D18 PushToFreeList
void PushToFreeList(FreeNode* node) {
    node->next = g_navSystem->freeList;
    g_navSystem->freeList = node;
}

// ---- EmbeddedPair --------------------------------------------------------------------
// @func 0x0070AF00 EmbeddedPair::GetField8Addr
uint32_t* EmbeddedPair::GetField8Addr() { return &field_8; }
// @func 0x0070AF0C EmbeddedPair::GetField4Addr
// @func 0x0070AF18 EmbeddedPair::GetField4Addr
// @func 0x0070AF24 EmbeddedPair::GetField4Addr
// @func 0x0070AF30 EmbeddedPair::GetField4Addr
uint32_t* EmbeddedPair::GetField4Addr() { return &field_4; }
// @func 0x0070AF3C EmbeddedPair::HasField4
bool EmbeddedPair::HasField4() const { return field_4 != 0; }

// Two empty functions only reached directly.
// @func 0x0065B0B8 NavNoOp0065B0B8
void NavNoOp0065B0B8() {}
}  // namespace navpower::small

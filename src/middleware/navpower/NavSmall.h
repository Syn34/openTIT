// Small NavPower (bfx) accessors, setters, value helpers and base-class destructors.
// NOTE: the original class and method names are not in the binary. Structs are named by
// vtable address or by role and only declare the members these helpers touch; unknown
// fields keep their original offset in the name (layout is not binary-compatible).
#pragma once

#include <atomic>
#include <cstdint>

namespace navpower::small {

struct Vec3 {
    float x, y, z;
};
struct Vec4 {
    float x, y, z, w;
};

// ---- base classes whose destructor only restores the vtable --------------------------
#define NAVPOWER_EMPTY_BASE(Name) \
    struct Name {                 \
        virtual ~Name();          \
    };
// Same, for classes whose objects live on the NavPower heap (deleting destructor frees
// through the NavPower memory manager).
void FreeNavObject(void* p);
#define NAVPOWER_HEAP_BASE(Name)                                   \
    struct Name {                                                  \
        virtual ~Name();                                           \
        static void operator delete(void* p) { FreeNavObject(p); } \
    };
NAVPOWER_EMPTY_BASE(Base00F2C190)
NAVPOWER_HEAP_BASE(Base00F2C1C8)
NAVPOWER_HEAP_BASE(Base00F2C238)
NAVPOWER_EMPTY_BASE(Base00F2C278)
NAVPOWER_EMPTY_BASE(Base00F2C308)
NAVPOWER_HEAP_BASE(Base00F2C440)
NAVPOWER_EMPTY_BASE(Base00F2C4D8)
NAVPOWER_EMPTY_BASE(Base00F2C508)
NAVPOWER_HEAP_BASE(Base00F2C538)
NAVPOWER_HEAP_BASE(Base00F2C668)  // common behaviour base
NAVPOWER_EMPTY_BASE(Base00F2C728)
NAVPOWER_HEAP_BASE(Base00F2C750)
NAVPOWER_EMPTY_BASE(Base00F2C960)
NAVPOWER_EMPTY_BASE(Base00B6B738)  // vtable kept in .rodata
#undef NAVPOWER_EMPTY_BASE
#undef NAVPOWER_HEAP_BASE

struct PuppetBehavior : Base00F2C668 {  // vtable 0x00F2C760 ("Puppet")
    ~PuppetBehavior() override;
};
struct MoveInDirectionBehavior : Base00F2C668 {  // vtable 0x00F2C8D8 ("MoveInDirection")
    ~MoveInDirectionBehavior() override;
};

// ---- small records ------------------------------------------------------------------
struct Inner {
    uint32_t field_4 = 0;
    uint32_t field_10 = 0;
    uint32_t field_18 = 0;
    uint32_t field_1C = 0;
    uint8_t byte_1C = 0;
    uint8_t byte_20 = 0;
    int32_t field_20 = 0;
    uint32_t field_68 = 0;
    Inner* sub_4 = nullptr;
    Inner* sub_BC = nullptr;
};

struct Holder {
    Inner* field_0;
    uint32_t GetInnerField18() const;
    void ClearInnerByte1C();
    uint32_t GetInnerSubBCField4() const;
};

struct Owner {
    Inner* field_4;
    Inner* field_20;
    Inner* field_2C;
    Inner* field_BC;
    Holder* field_410;
    Holder* field_418;
    uint32_t GetSub4Field68() const;
    int GetSub4Sub4Field20() const;
    uint32_t GetSub2CField18() const;
    uint8_t GetSub2CByte20() const;
    uint32_t* GetSub2CField1CAddr() const;
    uint32_t GetSub20Field4() const;
    uint32_t GetSubBCField10() const;
    uint32_t GetList410FirstField4() const;
    uint32_t GetList418FirstField4() const;
};

struct SimpleFields {
    uint32_t field_4 = 0;
    uint32_t field_8 = 0;
    int32_t field_C = 0;
    uint32_t field_1C = 0;
    void ClearField4();
    void ClearField8();
    void SetField8();
    int GetFieldC() const;
    void SetField1C(uint32_t v);
};

struct TripleBytes {
    uint8_t a, b, c;
    void SetSecondOnly();
    void Clear();
    void CopyFrom(const TripleBytes& o);
};

struct RangeRecord {
    uint32_t a, b, c, field_C, field_10, field_14;
    void Init(uint32_t a, uint32_t b, uint32_t c);
};

struct Stopwatch {
    bool running = false;
    uint64_t start = 0;
    uint64_t elapsed = 0;  // accumulated time-base ticks
    void Start();
    void Stop();
};

struct FlagAndValue {
    bool flag = false;
    float value = 0.0f;
    void Reset();
};

struct VecAndCount {
    Vec3 v;
    uint32_t count;
    void Reset();
};

struct CountAndVec {
    uint32_t count;
    Vec3 v;
    void Set(const Vec3& p);
};

// Assorted members of the large mover/agent objects.
struct AgentState {
    uint64_t flags_388 = 0;
    int32_t field_120 = 0;
    int32_t field_2F4 = 0;
    int32_t field_98 = 0;
    uint32_t field_14 = 0;
    float field_28 = 0, field_50 = 0, field_94 = 0;
    uint8_t byte_26 = 0, byte_9D = 0, byte_9E = 0, byte_14 = 0;
    const uint8_t* field_10 = nullptr;
    Vec3 pos_8, pos_C, pos_14, pos_60;
    Vec3 vec_C, vec_60;
    Vec4 quat_18, quat_78;
    uint32_t links_DC[6] = {};
    void* field_0 = nullptr;

    void SetFlag62(bool on);
    void SetFlag61(bool on);
    bool IsField120Zero() const;
    bool IsState4() const;
    bool IsMode2() const;
    bool HasFlag(int bit) const;
    bool IsByte14Changed() const;
    float GetDelta50_94() const;
    bool IsField28Positive() const;
    void SetBytes9D9E(uint8_t v);
    void SetVecC(const Vec3& v);
    void SetVec60(const Vec3& v);
    void SetQuat18(const Vec4& q);
    void SetQuat78(const Vec4& q);
    Vec3 GetPos8() const;
    Vec3 GetPosC() const;
    Vec3 GetPos14() const;
    Vec3 GetPos60() const;
    void GetLinks(uint32_t** out, int* count);
    void ReportBusyIfState23(int* out) const;
    void ReportStateFromByte26(int* out) const;
};

int CompareX(const Vec3& a, const Vec3& b);
int CompareY(const Vec3& a, const Vec3& b);
float ClampToRatio(float value, float num, float den);
uint16_t HashId16(uint32_t id);
const char* GetMoverCommandName(uint32_t id);
int GetIdOrInvalid(const SimpleFields* obj);
uint32_t DerefOrZero(uint32_t* const* p);
bool IsSlotUsed(const int32_t* slots, int index);
void SetSlotIfFree(uint32_t* slots, uint32_t index, uint32_t value);
void ReportBusy(const void* self, int* out);
struct BlendTarget {
    float field_4C = 0, field_5C = 0;
};
void SetBlendParams(const void*, const void*, BlendTarget* out, float a, float b);

// NavPower global system state (0x011AD9B8 in the original).
struct FreeNode {
    FreeNode* next;
};
struct NavSystem {
    float timeScale_1C = 1.0f;
    FreeNode* freeList = nullptr;
};
extern NavSystem* g_navSystem;
float GetSystemTimeScale();
void PushToFreeList(FreeNode* node);
extern Vec3 g_zeroVector;      // 0x011AE77C
extern Vec3 g_defaultVector;   // 0x011ADABC
extern float g_defaultValue;   // 0x011AEB50
Vec3 GetDefaultVector();
void ResetToZeroVector(VecAndCount& v);

// Member address accessors (return pointers to embedded sub-objects).
struct EmbeddedPair {
    uint32_t field_0;
    uint32_t field_4;
    uint32_t field_8;
    uint32_t* GetField8Addr();
    uint32_t* GetField4Addr();
    bool HasField4() const;
};

}  // namespace navpower::small

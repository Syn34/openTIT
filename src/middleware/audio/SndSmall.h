// Small Sony audio (989snd / MultiStream) record helpers: setters, flag bits, sizes.
// NOTE: original names are not in the binary; structs are named by role and only declare
// the members these helpers touch (unknown fields keep their original offset).
#pragma once

#include <atomic>
#include <cstdint>

namespace snd::small {

struct ByteFlag1C {
    uint8_t byte_1C = 0;
    void Set(uint8_t v);
};

struct Word1C {
    uint32_t field_1C = 0;
    int Set(uint32_t v);  // returns 0 (success)
    int Clear();
};

struct VoiceBlock {
    uint8_t byte_58A = 0;
    int32_t state_17B0 = 0;
    uint32_t field_179C = 0, field_17A0 = 0, field_17A4 = 0;
    void MarkPending();
    void AdvanceState10To11();
    void SetDefaultTargets(uint32_t v);
};

struct SignedWord4 {
    uint32_t field_4 = 0;
    int Get() const;
};

struct BusyWord240 {
    uint32_t field_240 = 0;
    bool IsBusy() const;
};

struct Quad {
    uint32_t field_0, field_4, field_8;
    uint8_t byte_C;
    void Reset();
};

struct Eight {
    uint32_t w[8];
    void Clear();
};

struct StreamDesc {
    uint32_t flags_0;
    uint32_t field_4, field_8, field_C, field_10;
    int Configure(uint32_t a, uint32_t c, uint32_t b, uint32_t d);
    int ClearConfigured();
};

struct ParamBlock {
    uint32_t field_3C, field_40, field_50, field_60;
    float field_54;
    void Set(uint32_t a, uint32_t b, uint32_t c, float f);
};

struct PcmLimit {
    int32_t field_18;
    int ClipFor(int value) const;
};

struct Cursor {
    uint64_t base_0;
    int32_t offset_1C;
    uint64_t Position() const;
};

struct AtomicFlags64 {
    std::atomic<uint64_t> bits{0};
    uint32_t field_C = 0;
    void ResetToActive();
};

struct FlagOwner {
    AtomicFlags64* field_10;
    void RaiseFlag3();
};

struct SpinFlag80 {
    std::atomic<uint32_t> word_80{0};
    bool Release();
};

uint32_t BitmapAllocSize(uint32_t bitCount);

}  // namespace snd::small

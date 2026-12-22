// Small NavPower helpers whose owning classes are not identified yet: sort comparators,
// handle/offset conversions, 10-bit wrapping counters and trivial initialisers.
// NOTE: names describe behaviour; the original names are not in the binary.
#pragma once

#include <cstdint>

namespace navpower::util {

// Entries sorted by a float key: ascending at +0x10, descending at +0x0C (qsort style).
struct KeyedEntry {
    float field_00[3];
    float keyC;   // +0x0C
    float key10;  // +0x10
};
int CompareKey10Ascending(const KeyedEntry* a, const KeyedEntry* b);
int CompareKey0CDescending(const KeyedEntry* a, const KeyedEntry* b);

// Pool whose handles are offsets from its base address (+0x08).
struct OffsetPool {
    uint32_t field_00;
    uint32_t field_04;
    uint32_t base;
    // @func 0x006152BC ToOffset
    int32_t ToOffset(uint32_t address) const { return static_cast<int32_t>(address - base); }
    // @func 0x006152CC ToAddress
    uint32_t ToAddress(int32_t offset) const { return offset + base; }
};

// True when the signed count at +0x14 is zero.

// Pointer to an object whose first word is returned (null-safe).
struct IndirectHandle {
    const uint32_t* target;
    // @func 0x006279C0 FirstWord
    uint32_t FirstWord() const { return target ? *target : 0; }
};

struct PointerPair {
    void* first;
    void* second;
    // @func 0x006279E8 Clear
    void Clear() { first = second = nullptr; }
};

void ClearPointer(void** slot);
void SetMinusOne(float* value);

struct EnabledFlag {
    uint32_t field_00[2];
    uint8_t enabled;  // +0x08
    // @func 0x0064E1A0 Enable
    void Enable() { enabled = 1; }
};

// Converts microseconds-ish ticks to seconds with NavPower's timer scale.
float TicksToSeconds(float ticks);

// Zeroes a block of 32 words (0x80 bytes).
void ClearWords32(uint32_t words[32]);

}  // namespace navpower::util

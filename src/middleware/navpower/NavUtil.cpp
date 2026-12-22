#include "middleware/navpower/NavUtil.h"

namespace navpower::util {

// @func 0x006151D0 CompareKey10Ascending
int CompareKey10Ascending(const KeyedEntry* a, const KeyedEntry* b) {
    if (a->key10 < b->key10) return 1;
    if (a->key10 > b->key10) return -1;
    return 0;
}

// @func 0x006151F8 CompareKey0CDescending
int CompareKey0CDescending(const KeyedEntry* a, const KeyedEntry* b) {
    if (a->keyC > b->keyC) return 1;
    if (a->keyC < b->keyC) return -1;
    return 0;
}

// @func 0x0065EE78 ClearWords32
void ClearWords32(uint32_t words[32]) {
    for (int i = 0; i < 32; ++i) words[i] = 0;
}


// @func 0x006279FC ClearPointer
// @func 0x00627A0C
// @func 0x0063778C
void ClearPointer(void** slot) { *slot = nullptr; }

// @func 0x00627C1C SetMinusOne
void SetMinusOne(float* value) { *value = -1.0f; }

// @func 0x00657188 TicksToSeconds
float TicksToSeconds(float ticks) { return ticks * 2.98e-7f; }

}  // namespace navpower::util

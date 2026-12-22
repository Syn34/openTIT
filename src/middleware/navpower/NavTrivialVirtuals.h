// Trivial virtual overrides and getters of NavPower (bfx) classes, attributed via vtables.
// NOTE: method names are vtable slot indices (or the address for functions only called
// directly); the original method names are not in the binary.
#pragma once

#include <cstdint>

namespace navpower::trivial {

// vtable at 0x00F2C190
struct Vtbl00F2C190 {
    void slot2();
    void slot4();
    void slot5();
};


// vtable at 0x00F2C1C8
struct Vtbl00F2C1C8 {
    void slot2();
    void slot4();
};

// vtable at 0x00F2C5B0
struct Vtbl00F2C5B0 {
    int slot2() const;
    void slot3();
    void slot4();
    void slot5();
};

// vtable at 0x00F2C6E8
struct Vtbl00F2C6E8 {
    void slot5();
};

// vtable at 0x00F2C990
struct Vtbl00F2C990 {
    void slot2();
};

// vtable at 0x00F2C2C0
struct Vtbl00F2C2C0 {
    int slot2() const;
};

// vtable at 0x00F2C3B0
struct bfxBoolParam {
    uint8_t pad_0[0xC];
    uint32_t field_C;
    uint32_t slot2() const;
};

// vtable at 0x00F2C4B8
struct Vtbl00F2C4B8 {
    uint8_t pad_0[0xC];
    uint32_t field_C;
    uint32_t field_10;
    uint32_t slot2() const;
    uint32_t slot3() const;
};


// Trivial functions with no vtable reference (called directly).
struct DirectCalls {
    uint8_t pad_0[0x4];
    uint32_t field_4;
    uint8_t pad_8[0x8];
    float field_10;
    uint8_t pad_14[0x14];
    uint32_t field_28;
    void Fn006150D0();
    void Fn006279BC();
    void Fn00627A1C();
    void Fn0065B0B0();
    void Fn0065B0B4();
    void Fn0069D9E8();
    uint32_t Fn006279E0() const;
    uint32_t Fn0066B4F4() const;
    float Fn0068A8C4() const;
    uint32_t Fn0070AEF0() const;
    uint32_t Fn0070AEF8() const;
    int Fn0070AF58() const;
    int Fn00A79900() const;
};

}  // namespace navpower::trivial

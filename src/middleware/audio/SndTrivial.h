// Trivial virtual overrides and constant-return functions of the Sony audio libraries.
// NOTE: method names are vtable slot indices (or the address for functions only called
// directly); the original method names are not in the binary.
#pragma once

#include <cstdint>

namespace snd::trivial {

// vtable at 0x00F10884
struct Vtbl00F10884 {
    void slot19();
};

// Trivial functions with no vtable reference (called directly).
struct DirectCalls {
    uint32_t field_0;
    void Fn006E35AC();
    void Fn00700680();
    int Fn006E2900() const;
    int Fn006ED9A8() const;
    int Fn006EFE3C() const;
    int Fn007039C8() const;
    int Fn007039D0() const;
    int Fn007039D8() const;
    uint32_t Fn00705258() const;
};

}  // namespace snd::trivial

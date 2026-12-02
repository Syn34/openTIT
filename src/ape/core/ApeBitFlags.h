// openTIT - A word of numbered flags (bit i = flag i).
//
// The console emitted the accessors of this small template out of line for
// a 32-bit word and an 8-bit word; the callers are game objects that keep
// sets of boolean options this way.
#pragma once

#include <cstdint>

namespace ape {

template <class Word>
struct ApeBitFlags {
    Word bits = 0;

    // @func 0x0077B114 ApeBitFlags<uint32_t>::Test
    // @func 0x007613EC ApeBitFlags<uint8_t>::Test
    bool Test(uint32_t index) const { return (bits & Word(1u << index)) != 0; }

    // @func 0x0077B13C ApeBitFlags<uint32_t>::Set
    void Set(uint32_t index, bool on)
    {
        const Word mask = Word(1u << index);
        if (on)
            bits = Word(bits | mask);
        else
            bits = Word(bits & ~mask);
    }
};

} // namespace ape

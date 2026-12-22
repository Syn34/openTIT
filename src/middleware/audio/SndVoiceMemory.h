// Voice data addresses. The library names sample data by 32-bit words (the console's
// addresses): voice requests, sampler parameter blocks and stream buffers all carry them,
// and it does arithmetic on them (loop points, headers). On the PC every block that can hold
// voice data is registered here and gets a range of 32-bit addresses of its own.
#pragma once

#include <cstddef>
#include <cstdint>

namespace snd::voicemem {

// Makes `bytes` of memory at `base` addressable; registering a block that is already known
// (same base) resizes it.
void Register(const void* base, size_t bytes);
void Unregister(const void* base);

// 32-bit address of a byte inside (or just past the end of) a registered block; 0, with a
// report, for any other memory.
uint32_t AddressOf(const void* data);

// The memory behind an address and how many bytes follow it in its block; null for 0 and
// for addresses of blocks that are gone.
struct Span {
    const uint8_t* data = nullptr;
    size_t bytes = 0;
};
Span Resolve(uint32_t address);

}  // namespace snd::voicemem

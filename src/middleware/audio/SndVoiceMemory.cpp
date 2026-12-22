#include "middleware/audio/SndVoiceMemory.h"

#include <algorithm>
#include <mutex>
#include <vector>

#include "middleware/audio/SndLog.h"

namespace snd::voicemem {

namespace {

struct Block {
    const uint8_t* base;
    size_t bytes;
    uint32_t address;
};

constexpr uint32_t kFirstAddress = 0x10000;  // small numbers stay invalid
constexpr uint32_t kGuard = 0x100;           // between blocks, so one's end is not the next's start

std::mutex g_lock;
std::vector<Block> g_blocks;  // by address

// Lowest free address range that holds `bytes`; 0 when the space is full.
uint32_t FindRange(size_t bytes) {
    uint64_t at = kFirstAddress;
    for (const Block& block : g_blocks) {
        if (at + bytes + kGuard <= block.address) break;
        at = (uint64_t(block.address) + block.bytes + kGuard + 0xFF) & ~uint64_t(0xFF);
    }
    return at + bytes + kGuard <= 0xFFFFFFFFull ? uint32_t(at) : 0;
}

void Remove(const void* base) {
    g_blocks.erase(std::remove_if(g_blocks.begin(), g_blocks.end(), [base](const Block& b) { return b.base == base; }),
                   g_blocks.end());
}

}  // namespace

void Register(const void* base, size_t bytes) {
    if (!base || bytes == 0) return;
    std::lock_guard<std::mutex> guard(g_lock);
    Remove(base);
    const uint32_t address = FindRange(bytes);
    if (address == 0) {
        ErrorPrintf("Voice memory: no address range left for %u bytes\n", unsigned(bytes));
        return;
    }
    const Block block{static_cast<const uint8_t*>(base), bytes, address};
    g_blocks.insert(std::upper_bound(g_blocks.begin(), g_blocks.end(), block,
                                     [](const Block& a, const Block& b) { return a.address < b.address; }),
                    block);
}

void Unregister(const void* base) {
    std::lock_guard<std::mutex> guard(g_lock);
    Remove(base);
}

uint32_t AddressOf(const void* data) {
    if (!data) return 0;
    const auto at = reinterpret_cast<uintptr_t>(data);
    {
        std::lock_guard<std::mutex> guard(g_lock);
        for (const Block& block : g_blocks) {
            const auto base = reinterpret_cast<uintptr_t>(block.base);
            if (at >= base && at - base <= block.bytes) return block.address + uint32_t(at - base);
        }
    }
    ErrorPrintf("Voice memory: %p is not in a registered block\n", data);
    return 0;
}

Span Resolve(uint32_t address) {
    std::lock_guard<std::mutex> guard(g_lock);
    for (const Block& block : g_blocks)
        if (address >= block.address && address - block.address < block.bytes)
            return {block.base + (address - block.address), block.bytes - (address - block.address)};
    return {};
}

}  // namespace snd::voicemem

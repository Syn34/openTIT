// hkpShapeKeyTable: a small hash set of shape keys (used by the collision-filter and
// compound-shape code to remember which sub-shapes are disabled). 32 buckets live in
// one allocation; a full bucket chains to overflow blocks of the same 256-byte size.
#pragma once
#include <cstdint>

namespace hk {

class ShapeKeyTable {
public:
    static constexpr int kNumLists = 32;
    static constexpr int kKeysPerBlock = 63;

    struct Block {
        std::uint32_t keys[kKeysPerBlock];
        Block* next;   // overflow block, or null
    };
    static_assert(sizeof(std::uint32_t) * kKeysPerBlock == 0xFC, "next follows 63 keys");

    // Frees every bucket and overflow block; the table is empty afterwards.
    void clear();

    // hkTypeInfo cleanup for a table loaded from a packfile: releases its blocks.
    static void cleanupLoadedObject(void* table);
    // hkTypeInfo cleanup of one loaded bucket: frees the overflow blocks behind it.
    static void cleanupLoadedBlock(void* block);

private:
    // Frees the overflow chain that hangs off `block` (not `block` itself).
    static void freeOverflowChain(Block* block);

    Block* m_lists = nullptr;             // kNumLists buckets, or null when never used
    std::uint32_t m_occupancyBitField = 0;
};

} // namespace hk

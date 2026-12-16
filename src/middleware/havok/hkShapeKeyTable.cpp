// hkpShapeKeyTable storage release (see hkShapeKeyTable.h).
#include "middleware/havok/hkShapeKeyTable.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

// Overflow blocks are freed deepest first; the console build unrolls this recursion
// nine levels deep, which changes nothing about the result.
// @func 0x009BEA50 hkpShapeKeyTable::freeOverflowChain
void ShapeKeyTable::freeOverflowChain(Block* block)
{
    Block* next = block->next;
    if (!next)
        return;
    freeOverflowChain(next);
    MemoryRouter::getInstance().heap().blockFree(next, sizeof(Block));
}

// @func 0x0099D384 hkpShapeKeyTable::Block::cleanupLoadedObject
void ShapeKeyTable::cleanupLoadedBlock(void* block)
{
    freeOverflowChain(static_cast<Block*>(block));
}

// @func 0x009BED60 hkpShapeKeyTable::clear
void ShapeKeyTable::clear()
{
    if (m_lists) {
        for (int i = 0; i < kNumLists; ++i) {
            Block* overflow = m_lists[i].next;
            if (!overflow)
                continue;
            freeOverflowChain(overflow);
            MemoryRouter::getInstance().heap().blockFree(overflow, sizeof(Block));
        }
        easyFree(MemoryRouter::getInstance().heap(), m_lists);
        m_lists = nullptr;
    }
    m_occupancyBitField = 0;
}

// @func 0x0099D33C hkpShapeKeyTable::cleanupLoadedObject
void ShapeKeyTable::cleanupLoadedObject(void* table)
{
    static_cast<ShapeKeyTable*>(table)->clear();
}

} // namespace hk

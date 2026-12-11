#include "middleware/audio/MsRing.h"

namespace snd::ms {

// @func 0x006FACDC RingIndex::Init
void RingIndex::Init(int32_t slotCount) {
    capacity = slotCount;
    read = write = reserve = 0;
}

// @func 0x006FACF4 RingIndex::IsFull
bool RingIndex::IsFull() const { return (write + capacity) % (2 * capacity) == read; }

// @func 0x006FAD24 RingIndex::IsEmpty
bool RingIndex::IsEmpty() const { return write == read; }

// @func 0x006FAD3C RingIndex::ReadSlot
int32_t RingIndex::ReadSlot() const { return read % capacity; }

// @func 0x006FAD58 RingIndex::WriteSlot
int32_t RingIndex::WriteSlot() const { return write % capacity; }

// @func 0x006FAD74 RingIndex::AdvanceRead
void RingIndex::AdvanceRead() { read = (read + 1) % (2 * capacity); }

// @func 0x006FAD98 RingIndex::AdvanceWrite
void RingIndex::AdvanceWrite() { write = (write + 1) % (2 * capacity); }

// @func 0x006FADBC RingIndex::IsReserveFull
bool RingIndex::IsReserveFull() const { return (reserve + capacity) % (2 * capacity) == read; }

// @func 0x006FADEC RingIndex::ReadMinusReserve
int32_t RingIndex::ReadMinusReserve() const {
    int32_t diff = read - reserve;
    if (diff < 0) diff += 2 * capacity;
    return diff;
}

// @func 0x006FAE1C RingIndex::AdvanceReserve
void RingIndex::AdvanceReserve() { reserve = (reserve + 1) % (2 * capacity); }

// @func 0x006FAEE8 DivideAligned128
uint32_t DivideAligned128(uint32_t a, uint32_t b) { return (a / b) & ~0x7Fu; }

// @func 0x007053A4 LapCursors::AdvanceWrite
void LapCursors::AdvanceWrite() {
    if (++writeSlot >= count) {
        writeSlot = 0;
        ++writeLap;
    }
}

// @func 0x0070540C LapCursors::AdvanceRead
void LapCursors::AdvanceRead() {
    if (++readSlot >= count) {
        readSlot = 0;
        ++readLap;
    }
}

// @func 0x00705260 LapCursors::LapsAhead
uint32_t LapCursors::LapsAhead() const { return writeLap - readLap; }

}  // namespace snd::ms

#include "middleware/audio/MsRing.h"

#include <cstdio>
#include <cstring>

#include "middleware/audio/SndFile.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndSmall2.h"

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

// @func 0x006FAEF4 StreamManager::Init
uint32_t StreamManager::Init(uint8_t* base, uint32_t size, uint32_t count) {
    std::memset(this, 0, sizeof *this);
    bufferBase_698 = base;
    field_69C = static_cast<int32_t>((size / count) & ~0x7Fu);
    // The manager starts with the flag entry table (entries at +0x14).
    auto* flags = reinterpret_cast<small2::FlagEntryTable*>(this);
    flags->Init(count);
    for (uint32_t i = 0; i < count; ++i) SetEntryValue(static_cast<int>(i), static_cast<int32_t>(i * field_69C));
    flags->Reset();
    for (int i = 0; i < 16; ++i) perStream[i] = -1;
    return static_cast<uint32_t>(field_69C);
}

r13::Stream* g_streamChannels = nullptr;
int32_t g_streamChannelCount = 0;

// @func 0x00703B58 FileAsyncIsReadComplete
int32_t FileAsyncIsReadComplete(uint32_t, uint32_t, int32_t channel, int32_t slotIndex) {
    StreamSlot* slot = g_streamChannels[channel].manager_8.GetSlot(slotIndex);
    if (slot->aioResult_38 < 0) {
        const char* text;
        switch (static_cast<uint32_t>(slot->aioError_2C)) {
        case 0x8001002F: text = "CELL_FS_ENXIO - Did you initialize for async IO by calling cellFsAioInit(dir)?"; break;
        case 0x8001002A: text = "CELL_FS_EBADF - file descriptor is invalid"; break;
        case 0x8001000D: text = "CELL_FS_EFAULT - aio, id or func is NULL"; break;
        case 0x8001000A: text = "CELL_FS_EBUSY - too many outstanding async read requests."; break;
        default: text = "Unrecognized error."; break;
        }
        std::printf("ERROR in sndHost_FileAsyncIsReadComplete: %s\n", text);
    } else if (slot->aioResult_38 > 0 && slot->requested_30 != slot->received_34) {
        std::printf("ERROR in sndHost_FileAsyncIsReadComplete: attempt to read past EOF\n");
        slot->aioResult_38 = -4;
    }
    return slot->aioResult_38;
}

// @func 0x007039E0 FileAsyncRead
int32_t FileAsyncRead(int32_t fd, void* buffer, uint32_t size, int64_t offset, uint32_t, uint32_t, uint32_t,
                      int32_t channel, int32_t slotIndex) {
    StreamSlot* slot = g_streamChannels[channel].manager_8.GetSlot(slotIndex);
    slot->fd_00 = fd;
    slot->offset_08 = static_cast<uint64_t>(offset);
    slot->size_18 = size;
    slot->aioError_2C = 0;
    slot->aioResult_38 = 0;
    slot->aioId_28 = -1;
    slot->requested_30 = static_cast<int32_t>(size);
    slot->received_34 = 0;
    uint32_t got = 0;
    const bool ok = file::Seek(fd, offset, 0) >= 0 && file::Read(fd, buffer, size, &got) >= 0;
    if (!ok) {
        std::printf("ERROR in sndHost_FileAsyncReadFunction: %s\n", "CELL_FS_EBADF - file descriptor is invalid");
        return -4;
    }
    // Completion (0x00703CB8 in the original runs from the cellFs callback).
    slot->received_34 = static_cast<int32_t>(got);
    slot->aioResult_38 = 1;
    return 0;
}

}  // namespace snd::ms

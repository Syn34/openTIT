// MultiStream helpers: the mirrored-index ring buffer used for request/packet queues, and
// plain accessors of the stream manager's per-slot bookkeeping.
#pragma once

#include <cstddef>
#include <cstdint>

namespace snd::r13 { struct Stream; struct StreamDesc; }

namespace snd::ms {

// Ring buffer of `capacity` slots whose indices run modulo 2*capacity, so "full" and "empty"
// can be told apart without a separate count. `reserve` is a third cursor that claims slots
// ahead of the writer.
struct RingIndex {
    int32_t capacity;
    int32_t read;
    int32_t write;
    int32_t reserve;

    void Init(int32_t slotCount);
    bool IsFull() const;
    bool IsEmpty() const;
    int32_t ReadSlot() const;
    int32_t WriteSlot() const;
    void AdvanceRead();
    void AdvanceWrite();
    bool IsReserveFull() const;
    int32_t ReadMinusReserve() const;
    void AdvanceReserve();
};

// Pair of cursors over a ring of `count` slots, each with a running total of the slots it
// has passed, so the writer's lead over the reader (filled slots) is writeLap - readLap.
// NOTE: the "lap" members are those totals (every advance counts, not only wrap-arounds).
struct LapCursors {
    uint32_t count;
    uint32_t writeSlot;
    uint32_t writeLap;
    uint32_t readSlot;
    uint32_t readLap;

    void AdvanceWrite();
    void AdvanceRead();
    uint32_t LapsAhead() const;
};

// Quotient of a / b rounded down to a multiple of 128 bytes (DMA granularity).
uint32_t DivideAligned128(uint32_t a, uint32_t b);

// Per-stream record kept by the manager (0x58 bytes).
struct StreamSlot {
    // Async read request (CellFsAio layout up to +0x28).
    int32_t fd_00;
    uint32_t pad_04;
    uint64_t offset_08;
    uint32_t buffer_10;      // NOTE: 32-bit PS3 address; the port keeps the pointer in the request table
    uint32_t pad_14;
    uint64_t size_18;
    uint64_t userData_20;
    int32_t aioId_28;
    int32_t aioError_2C;     // CELL_FS_* code of a failed async read
    int32_t requested_30;    // bytes asked for
    int32_t received_34;     // bytes delivered
    int32_t aioResult_38;    // < 0 failed, > 0 finished, 0 pending
    int32_t field_3C;
    struct r13::StreamDesc* desc_40;  // file record the read is for (32-bit word on the PS3)
    int32_t field_44;
    int32_t field_48;
    int32_t field_4C;
    int32_t field_50;
    int32_t field_54;
};
// NOTE: 0x58 bytes on the PS3.

struct ManagerEntry12 {
    int32_t value;
    int32_t field_04;
    int32_t field_08;
};

// NOTE: only the fields touched by the accessors below are laid out; names are offsets.
struct StreamManager {
    uint8_t field_000[0x14];
    ManagerEntry12 entries[16];  // 0x14
    int32_t perStream[17];       // 0xD4
    StreamSlot slots[16];        // 0x118
    // NOTE: the PS3 keeps the 32-bit buffer address here and absolute addresses in the
    // entries; the port keeps the native base and the entries' offsets from it.
    uint8_t* bufferBase_698;
    int32_t field_69C;  // bytes of one buffer

    // Start of buffer `index`.
    uint8_t* EntryData(int index) const { return bufferBase_698 + entries[index].value; }
    // @func 0x006FB034 StreamManager::GetEntryValue
    int32_t GetEntryValue(int index) const { return entries[index].value; }
    // @func 0x00705438 StreamManager::SetEntryValue
    void SetEntryValue(int index, int32_t value) { entries[index].value = value; }
    // @func 0x00705458 StreamManager::GetEntryField04
    int32_t GetEntryField04(int index) const { return entries[index].field_04; }
    // @func 0x00705478 StreamManager::SetEntryField04
    void SetEntryField04(int index, int32_t value) { entries[index].field_04 = value; }
    // Public wrapper around GetEntryField04.
    // @func 0x006FB05C StreamManager::EntryField04
    int32_t EntryField04(int index) const { return GetEntryField04(index); }
    // @func 0x006FB054 StreamManager::GetField69C
    int32_t GetField69C() const { return field_69C; }
    // @func 0x006FB080 StreamManager::GetPerStream
    int32_t GetPerStream(int index) const { return perStream[index]; }
    // @func 0x006FB09C StreamManager::SetPerStream
    void SetPerStream(int index, int32_t value) { perStream[index] = value; }
    // @func 0x006FB1A4 StreamManager::GetSlot
    StreamSlot* GetSlot(int index) { return &slots[index]; }
    // @func 0x006FB1F0 StreamManager::GetSlot40
    r13::StreamDesc* GetSlot40(int i) const { return slots[i].desc_40; }
    // @func 0x006FB218 StreamManager::SetSlot40
    void SetSlot40(int i, r13::StreamDesc* desc) { slots[i].desc_40 = desc; }
    // @func 0x006FB104 StreamManager::GetSlot44
    int32_t GetSlot44(int i) const { return slots[i].field_44; }
    // @func 0x006FB12C StreamManager::SetSlot44
    void SetSlot44(int i, int32_t v) { slots[i].field_44 = v; }
    // @func 0x006FB0B4 StreamManager::GetSlot48
    int32_t GetSlot48(int i) const { return slots[i].field_48; }
    // @func 0x006FB0DC StreamManager::SetSlot48
    void SetSlot48(int i, int32_t v) { slots[i].field_48 = v; }
    // @func 0x006FB154 StreamManager::GetSlot4C
    int32_t GetSlot4C(int i) const { return slots[i].field_4C; }
    // @func 0x006FB17C StreamManager::SetSlot4C
    void SetSlot4C(int i, int32_t v) { slots[i].field_4C = v; }
    // @func 0x006FB1C8 StreamManager::SetSlot50
    void SetSlot50(int i, int32_t v) { slots[i].field_50 = v; }

    // Clears the manager and splits [base, base + size) into `count` equal 128-byte aligned
    // per-stream buffers; returns the buffer size.
    uint32_t Init(uint8_t* base, uint32_t size, uint32_t count);
};
static_assert(offsetof(StreamManager, slots) == 0x118);

// The MultiStream channel table: one r13::Stream record (0x1F58 bytes in the original) per
// channel; its buffer manager is Stream::manager_8.
using StreamChannelRecord = r13::Stream;
extern r13::Stream* g_streamChannels;  // NOTE: 0x00F8E94C
extern int32_t g_streamChannelCount;           // NOTE: 0x011D8AF8

// sndHost_FileAsyncIsReadComplete: state of the async read of `slot` on `channel`. Failed
// reads are reported with the cellFs error text; a finished read that delivered fewer
// bytes than asked becomes -4 (read past EOF).
int32_t FileAsyncIsReadComplete(uint32_t, uint32_t, int32_t channel, int32_t slot);
// sndHost_FileAsyncRead: starts reading `size` bytes at `offset` of `fd` into `buffer` for
// `slot` of `channel`. 0 started, 1 busy (retry later), -4 failed. The host performs the
// read at once and completes the slot like the original completion callback.
int32_t FileAsyncRead(int32_t fd, void* buffer, uint32_t size, int64_t offset, uint32_t, uint32_t, uint32_t,
                      int32_t channel, int32_t slot);

}  // namespace snd::ms

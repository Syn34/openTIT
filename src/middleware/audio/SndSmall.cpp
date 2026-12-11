#include "middleware/audio/SndSmall.h"

namespace snd::small {

// @func 0x0070E460 ByteFlag1C::Set
void ByteFlag1C::Set(uint8_t v) { byte_1C = v; }

// @func 0x00714500 Word1C::Set
int Word1C::Set(uint32_t v) {
    field_1C = v;
    return 0;
}
// @func 0x0071450C Word1C::Clear
int Word1C::Clear() {
    field_1C = 0;
    return 0;
}

// @func 0x00701084 VoiceBlock::MarkPending
void VoiceBlock::MarkPending() { byte_58A = 1; }
// @func 0x00701090 VoiceBlock::AdvanceState10To11
void VoiceBlock::AdvanceState10To11() {
    if (state_17B0 == 10) state_17B0 = 11;
}
// Fills the two optional target slots with v when they are still unset; field_179C
// follows field_17A0.
// @func 0x006F8820 VoiceBlock::SetDefaultTargets
void VoiceBlock::SetDefaultTargets(uint32_t v) {
    if (field_17A4 == 0) field_17A4 = v;
    if (field_17A0 == 0) {
        field_17A0 = v;
        field_179C = v;
    }
}

// @func 0x00703D14 SignedWord4::Get
int SignedWord4::Get() const { return int32_t(field_4); }

// @func 0x006F6818 BusyWord240::IsBusy
bool BusyWord240::IsBusy() const { return field_240 != 0; }

// @func 0x0070DC70 Quad::Reset
void Quad::Reset() {
    byte_C = 0;
    field_0 = field_4 = field_8 = 0;
}

// @func 0x00716270 Eight::Clear
void Eight::Clear() {
    for (uint32_t& v : w) v = 0;
}

// @func 0x00715524 StreamDesc::Configure
int StreamDesc::Configure(uint32_t a, uint32_t c, uint32_t b, uint32_t d) {
    field_4 = a;
    field_C = c;
    field_8 = b;
    field_10 = d;
    flags_0 |= 2;  // configured
    return 0;
}
// @func 0x00715548 StreamDesc::ClearConfigured
int StreamDesc::ClearConfigured() {
    flags_0 &= ~2u;
    return 0;
}

// @func 0x0070EFD0 ParamBlock::Set
void ParamBlock::Set(uint32_t a, uint32_t b, uint32_t c, float f) {
    field_3C = a;
    field_40 = b;
    field_50 = c;
    field_54 = f;
    field_60 = 0;
}

// Saturation value: full positive scale below the limit, full negative at/above it.
// @func 0x006E2964 PcmLimit::ClipFor
int PcmLimit::ClipFor(int value) const { return value < field_18 ? 0x7FFF : -0x7FFF; }

// @func 0x006FDB14 Cursor::Position
uint64_t Cursor::Position() const { return base_0 + int64_t(offset_1C); }

// Clears field_C, then atomically sets bit 0 (active) and clears bit 1.
// @func 0x00710170 AtomicFlags64::ResetToActive
void AtomicFlags64::ResetToActive() {
    field_C = 0;
    uint64_t cur = bits.load();
    while (!bits.compare_exchange_weak(cur, (cur & ~2ull) | 1ull)) {
    }
}

// @func 0x00710734 FlagOwner::RaiseFlag3
void FlagOwner::RaiseFlag3() { field_10->bits.fetch_or(8); }

// Atomically clears bit 0; returns whether it was set.
// @func 0x0070F0DC SpinFlag80::Release
bool SpinFlag80::Release() { return (word_80.fetch_and(~1u) & 1u) != 0; }

// Bytes for a bitmap of bitCount bits rounded up to 32-bit words, plus a 12-byte header.
// @func 0x007160D4 BitmapAllocSize
uint32_t BitmapAllocSize(uint32_t bitCount) { return ((bitCount + 31) / 32) * 4 + 12; }

}  // namespace snd::small

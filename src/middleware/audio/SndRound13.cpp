// Assorted 989snd / MultiStream helpers. See SndRound13.h.
#include "middleware/audio/SndRound13.h"

#include <cerrno>
#include <cfenv>
#include <cmath>
#include <cstdio>
#include <limits>

#include "middleware/audio/SndApi.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndSmall3.h"
#include "crt/libc/Libc.h"

namespace snd::r13 {

// The host has no page-attribute query; any non-null range inside our own address space
// is treated as accessible.
// @func 0x00716F14 IsReadableRange
bool IsReadableRange(const void* addr, uint32_t size) { return addr != nullptr && size != 0; }

// @func 0x00716FF0 IsWritableRange
bool IsWritableRange(const void* addr, uint32_t size) { return addr != nullptr && size != 0; }

constexpr uint32_t kStreamPauseBit = 8;

// @func 0x00703718 StreamPauseSound
void StreamPauseSound(uint32_t handle) {
    if (hand::SoundInstance* s = hand::GetSoundInstance(handle)) hand::PauseInstance(s, true, kStreamPauseBit);
}

// @func 0x00703754 StreamUnpauseSound
void StreamUnpauseSound(uint32_t handle) {
    if (hand::SoundInstance* s = hand::GetSoundInstance(handle)) hand::UnpauseInstance(s, true, kStreamPauseBit);
}

VoiceHandleEntry g_voiceHandles[8] = {};
int32_t g_voiceHandleCount = 0;
VoiceHandleReleaseFn g_voiceHandleRelease = nullptr;

// @func 0x006F3810 VoiceHandleForIndex
uint32_t VoiceHandleForIndex(uint32_t index) {
    if (index > 8) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", 0x1147);
        return 0;
    }
    for (const VoiceHandleEntry& e : g_voiceHandles)
        if (e.index_8 == static_cast<int32_t>(index)) return e.handle_0;
    return 0;
}

// @func 0x006F5CB0 ReleaseVoiceHandle
void ReleaseVoiceHandle(uint32_t handle) {
    for (VoiceHandleEntry& e : g_voiceHandles) {
        if (e.handle_0 != handle) continue;
        e.handle_0 = 0;
        if (g_voiceHandleRelease) g_voiceHandleRelease(handle, 0, 1);
        --g_voiceHandleCount;
        return;
    }
}

// @func 0x006FAE40 StreamChannelTable::Reset
void StreamChannelTable::Reset() {
    flags.Reset();
    for (int32_t& id : channelIds_D4) id = -1;
}

int32_t g_streamVoicesReleased = 0;

// @func 0x006FEABC StreamVoiceCallback
void StreamVoiceCallback(void*, StreamVoiceSink* sink, int32_t type) {
    switch (type) {
    case 1:
    case 2:
    case 4:
        if (StreamVoiceOwner* owner = sink->owner_23C; owner && owner->voiceId_1E94 != -1) {
            owner->voiceId_1E94 = -1;
            ++g_streamVoicesReleased;
        }
        break;
    case 3:
    case 5:
        break;
    default:
        ErrorPrintf("%s(%d) : Invalid voice callback type %d.\n", "src/common/snd_stream_scream.cpp", 0x63, type);
        break;
    }
}

// @func 0x00713C30 DecodeState::Reset
void DecodeState::Reset() {
    field_0 = 0;
    field_4 = -1;
    for (uint32_t& w : words_8) w = 0;
    field_3C = 0;
    for (uint32_t& w : words_48) w = 0;
    field_100 = field_104 = 0;
    field_108 = field_10C = -1;
    field_110 = 0;
    field_124 = field_138 = field_14C = field_158 = 0;
}

StreamHandler* g_streamHandlers = nullptr;
uint32_t g_streamHandlerCount = 0;

namespace {
constexpr const char* kStreamFile = "src/common/snd_stream.cpp";
StreamHandler* LookupStream(uint32_t handle, uint32_t* slotOut) {
    if (hand::HandleType(handle) != 4) return nullptr;
    const uint32_t slot = hand::HandleSlot(handle);
    if (slot >= g_streamHandlerCount) {
        ErrorPrintf("%s(%d) : ERROR bogus handle 0x%08X passed to SndStreamEx function.\n", kStreamFile, 0xCF, handle);
        return nullptr;
    }
    hand::SoundInstance* instance = hand::GetSoundInstance(handle);
    if (!instance) return nullptr;
    StreamHandler* h = &g_streamHandlers[slot];
    if (reinterpret_cast<void*>(h) != instance) return nullptr;
    *slotOut = slot;
    return h;
}
}  // namespace

// @func 0x006F6660 StreamHandlerFromHandle
StreamHandler* StreamHandlerFromHandle(uint32_t handle) {
    uint32_t slot;
    return LookupStream(handle, &slot);
}

// @func 0x006F671C StreamFromHandle
Stream* StreamFromHandle(uint32_t handle) {
    uint32_t slot;
    StreamHandler* h = LookupStream(handle, &slot);
    if (!h) return nullptr;
    if (!h->topOfTree_245) {
        ErrorPrintf("%s(%d) : ERROR SndStreamEx 0x%08X handle not top of tree.\n", kStreamFile, 0xEB, handle);
        return nullptr;
    }
    return h->stream_57C;
}

// @func 0x00700684 DumpStreamInfo
void DumpStreamInfo(StreamHandler* handler) {
    if (!handler->topOfTree_245 || !handler->stream_57C) return;
    const StreamDesc* d = handler->stream_57C->desc_1E5C;
    if (!d || !d->valid_12) return;
    static const char* const kTypes[] = {"Unknown", "MSWAV", "VAG", "VPK", "XVAG", "MP3", "XVAG_MP3"};
    ErrorPrintf("path: %s\n", d->path_190);
    ErrorPrintf("userContext: %d\n", d->userContext_C);
    ErrorPrintf("dataType: %s\n", d->dataType_14 <= 6 ? kTypes[d->dataType_14] : kTypes[0]);
    ErrorPrintf("sampleRate: %f\n", static_cast<double>(d->sampleRate_58));
    ErrorPrintf("numChannels: %d\n", d->numChannels_17);
}

uint32_t g_streamBufferHandOffs = 0;
uint32_t g_streamBufferFrees = 0;

// @func 0x006F6830 StreamBufferUser::FreeStreamBuffer
void StreamBufferUser::FreeStreamBuffer() {
    if (!holdsBuffer_6B0) return;
    if (StreamBufferClaim* claim = claim_6AC) {
        if (claim->owner_0 == this) {
            claim->owner_0 = claim->thief_4;  // the thief inherits the buffer
            claim->thief_4 = nullptr;
            ++g_streamBufferHandOffs;
        } else if (claim->thief_4 == this) {
            claim->thief_4 = nullptr;
            ++g_streamBufferHandOffs;
        } else {
            ErrorPrintf("%s(%d) : sndsi_FreeStreamBuffer: but not owner or thief! streamHandler = %p\n",
                        kStreamFile, 0x163, static_cast<void*>(this));
        }
        claim_6AC = nullptr;
    }
    ++g_streamBufferFrees;
    holdsBuffer_6B0 = 0;
}

// @func 0x007066D8 SetFpExceptionFlags
int SetFpExceptionFlags(uint32_t mask) {
    int excepts = 0;
    if (mask & small2::kFpInvalid) excepts |= FE_INVALID;
    if (mask & small2::kFpOverflow) excepts |= FE_OVERFLOW;
    if (mask & small2::kFpUnderflow) excepts |= FE_UNDERFLOW;
    if (mask & small2::kFpDivByZero) excepts |= FE_DIVBYZERO;
    if (mask & small2::kFpInexact) excepts |= FE_INEXACT;
    if (excepts) std::feraiseexcept(excepts);
    return 0;
}

// @func 0x00706AFC Exp2f
float Exp2f(float x) { return std::exp2(x); }

uint32_t g_brbReportFlags = 0;

// @func 0x0070D5A4 BrbReport
void BrbReport(const char* message, int32_t severity) {
    if (g_brbReportFlags & 4) return;
    switch (severity) {
    case 0: std::printf("\n\n*****   BRB !!!FATAL ERROR!!! REPORT   *****\n\n"); break;
    case 1: std::printf("\n\n**********    BRB ERROR REPORT    **********\n\n"); break;
    case 2: std::printf("\n\n**********   BRB WARNING REPORT   **********\n\n"); break;
    case 3: std::printf("INFO: "); break;
    default: std::printf("CLIENT: "); break;
    }
    if (severity < 3)
        std::printf("%s\n********************************************\n\n", message);
    else
        std::printf("%s\n", message);
}

// @func 0x006FD608 ParseMp3FrameHeader
int32_t ParseMp3FrameHeader(const uint8_t* header, Mp3FrameInfo* out) {
    static const int32_t kBitrates[16] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, -1};
    static const int32_t kSampleRates[4] = {44100, 48000, 32000, 0};
    static const uint8_t kChannels[4] = {2, 2, 2, 1};  // stereo, joint, dual, mono
    if (header[0] != 0xFF || header[1] != 0xFB) return 1;
    out->bitrateKbps_0 = kBitrates[header[2] >> 4];
    out->sampleRate_4 = kSampleRates[(header[2] >> 2) & 3];
    out->channels_D = kChannels[header[3] >> 6];
    out->padded_C = (header[2] & 2) ? 1 : 0;
    out->frameBytes_8 = 144000 * out->bitrateKbps_0 / out->sampleRate_4 + out->padded_C;
    return 0;
}

// @func 0x0070D9B0 SortedList::Insert
void SortedList::Insert(SortedListNode* node, Compare cmp, void* ctx) {
    ++count_8;
    if (!head_0 && !tail_4) {
        head_0 = tail_4 = node;
        node->prev_0 = node->next_4 = nullptr;
        return;
    }
    if (cmp(head_0, node, ctx) < 0) {
        node->prev_0 = nullptr;
        node->next_4 = head_0;
        head_0->prev_0 = node;
        head_0 = node;
        return;
    }
    SortedListNode* cur = head_0;
    while (SortedListNode* next = cur->next_4) {
        if (cmp(next, node, ctx) < 0) {
            node->prev_0 = cur;
            node->next_4 = next;
            next->prev_0 = node;
            cur->next_4 = node;
            return;
        }
        cur = next;
    }
    node->prev_0 = cur;
    node->next_4 = nullptr;
    cur->next_4 = node;
    tail_4 = node;
}

uint8_t* g_midiBuffers = nullptr;
uint32_t g_midiBufferCount = 0;
uint32_t g_midiBufferStride = 0;
uint32_t g_midiBufferUsedMask = 0;
uint32_t g_midiBufferFrees = 0;

// @func 0x00700F48 FreeMidiBuffer
int32_t FreeMidiBuffer(MidiBufferUser* user) {
    if (!user || !user->buffer_78) return 0;
    constexpr const char* kFile = "src/common/snd_stream_threading.cpp";
    uint8_t* buffer = user->buffer_78;
    int32_t result = -0x6B;
    uint32_t index = 0;
    while (index < g_midiBufferCount && g_midiBuffers + index * g_midiBufferStride != buffer) ++index;
    if (index == g_midiBufferCount) {
        ErrorPrintf("%s(%d) : ERROR Unrecognized MIDI buffer at %p.\n", kFile, 0x68, static_cast<void*>(buffer));
    } else if (!(g_midiBufferUsedMask & (1u << index))) {
        ErrorPrintf("%s(%d) : ERROR Double free of MIDI buffer %p.\n", kFile, 0x5B, static_cast<void*>(buffer));
    } else {
        g_midiBufferUsedMask &= ~(1u << index);
        ++g_midiBufferFrees;
        result = 0;
    }
    user->buffer_78 = nullptr;
    user->flags_11 &= ~1u;
    return result;
}

// @func 0x00706158 FExpScaled
short FExpScaled(float* x, float y, short exponentOffset) {
    const float v = *x;
    if (v < -229.0f) {
        *x = 0.0f;
        return 0;
    }
    if (y == 0.0f) {
        *x = y;
        return 0;
    }
    if (v > 229.0f) {
        *x = INFINITY;
        return 1;
    }
    // Split e^v = 2^n * e^r with |r| <= ln2/2 so the scale step can apply the exponent.
    const long n = std::lround(v * 1.44269504f);
    const float r = v - static_cast<float>(n) * 0.693147181f;
    *x = std::exp(r) * y;
    return crt::FloatScale(x, n + exponentOffset);
}

// @func 0x00705578 ATan2f
float ATan2f(float y, float x) { return std::atan2(y, x); }

// @func 0x007062C8 FLog
float FLog(float x, int32_t base) {
    if (std::isnan(x)) return x;
    if (x < 0.0f) {
        MathRaise(small2::kFpInvalid);
        return std::numeric_limits<float>::quiet_NaN();
    }
    if (x == 0.0f) {
        MathRaise(small2::kFpDivByZero);
        return -std::numeric_limits<float>::infinity();
    }
    if (base < 0) return std::log2(x);
    if (base > 0) return std::log10(x);
    return std::log(x);
}

// @func 0x006D7508 DopplerPitchShift
int32_t DopplerPitchShift(float velocity) {
    constexpr float kSpeedOfSound = 340.2f;
    if (velocity >= kSpeedOfSound) velocity = 339.2f;
    return static_cast<int32_t>(FLog(kSpeedOfSound / (kSpeedOfSound - velocity), -1) * 1536.0f);
}

// @func 0x0070669C PowF
float PowF(float x, float y) { return Exp2f(small3::FastLog2(x) * y); }

// @func 0x007060A8 MathRaise
void MathRaise(uint32_t mask) {
    const bool rangeError = (mask & (small2::kFpOverflow | small2::kFpUnderflow)) != 0;
    if (rangeError) mask |= small2::kFpInexact;
    SetFpExceptionFlags(mask);
    if (mask & (small2::kFpInvalid | small2::kFpDivByZero)) errno = EDOM;
    else if (rangeError) errno = ERANGE;
}

// @func 0x007043AC NoteLengthState::Parse
void NoteLengthState::Parse(const char* token, uint8_t length) {
    const char kind = token[1];
    if (kind == '-') {
        if (token[2] == '1') ticks_58 = measures_5C = 0;
        return;
    }
    if (kind == '0') {
        if (length == 2) {
            measures_5C = 0;
            ticks_58 = 1;
        }
        return;
    }
    uint32_t n = 0;
    for (uint32_t i = 2; i < length && token[i] >= '0' && token[i] <= '9'; ++i) n = n * 10 + (token[i] - '0');
    measures_5C = 0;
    switch (kind) {
    case 'T': case 't': ticks_58 = (ticksPerQuarter_64 >> 4) * n; break;
    case 'S': case 's': ticks_58 = (ticksPerQuarter_64 >> 2) * n; break;
    case 'E': case 'e': ticks_58 = (ticksPerQuarter_64 >> 1) * n; break;
    case 'Q': case 'q': ticks_58 = ticksPerQuarter_64 * n; break;
    case 'M': case 'm': ticks_58 = 0; measures_5C = n; break;
    default: ticks_58 = 1; break;
    }
}

PrintFn g_sndPrint = nullptr;
uint32_t g_brbMuted = 0;

// @func 0x006F5AE8 SndBrbReport
void SndBrbReport(const char* message, int32_t severity) {
    if (g_brbMuted || !g_sndPrint) return;
    switch (severity) {
    case 0: g_sndPrint("\n\n*****   BRB !!!FATAL ERROR!!! REPORT   *****\n\n"); break;
    case 1: g_sndPrint("\n\n**********    BRB ERROR REPORT    **********\n\n"); break;
    case 2: g_sndPrint("\n\n**********   BRB WARNING REPORT   **********\n\n"); break;
    case 3: g_sndPrint("BRB: "); break;
    default: g_sndPrint("BRB (CLIENT): "); break;
    }
    g_sndPrint(message);
    g_sndPrint(severity < 3 ? "\n********************************************\n\n" : "\n");
}

// @func 0x007041C0 ApplyRegisterCommand
void ApplyRegisterCommand(RegisterCommandOwner* owner, const char* token, uint8_t length) {
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    uint32_t pos = 2;
    uint32_t index = 0;
    while (pos < length && isDigit(token[pos])) index = index * 10 + (token[pos++] - '0');
    const char op = token[pos++];
    int8_t operand = 0;
    while (pos < length && isDigit(token[pos])) operand = static_cast<int8_t>(operand * 10 + (token[pos++] - '0'));

    const char scope = token[1];
    const bool global = scope == 'G' || scope == 'g';
    const bool local = scope == 'L' || scope == 'l';
    hand::SoundInstance* sound = nullptr;
    int8_t value;
    if (global) {
        if (index >= 64) return;
        value = static_cast<int8_t>(api::GetGlobalRegister(static_cast<int32_t>(index)));
    } else if (local) {
        if (index >= 4) return;
        sound = hand::GetSoundInstance(owner->soundHandle_60);
        if (!sound) return;
        value = sound->registers_164[index];
    } else {
        return;
    }
    if (op == '=') value = operand;
    else if (op == '+') value = static_cast<int8_t>(value + operand);
    else if (op == '-') value = static_cast<int8_t>(value - operand);

    if (global) api::SetGlobalRegister(static_cast<int32_t>(index), value);
    else sound->registers_164[index] = value;
}

// @func 0x00713B98 DecodeBufferBytes
uint32_t DecodeBufferBytes(const DecodeLayout* layout, uint32_t frames, uint32_t samples, bool headroom) {
    const uint32_t channels = layout->channels_230;
    if (headroom) frames = static_cast<uint32_t>(static_cast<float>(frames) * 1.15f);
    const uint32_t rounded = (frames + channels - 1) & ~(channels - 1);
    const uint32_t blocks = samples * rounded / channels;
    const uint32_t header = channels > 1 ? ((channels + 1) * 16) & ~0x1Fu : 0;
    const uint32_t perBlock = (header + 0x11F) & ~0x7Fu;
    return (((perBlock * blocks + 0x3FF) << 1) & ~0x7FFu) + 0x80;
}

// @func 0x00716134 PositionAtOrAfter
bool PositionAtOrAfter(const PositionRef* a, const PositionTable* table, const PositionRef* b) {
    auto record = [table](const PositionRef* r) -> const PositionRecord& {
        const uint32_t index = r->recordIndex_1 == 0xFF ? table->currentIndex_0 : r->recordIndex_1;
        return table->records_820[index];
    };
    const PositionRecord& ra = record(a);
    const PositionRecord& rb = record(b);
    return rb.secondary_4 >= ra.secondary_4 && rb.primary_0 >= ra.primary_0;
}

}  // namespace snd::r13

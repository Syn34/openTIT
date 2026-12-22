#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndValloc.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndApi.h"

#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndThreads.h"

namespace snd::r8 {

void* g_apiHandlers[16] = {};

// @func 0x006D51CC GetApiHandler
void* GetApiHandler(uint32_t index) {
    if (index > 16) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0x6B6);
        return nullptr;
    }
    return index < 16 ? g_apiHandlers[index] : nullptr;
}


// @func 0x006DB720 ResolveParam
int32_t ResolveParam(const hand::SoundInstance* owner, int8_t value) {
    if (value >= 0) return value;
    int32_t reg = -value;
    int32_t result;
    if (reg < 5)
        result = owner->registers_164[reg - 1];
    else if (reg > 5 && reg < 0x46)
        result = api::g_globalRegisters[reg - 6];
    else
        result = static_cast<int32_t>(small2::R250Next() % 128);
    return result < 0 ? 0 : result;
}

uint32_t g_maxInterleaveSize = 0;
const char* g_streamName = "";

// @func 0x00700850 CheckInterleaveSize
int32_t CheckInterleaveSize(const r13::StreamDesc& file) {
    if (file.interleave_5C * file.frameSize_60 <= g_maxInterleaveSize) return 0;
    ErrorPrintf("%s(%d) : ERROR Interleave size %d too big in %s\n", "src/common/snd_stream_threading.cpp", 0x120,
                file.interleave_5C, g_streamName);
    return -0x6D;
}



// @func 0x006ED984 GetGlobalWord
uint32_t GetGlobalWord() { return small2::GetFrameCount(); }
// @func 0x006EFCEC ApiSynthTryLock
bool ApiSynthTryLock() { return SynthTryLock(); }
// @func 0x006EFD10 ApiSynthLock
void ApiSynthLock() { SynthLock(); }
// @func 0x006EFD34 ApiSynthUnlock
void ApiSynthUnlock() { SynthUnlock(); }

SoundBank* g_firstLoadedBank = nullptr;

// @func 0x006E38F8 IsBankLoaded
bool IsBankLoaded(const SoundBank* bank) {
    for (SoundBank* b = g_firstLoadedBank; b; b = static_cast<SoundBank*>(BankLoadedEntry(b)))
        if (b == bank) return true;
    return false;
}

// @func 0x006F22FC SynthPauseVoice
void SynthPauseVoice(valloc::SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthPauseVoice(): %s(%d) : Invalid voice context.\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xDAC);
        return;
    }
    small::FlagOwner{reinterpret_cast<small::AtomicFlags64*>(ctx->primary_6C->control_10)}.RaiseFlag3();
}

// @func 0x006F2358 SynthUnpauseVoice
void SynthUnpauseVoice(valloc::SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthUnpauseVoice(): %s(%d) : Invalid voice context.\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xDC5);
        return;
    }
    small2::AtomicFlags10{reinterpret_cast<std::atomic<uint64_t>*>(ctx->primary_6C->control_10)}.Acknowledge();
}

// @func 0x00700EE8 IsFilePlayerIdle
bool IsFilePlayerIdle(const r13::Stream& root) {
    return root.subStreamSet_6B8.ring_0.IsEmpty() && root.state_1E68 == 11 && root.outstanding_1E64 == 0;
}


bool g_traceGrains = false;

static int32_t TraceGrain(const hand::SoundInstance* s, const char* kind) {
    if (g_traceGrains) ErrorPrintf("%d: handle %x, grain %i: %s\n", GetTick(), s->handle_0, s->grain_236, kind);
    return 0;
}
// @func 0x006DC24C TraceNullGrain
int32_t TraceNullGrain(const hand::SoundInstance* s) { return TraceGrain(s, "NULL"); }
// @func 0x006DC2C4 TraceXrefGrain
int32_t TraceXrefGrain(const hand::SoundInstance* s) { return TraceGrain(s, "XREF ID"); }

WorkerThread g_streamThreadA;
WorkerThread g_streamThreadB;

// @func 0x007010A8 StopStreamThreads
void StopStreamThreads() {
    if (g_streamThreadB.running) g_streamThreadB.Stop();
    if (g_streamThreadA.running) g_streamThreadA.Stop();
}

// @func 0x006D56E8 GetGroupActiveCountChecked
int32_t GetGroupActiveCountChecked(int32_t group) {
    if (group < 0 || group >= 32) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0xACF);
        return 0;
    }
    return GetGroupActiveCount(group);
}

}  // namespace snd::r8

#include "middleware/audio/SndRound8.h"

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

int8_t g_globalRegisters[0x46] = {};

// @func 0x006DB720 ResolveParam
int32_t ResolveParam(const ParamOwner* owner, int8_t value) {
    if (value >= 0) return value;
    int32_t reg = -value;
    int32_t result;
    if (reg < 5)
        result = owner->registers_163[reg];
    else if (reg > 5 && reg < 0x46)
        result = g_globalRegisters[reg];
    else
        result = static_cast<int32_t>(small2::R250Next() % 128);
    return result < 0 ? 0 : result;
}

uint32_t g_maxInterleaveSize = 0;
const char* g_streamName = "";

// @func 0x00700850 CheckInterleaveSize
int32_t CheckInterleaveSize(const StreamLayout* layout) {
    if (layout->blockSize_5C * layout->blockCount_60 <= g_maxInterleaveSize) return 0;
    ErrorPrintf("%s(%d) : ERROR Interleave size %d too big in %s\n", "src/common/snd_stream_threading.cpp", 0x120,
                layout->blockSize_5C, g_streamName);
    return -0x6D;
}

bool g_voiceStateDirty = false;

// @func 0x0071309C VoiceRecord::Init
int VoiceRecord::Init(uint32_t owner, uint32_t a, uint32_t b) {
    state.Init(owner, a, b);
    owner_1290 = owner;
    g_voiceStateDirty = true;
    return 0;
}


// @func 0x006ED984 GetGlobalWord
uint32_t GetGlobalWord() { return small2::GetGlobal11D8D54(); }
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
void SynthPauseVoice(VoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthPauseVoice(): %s(%d) : Invalid voice context.\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xDAC);
        return;
    }
    ctx->voice_6C.flags->RaiseFlag3();
}

// @func 0x006F2358 SynthUnpauseVoice
void SynthUnpauseVoice(VoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthUnpauseVoice(): %s(%d) : Invalid voice context.\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xDC5);
        return;
    }
    ctx->voice_6C.ack->Acknowledge();
}

// @func 0x00700EE8 StreamReader::IsIdle
bool StreamReader::IsIdle() const { return requests.IsEmpty() && state_17B0 == 11 && pending_17AC == 0; }


bool g_traceGrains = false;

static int32_t TraceGrain(const GrainState* s, const char* kind) {
    if (g_traceGrains) ErrorPrintf("%d: handle %x, grain %i: %s\n", GetTick(), s->handle_0, s->grain_236, kind);
    return 0;
}
// @func 0x006DC24C TraceNullGrain
int32_t TraceNullGrain(const GrainState* s) { return TraceGrain(s, "NULL"); }
// @func 0x006DC2C4 TraceXrefGrain
int32_t TraceXrefGrain(const GrainState* s) { return TraceGrain(s, "XREF ID"); }

WorkerThread g_streamThreadA;
WorkerThread g_streamThreadB;

// @func 0x007010A8 StopStreamThreads
void StopStreamThreads() {
    if (g_streamThreadB.running) g_streamThreadB.Stop();
    if (g_streamThreadA.running) g_streamThreadA.Stop();
}

// @func 0x006D56E8 GetVoiceOwnerChecked
void* GetVoiceOwnerChecked(int32_t voice) {
    if (voice < 0 || voice >= 32) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0xACF);
        return nullptr;
    }
    return GetVoiceOwner(voice);
}

}  // namespace snd::r8

// See SndRound16.h.
#include "middleware/audio/SndRound16.h"

#include <cmath>

#include "middleware/audio/SndSmall.h"
#include "middleware/audio/SndSmall2.h"

namespace snd::r16 {

namespace {
constexpr uint64_t kBusyField = 0xFC000000u;

uint8_t* ParamData(mod::ModuleHost* host) {
    const mod::ModuleLayout* layout = host->voice_18->layout_18;
    return reinterpret_cast<uint8_t*>(host->params_10) + 0x18 + (layout->instance_244 | 1) * 8;
}
}  // namespace

// @func 0x00710B80 ReserveAllModuleParams
int32_t ReserveAllModuleParams(mod::ModuleHost* host, void** out) {
    std::atomic<uint64_t>& header = *host->params_10;
    uint64_t cur = header.load();
    for (;;) {
        if (cur & kBusyField) {
            cur = header.load();
            continue;
        }
        if (header.compare_exchange_weak(cur, cur | 0x80000000u)) break;
    }
    *out = ParamData(host);
    return 0;
}

// @func 0x00710C5C CommitModuleParams
int32_t CommitModuleParams(mod::ModuleHost* host, bool keepRunning, uint32_t unchangedMask) {
    struct BlockWords {  // the params block header after the atomic word
        std::atomic<uint64_t> flags;
        uint32_t field_8, field_C, generation_10;
    };
    auto* block = reinterpret_cast<BlockWords*>(host->params_10);
    const bool keepFlag20 = (reinterpret_cast<const uint32_t*>(host->voice_18)[0x74 / 4] & 2) != 0;
    const uint64_t set = (uint64_t(~unchangedMask) << 32) | (keepRunning ? 2u : 1u);
    if (!keepRunning) {
        block->field_C = 0;
        ++block->generation_10;
    }
    uint64_t cur = block->flags.load();
    uint64_t next;
    do {
        next = cur & ~uint64_t(0xC);
        if (!keepFlag20) next &= ~uint64_t(0x20);
        next = (next | set) & ~kBusyField;
    } while (!block->flags.compare_exchange_weak(cur, next));
    return 0;
}

// @func 0x007100F8 ConsumeModuleState
uint64_t ConsumeModuleState(std::atomic<uint64_t>* word, bool keepArmed, bool keepActive) {
    constexpr uint64_t kKeep = 0xFFFFFFFF00000040ull;
    uint64_t cur = word->load();
    for (;;) {
        uint64_t result = cur;
        uint64_t next = cur & kBusyField;
        if (cur & 0x20) {
            next |= cur & kKeep;
            if (cur & 1) {
                next |= 1;
                if (!keepActive) result &= ~uint64_t(1);
            } else if (!keepArmed) {
                next |= 0x20;
            }
        }
        if (word->compare_exchange_weak(cur, next)) return result;
    }
}

// @func 0x00710D44 InitModuleHost
int32_t InitModuleHost(HostRecord* host, HostVoice* voice, ParamBlockHeader* params, StateBlockHeader* states,
                       uint32_t value, uint32_t owner2, uint32_t ownerFlag, uint32_t user) {
    host->voice_18 = voice;
    host->params_10 = params;
    host->states_14 = states;
    host->field_1C = 0;
    HostLayoutExtra* layout = voice->layout_18;
    if (ownerFlag) {
        params->owner_8 = owner2;
        states->ownerFlag_1C = ownerFlag;
    }
    states->self_8 = states;
    states->user_4 = user;
    states->field_C = 0;
    params->magic_C = 0x49742400;
    if (layout->slotInfo_220 >> 24) {
        auto* prefix = reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(params) + 0x18 +
                                                   layout->instanceIndex_248 * 8);
        prefix[0] = value;
        prefix[1] = layout->instanceValue_24C;
    }
    return 0;
}

// @func 0x0070EBE0 ComputeVoicePoolSize
uint32_t ComputeVoicePoolSize(const mod::ModuleLayout* layout, uint32_t count, uint32_t slots,
                              uint32_t wordsPerSlot, uint32_t, uint32_t extraPerVoice) {
    auto align = [](uint32_t v) { return (v + 0x7F) & ~0x7Fu; };
    const uint32_t prefix = (layout->instance_244 | 1) * 8;
    const uint32_t paramsBytes = (layout->paramOffsets_28[31] + prefix + 0x97) & ~0x7Fu;
    const uint32_t statesBytes = (layout->stateOffsets_A8[31] + prefix + 0xA7) & ~0x7Fu;
    const uint32_t perVoice = paramsBytes + statesBytes + extraPerVoice + slots * 4 * wordsPerSlot;
    const uint32_t total = align(small::BitmapAllocSize(count) + 0xA8) + align(count) + perVoice * count + count * 48;
    return align(total);
}

// @func 0x0070EFEC TickSource::Advance
void TickSource::Advance(uint32_t target) {
    if (consume_3C) {
        uint32_t done = carry_60;
        while (done < target) done += consume_3C(target - done, user_50);
        carry_60 = done - target;
    }
    if (notify_40) notify_40(0);
}

namespace {
using SeekFn = int64_t (*)(int32_t fd, int64_t offset, int32_t whence, void* ctx);
SeekFn SeekOf(const file::FileInterface* fi) { return reinterpret_cast<SeekFn>(fi->seek_8); }
}  // namespace

// @func 0x006FD738 StreamReader::Init
int32_t StreamReader::Init(const file::FileInterface* fi, int32_t fd, uint32_t a, uint32_t b, void* ctx) {
    *this = StreamReader{};
    fi_8 = fi;
    fd_C = fd;
    field_10 = a;
    field_14 = b;
    position_0 = SeekOf(fi)(fd, 0, 1, ctx);
    return position_0 < 0 ? -1 : 0;
}

// @func 0x006FDA08 StreamReader::Seek
int32_t StreamReader::Seek(int64_t offset, int32_t whence, void* ctx) {
    int64_t target;
    if (whence == 1) target = offset + position_0 + offset_1C;
    else if (whence == 0) target = offset;
    else return -1;
    const int64_t inBuffer = target - position_0;
    if (inBuffer >= 0 && inBuffer < buffered_18) {
        offset_1C = static_cast<int32_t>(inBuffer);
        return 0;
    }
    buffered_18 = 0;
    offset_1C = 0;
    position_0 = target;
    SeekOf(fi_8)(fd_C, target, 0, ctx);
    return 0;
}

// @func 0x00716DF8 StartAsyncRead
int32_t StartAsyncRead(AioOwner* owner, AioRequest* req, void* buffer, uint64_t offset, uint64_t size) {
    req->fd_0 = owner->fd_0;
    req->offset_8 = offset;
    req->buffer_10 = buffer;
    req->size_18 = size;
    req->owner_20 = owner;
    req->error_28 = 0;
    req->bytesRead_30 = 0;
    req->done_34 = 0;
    owner->pending_4.fetch_add(1);
    // Port: the read runs synchronously, then completes like the async callback.
    uint32_t got = 0;
    const bool ok = file::Seek(req->fd_0, static_cast<int64_t>(offset), 0) >= 0 &&
                    file::Read(req->fd_0, buffer, size, &got) >= 0;
    owner->pending_4.fetch_sub(1);
    req->error_28 = ok ? 0 : -1;
    req->bytesRead_30 = got;
    req->done_34 = 1;
    return ok ? 0 : -1;
}

StreamChannelBuffers* g_streamChannels = nullptr;
int32_t g_streamChannelCount = 0;

// @func 0x006FE9BC RelocateStreamBuffers
void RelocateStreamBuffers(const uint8_t* start, uint32_t size, std::ptrdiff_t delta) {
    const uint8_t* end = start + size;
    auto inside = [&](const uint8_t* p) { return p >= start && p < end; };
    for (int32_t i = 0; i < g_streamChannelCount; ++i) {
        StreamChannelBuffers& ch = g_streamChannels[i];
        if (!ch.status_6A8 || !(ch.status_6A8[0] & 0x80000000u)) continue;
        if (inside(ch.writePtr_1EE0)) ch.writePtr_1EE0 += delta;
        if (inside(ch.field_1EE4)) ch.field_1EE4 += delta * 64;
        if (inside(ch.readPtr_1EDC)) ch.readPtr_1EDC += delta;
    }
}

OutputRouting g_outputRouting{};

// @func 0x0070CF30 GetChannelGain
float GetChannelGain(uint32_t channel, uint32_t routing) {
    constexpr uint32_t kDefaultRouting = 13;
    switch (routing) {
    case 13:
    case 6:
        break;
    case 8:
    case 1:
        if (channel != 1 && channel != 6) routing = kDefaultRouting;
        break;
    case 11:
    case 4:
        if (channel == 3 || channel == 4) routing = kDefaultRouting;
        break;
    default:
        routing = kDefaultRouting;
        break;
    }
    if (routing == 0xFF) routing = g_outputRouting.currentRouting_0;
    const RoutingEntry& e = g_outputRouting.routings_820[routing];
    if (e.kind_C >= 14 || e.layout_4 < 2) return 0.0f;  // NOTE: the original reads address 0 here
    return g_outputRouting.gainTables_4[(e.layout_4 - 2) * 40 + channel];
}

bool g_sampleRegistryReady = false;

// @func 0x007130EC ShutdownSampleRegistry
void ShutdownSampleRegistry(SampleRegistry* reg) {
    if (g_sampleRegistryReady) {
        for (RegistryAllocation& a : reg->allocations_990) {
            if (!a.owned_10) continue;
            reg->allocator_1290->Free(a.ptr_0, 0x0FFF0107, 0, 0);
            a.ptr_0 = nullptr;
            a.owned_10 = 0;
            a.size_8 = 0;
        }
        g_sampleRegistryReady = false;
    }
    reinterpret_cast<small2::StateBlock40C*>(reg->keys_0)->Clear();
}

// @func 0x00713A9C LookupSample
int32_t LookupSample(SampleRegistry* reg, const uint32_t* key, uint32_t* attrA, uint32_t* attrB, uint32_t* attrC) {
    if (!g_sampleRegistryReady) return -8;
    const uint32_t k = *key;
    const int slot = reinterpret_cast<const small2::SlotPairTable*>(reg->keys_0)->Find(&k);
    if (slot == -1) return -1;
    *attrB = reg->attrB_E90[slot];
    *attrA = reg->attrA_C90[slot];
    *attrC = reg->attrC_1090[slot];
    return 0;
}

namespace {
// Instance prefix pair of a pool voice (same read as small2::PairLookup::Fetch).
struct InstanceLink {
    uint32_t id, value;
};
InstanceLink* Links(const PoolVoice& v) { return reinterpret_cast<InstanceLink*>(v.params_10 + 0x18); }
}  // namespace

// @func 0x0070F100 UnlinkPoolVoices
void UnlinkPoolVoices(VoicePool* pool, const VoicePool* other) {
    const uint32_t links = pool->layout_18->instance_244;
    for (uint32_t o = 0; o < other->count_98; ++o) {
        const PoolVoice& source = other->voices_90[o];
        const InstanceLink mine = Links(source)[source.voice_18->layout_18->links_248[0].index];
        for (uint32_t v = 0; v < pool->count_98; ++v) {
            InstanceLink* l = Links(pool->voices_90[v]);
            for (uint32_t i = 0; i < links; ++i)
                if (l[i].id == mine.id) l[i] = InstanceLink{0, 0};
        }
    }
}

// @func 0x00705498 ACos
float ACos(float x) { return std::acos(x); }  // domain errors raise FE_INVALID like the original

}  // namespace snd::r16

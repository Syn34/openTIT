// See SndRound16.h.
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndSession.h"
#include "middleware/audio/SndMixer.h"
#include "middleware/audio/SndNativePlugins.h"
#include "middleware/audio/SndAdsr.h"
#include "middleware/audio/SndRound26.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndSmall.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/WwsJob.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndValloc.h"
#include "middleware/audio/SndSpeakers.h"
#include "middleware/audio/SndVoices.h"
#include "middleware/audio/SndCapture.h"
#include <chrono>
#include <thread>
#include "platform/Platform.h"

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

static_assert(offsetof(PoolVoice, links_20) == offsetof(mod::ModuleHost, links_20) &&
                  sizeof(PoolVoice) >= sizeof(mod::ModuleHost),
              "a pool voice is used as a module host");

// @func 0x00710D44 InitModuleHost
int32_t InitModuleHost(PoolVoice* host, mod::ModuleVoice* voice, uint8_t* params, uint8_t* states,
                       uint32_t linkId, void* inputBus, void* extra, uint32_t extraBytes, uint32_t index) {
    host->voice_18 = voice;
    host->params_10 = params;
    host->faults_14 = reinterpret_cast<VoiceFaultStatus*>(states);
    host->field_1C = 0;
    const mod::ModuleLayout* layout = voice->layout_18;
    host->inputBus = static_cast<float*>(inputBus);
    host->extra = extra;
    host->extraBytes = extra ? extraBytes : 0;
    auto* stateHeader = reinterpret_cast<StateBlockHeader*>(states);
    stateHeader->self_8 = stateHeader;
    stateHeader->user_4 = index;
    stateHeader->field_C = 0;
    reinterpret_cast<ParamBlockHeader*>(params)->magic_C = 0x49742400;
    if (layout->sid_220 >> 24) {
        auto* pair = reinterpret_cast<uint32_t*>(params + 0x18 + layout->links_248[0].index * 8);
        pair[0] = linkId;
        pair[1] = layout->links_248[0].value;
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
    const uint32_t total = align(small::BitmapAllocSize(count) + 0xA8) + align(count) + perVoice * count +
                           count * uint32_t(sizeof(PoolVoice));  // 48 bytes each on the PS3
    return align(total);
}

// @func 0x0070ECC8 BrbSource::Init
int32_t BrbSource::Init(void* memory, const mod::ModuleLayout* layout, uint32_t count, uint32_t slots,
                        uint32_t wordsPerSlot, uint32_t timeout, uint32_t tag, const char* name,
                        uint32_t extraBytes) {
    auto align = [](uint32_t v) { return (v + 0x7F) & ~0x7Fu; };
    const uint32_t prefix = (layout->instance_244 | 1) * 8;
    const uint32_t paramsBytes = (layout->paramOffsets_28[31] + prefix + 0x97) & ~0x7Fu;
    const uint32_t statesBytes = (layout->stateOffsets_A8[31] + prefix + 0xA7) & ~0x7Fu;
    const uint32_t slotBytes = wordsPerSlot * slots * 4;
    if (count > 32 * 8) count = 32 * 8;  // NOTE: the port's voice bitmap is inline (256 voices)

    uint8_t* cursor = static_cast<uint8_t*>(memory) + align(small::BitmapAllocSize(count) + 0xA8);
    uint8_t* voiceBytes = cursor;
    uint8_t* params = cursor + align(count);
    uint8_t* states = params + paramsBytes * count;
    cursor = states + statesBytes * count;
    uint8_t* words = nullptr;
    if (slotBytes != 0 && count != 0) {
        words = cursor;
        cursor += slotBytes * count;
    }
    uint8_t* extra = nullptr;
    if (extraBytes != 0 && count != 0) {
        extra = cursor;
        cursor += extraBytes * count;
    }
    auto* voices = reinterpret_cast<PoolVoice*>(cursor);

    layout_18 = layout;
    moduleVoice.channel_10 = layout->sid_220;
    moduleVoice.layout_18 = const_cast<mod::ModuleLayout*>(layout);
    std::snprintf(moduleVoice.name_1C, sizeof(moduleVoice.name_1C), "%s", name);
    for (uint32_t i = 0; i < count; ++i) {
        new (&voices[i]) PoolVoice();
        static std::atomic<uint32_t> s_nextLinkId{1};
        if (InitModuleHost(&voices[i], &moduleVoice, params + i * paramsBytes, states + i * statesBytes, s_nextLinkId++,
                           words ? words + i * slotBytes : nullptr, extra ? extra + i * extraBytes : nullptr,
                           extraBytes, i) < 0)
            return -1;
    }

    voiceBytes_94 = voiceBytes;
    keyHi_10 = layout->sid_220;
    keyLo_14 = small3::HashNameFnv1(name, 0x811C9DC5u);
    voices_90 = voices;
    field_64 = 0;
    consume_3C = nullptr;
    notify_40 = nullptr;
    user_50 = nullptr;
    onRemoved_44 = nullptr;
    onRemovedArg_48 = nullptr;
    timeout_4C.start_4C = -1;
    field_54 = 0;
    timeout_4C.limit_58 = timeout;
    carry_60 = 0;
    field_68 = 0;
    field_70 = 0;
    tag_74 = tag;
    field_78 = 0;
    extraBytes_7C = extraBytes;
    field_84 = 0;
    std::snprintf(name_1C, sizeof(name_1C), "%s", name);
    field_88 = ~0ull >> 32;
    count_98 = count;
    words_9C = (count + 31) / 32;
    field_A0 = 0;
    std::memset(inUse_A4, 0, sizeof(inUse_A4));
    return 0;
}

// @func 0x0070EFEC BrbSource::Advance
void BrbSource::Advance(uint32_t target) {
    if (consume_3C) {
        uint32_t done = carry_60;
        while (done < target) done += consume_3C(target - done, user_50);
        carry_60 = done - target;
    }
    if (notify_40) notify_40(0);
}

// @func 0x0070E394 BrbChannel::AdvanceSources
void BrbChannel::AdvanceSources(uint32_t target) {
    uint32_t cur = lock_20.load();
    for (;;) {
        if (cur & 2) {
            cur = lock_20.load();
            continue;
        }
        if (lock_20.compare_exchange_weak(cur, cur | 2)) break;
    }
    for (small3::ListNode* n = list_0.head; n; n = n->next) reinterpret_cast<BrbSource*>(n)->Advance(target);
    lock_20.fetch_and(~3u);
}

// @func 0x006FD738 StreamReader::Init
int32_t StreamReader::Init(const file::FileInterface* fi, int32_t fd, uint8_t* buffer, uint32_t bufferSize, int32_t ctx) {
    *this = StreamReader{};
    fi_8 = fi;
    fd_C = fd;
    buffer_10 = buffer;
    bufferSize_14 = bufferSize;
    position_0 = fi->seek_8(fd, 0, 1, ctx);
    return position_0 < 0 ? -1 : 0;
}

// @func 0x006FDA08 StreamReader::Seek
int32_t StreamReader::Seek(int64_t offset, int32_t whence, int32_t ctx) {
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
    fi_8->seek_8(fd_C, target, 0, ctx);
    return 0;
}

// @func 0x006FD7C8 StreamReader::Read
int32_t StreamReader::Read(void* dst, uint32_t bytes, uint32_t* outRead, int32_t deadlineMs, int8_t priority, int32_t ctx) {
    const auto read = fi_8->read_C;
    auto* out = static_cast<uint8_t*>(dst);
    uint32_t done = 0;
    while (done < bytes) {
        if (const uint32_t avail = static_cast<uint32_t>(buffered_18 - offset_1C)) {
            const uint32_t n = std::min(avail, bytes - done);
            std::memcpy(out, buffer_10 + offset_1C, n);
            done += n;
            out += n;
            offset_1C += static_cast<int32_t>(n);
        }
        const uint32_t remaining = bytes - done;
        if (remaining == 0) break;
        position_0 += offset_1C;
        uint32_t got = 0;
        if (remaining > bufferSize_14 / 2) {
            // Large request: read straight into the destination.
            if (const int32_t rc = read(fd_C, out, remaining, &got, deadlineMs, priority, ctx)) return rc;
            buffered_18 = 0;
            offset_1C = 0;
            done += got;
            out += got;
            position_0 += got;
        } else {
            if (const int32_t rc = read(fd_C, buffer_10, bufferSize_14, &got, deadlineMs, priority, ctx)) return rc;
            offset_1C = 0;
            buffered_18 = static_cast<int32_t>(got);
        }
        if (got < remaining && remaining > bufferSize_14 / 2) break;  // end of file
        if (remaining > got && remaining <= bufferSize_14 / 2) break;
    }
    *outRead = done;
    return 0;
}

// @func 0x00716DF8 StartAsyncWrite
int32_t StartAsyncWrite(AioOwner* owner, AioRequest* req, const void* buffer, uint64_t size, uint64_t offset) {
    req->fd_0 = owner->fd_0;
    req->offset_8 = offset;
    req->buffer_10 = const_cast<void*>(buffer);
    req->size_18 = size;
    req->owner_20 = owner;
    req->error_28 = 0;
    req->bytesDone_30 = 0;
    req->done_34 = 0;
    owner->pending_4.fetch_add(1);
    // Port: the write runs synchronously, then completes like the async callback.
    uint32_t written = 0;
    const bool ok = file::Seek(req->fd_0, static_cast<int64_t>(offset), 0) >= 0 &&
                    file::Write(req->fd_0, buffer, size, &written) >= 0;
    owner->pending_4.fetch_sub(1);
    req->error_28 = ok ? 0 : -1;
    req->bytesDone_30 = written;
    req->done_34 = 1;
    return ok ? 0 : -1;
}

// @func 0x006FE9BC RelocateStreamBuffers
void RelocateStreamBuffers(const uint8_t* start, uint32_t size, std::ptrdiff_t delta) {
    const uint8_t* end = start + size;
    auto inside = [&](const uint8_t* p) { return p >= start && p < end; };
    for (int32_t i = 0; i < ms::g_streamChannelCount; ++i) {
        r13::Stream& ch = ms::g_streamChannels[i];
        // Only streams whose sound instance is live (bit 31 of its handle) are playing.
        if (!ch.handlers_6A8 || !(ch.handlers_6A8->instance_0.handle_0 & 0x80000000u)) continue;
        // The grain, its effect block and the owner's bank all live in the moved bank.
        if (inside(reinterpret_cast<const uint8_t*>(ch.effects_1EE0)))
            ch.effects_1EE0 = reinterpret_cast<const r16::VoiceEffectRecord*>(
                reinterpret_cast<const uint8_t*>(ch.effects_1EE0) + delta);
        if (inside(static_cast<const uint8_t*>(ch.bank_1EE4)))
            ch.bank_1EE4 = static_cast<uint8_t*>(ch.bank_1EE4) + delta * 64;  // NOTE: as the original (scaled shift)
        if (inside(ch.grain_1EDC)) ch.grain_1EDC += delta;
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

// @func 0x0071309C SampleRegistry::Init
int32_t SampleRegistry::Init(Allocator* allocator, const brb::ProcConfig* proc, uint32_t field408) {
    classes_0.Init(proc, field408);
    allocator_1290 = allocator;
    g_sampleRegistryReady = true;
    return 0;
}

// @func 0x007130EC ShutdownSampleRegistry
void ShutdownSampleRegistry(SampleRegistry* reg) {
    if (g_sampleRegistryReady) {
        for (RegistryAllocation& a : reg->allocations_990) {
            if (!a.owned_10) continue;
            reg->allocator_1290->Free(a.ptr_0, 0x0FFF0107, 0, 0);
            a.ptr_0 = nullptr;
            a.owned_10 = 0;
            a.guid_8 = 0;
        }
        g_sampleRegistryReady = false;
    }
    reg->classes_0.Clear();
    for (PluginPackSlot& pack : reg->packs_40C) pack = PluginPackSlot{};
}

namespace {
PluginPackSlot* FindPack(PluginPackSlot (&packs)[32], uint64_t guid) {
    for (PluginPackSlot& pack : packs)
        if (pack.image_0 && wws::ModuleGuid(pack.image_0) == guid) return &pack;
    return nullptr;
}

void ReleasePack(PluginPackSlot (&packs)[32], const uint32_t* image) {
    if (!image) return;
    PluginPackSlot* pack = FindPack(packs, wws::ModuleGuid(image));
    if (pack && --pack->refs_8 == 0) pack->image_0 = nullptr;
}

// Plugin classes are found after an 8-byte "BRBPLUG\0" tag on an 8-byte boundary.
bool PluginTagAt(const uint32_t* image, uint32_t word) {
    return std::memcmp(reinterpret_cast<const uint8_t*>(image) + word * 8, "BRBPLUG", 8) == 0;
}
}  // namespace

// @func 0x00713714 UnregisterPluginPack
int32_t UnregisterPluginPack(SampleRegistry* reg, const uint32_t* image) {
    if (!g_sampleRegistryReady) return -8;
    if (std::memcmp(image, "\x7F" "ELF", 4) == 0) image += 0x80 / sizeof(uint32_t);
    const uint64_t guid = wws::ModuleGuid(image);
    if (!FindPack(reg->packs_40C, guid)) return -7;
    ReleasePack(reg->packs_40C, image);
    if (FindPack(reg->packs_40C, guid)) return 0;  // still referenced

    for (RegistryAllocation& a : reg->allocations_990) {
        if (a.guid_8 != guid) continue;
        if (a.owned_10) reg->allocator_1290->Free(a.ptr_0, 0x0FFF0107, 0, 0);
        a.ptr_0 = nullptr;
        a.owned_10 = 0;
    }
    for (int slot = 0; slot < 128; ++slot) {
        if (reg->packImage_C90[slot] != image) continue;
        reg->classes_0.Release(slot);
        reg->packImage_C90[slot] = nullptr;
        reg->classOffset_1090[slot] = 0;
        reg->packBytes_E90[slot] = 0;
    }
    return 0;
}

// @func 0x00713A9C LookupSample
int32_t LookupSample(SampleRegistry* reg, const uint32_t* key, const uint32_t** packImage, uint32_t* packBytes,
                     uint32_t* classOffset) {
    if (!g_sampleRegistryReady) return -8;
    const int slot = reg->classes_0.Find(*key);
    if (slot == -1) return -1;
    *packBytes = reg->packBytes_E90[slot];
    *packImage = reg->packImage_C90[slot];
    *classOffset = reg->classOffset_1090[slot];
    return 0;
}


SampleRegistry g_pluginRegistry{};

// @func 0x0070B6E4 SessionRegisterPluginPack
int32_t SessionRegisterPluginPack(const uint32_t* image, uint32_t bytes, const char* name) {
    return RegisterPluginPack(&g_pluginRegistry, image, bytes, name);
}

// @func 0x0070C2FC SessionUnregisterPluginPack
int32_t SessionUnregisterPluginPack(const uint32_t* image) { return UnregisterPluginPack(&g_pluginRegistry, image); }

// @func 0x00712E50 RegisterPackModule
bool RegisterPackModule(PluginPackSlot (&packs)[32], const uint32_t* image, const char* name, uint32_t bytes) {
    // Registered as an SPU module only to validate the image.
    wws::SpuModuleRef module{};
    wws::RegisterSpuModule(&module, image, bytes, name);
    bool ok = false;
    if (!wws::IsValidSpuModule(module)) {
        wws::SpuModuleRegistryHook();
        if (name)
            mod::BrbLog(0, "[brbPluginPackMgr::RegisterPluginPack]: \"%s\" is not a valid SPU module", name);
        else
            mod::BrbLog(0, "[brbPluginPackMgr::RegisterPluginPack]: module at 0x%08X is not a valid SPU module",
                        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(image)));
    } else if (PluginPackSlot* existing = FindPack(packs, wws::ModuleGuid(image))) {
        ++existing->refs_8;
        ok = true;
    } else {
        for (PluginPackSlot& pack : packs) {
            if (pack.image_0) continue;
            pack.refs_8 = 1;
            pack.image_0 = image;
            pack.bytes_4 = bytes;
            std::strncpy(pack.name_C, name ? name : "No name", sizeof pack.name_C);
            ok = true;
            break;
        }
        if (!ok) {
            if (name)
                mod::BrbLog(1, "[brbPluginPackMgr::RegisterPluginPack] Unable to register module: %s.  No remaining slots!!",
                            name);
            else
                mod::BrbLog(1,
                            "[brbPluginPackMgr::RegisterPluginPack] Unable to register module at 0x%08X.  No remaining "
                            "slots!!",
                            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(image)));
        }
    }
    wws::UnregisterSpuModule(&module);
    return ok;
}

// @func 0x007131E0 RegisterPluginPack
int32_t RegisterPluginPack(SampleRegistry* reg, const uint32_t* image, uint32_t bytes, const char* name) {
    if (!g_sampleRegistryReady) return -8;
    // Skip the ELF header of a pack given as a whole SPU ELF file.
    if (std::memcmp(image, "\x7F" "ELF", 4) == 0) {
        image += 0x80 / sizeof(uint32_t);
        bytes -= 0x80;
    }
    const bool alreadyRegistered = FindPack(reg->packs_40C, wws::ModuleGuid(image)) != nullptr;
    if (!RegisterPackModule(reg->packs_40C, image, name, bytes)) return -1;
    if (alreadyRegistered) return 0;

    int32_t slots[16] = {};
    int registered = 0;
    int found = 0;
    int32_t result = 0;
    const uint32_t words = bytes / 8;
    for (uint32_t word = 0; word < words; ++word) {
        if (!PluginTagAt(image, word)) continue;
        ++found;
        const auto* cls = reinterpret_cast<const brb::PluginClass*>(reinterpret_cast<const uint8_t*>(image) + word * 8);
        const uint32_t classOffset = static_cast<uint32_t>(word * 8) + 0x4000;
        result = -8;
        if (g_sampleRegistryReady) {
            result = brb::CheckPluginClass(cls);
            if (result >= 0) result = brb::CheckPluginClassProcFootprint(reg->classes_0.proc_4, cls, image, bytes);
        }
        int32_t slot = 0;
        if (result >= 0) result = brb::RegisterPluginClass(&reg->classes_0, cls, &slot);
        if (result < 0) {
            mod::BrbLog(1,
                        "[brbPluginRegistry::RegisterPluginPackFromMem]: Failed to register plugin class '%s' in "
                        "plugin pack '%s'!",
                        cls->name_8, name);
            for (int i = 0; i < registered; ++i)
                reg->classes_0.Release(slots[i]);
            ReleasePack(reg->packs_40C, image);
            return result;
        }
        slots[registered++] = slot;  // NOTE: the original keeps 16 slots without a bound check
        reg->classOffset_1090[slot] = classOffset;
        reg->packImage_C90[slot] = image;
        reg->packBytes_E90[slot] = bytes;
    }
    if (found == 0) {
        mod::BrbLog(1, "brbPluginRegistry: No plugin classes found in '%s'", name);
        ReleasePack(reg->packs_40C, image);
        return -1;
    }
    return 0;
}

namespace {
// Instance prefix pair of a pool voice (same read as small2::PairLookup::Fetch).
struct InstanceLink {
    uint32_t id, value;
};
InstanceLink* Links(const PoolVoice& v) { return reinterpret_cast<InstanceLink*>(v.params_10 + 0x18); }
}  // namespace

// @func 0x0070F2C0 ReportVoiceFaults
void ReportVoiceFaults(VoicePool* pool, PoolVoice* voice) {
    VoiceFaultStatus& st = *voice->faults_14;
    const char* unit = pool->name_1C;
    const char* pluginClass = pool->layout_18->name_8;
    const uint32_t guid = st.module_10 & 0xFFFF;
    auto clear = [&st](uint32_t bit) { st.flags_0.fetch_and(~bit); };
    if (st.flags_0.load() & VoiceFaultStatus::kBadParameter) {
        mod::BrbLog(1, "\tRackUnit:   %s \n\tPluginClass:   %s \n\tReason:   BAD VOICE PARAMETER! \n\tVoice index:   %d \n"
                  "\tModule index:   %d \n\tModule version:   %d \n\tModule GUID:   0x%04x\n\tAtom index:   %d\n",
               unit, pluginClass, st.voiceIndex_4, st.module_10 >> 24, (st.module_10 >> 16) & 0xFF, guid,
               st.value_18);
        clear(VoiceFaultStatus::kBadParameter);
    }
    if (st.flags_0.load() & VoiceFaultStatus::kOutOfScratchpad) {
        mod::BrbLog(0, "\tRackUnit:   %s \n\tPluginClass:   %s \n\tReason:   OUT OF SCRATCHPAD MEMORY! \n\tVoice index:   %d \n"
                  "\tModule GUID:   0x%04x\n\tAlloc size:   %d\n",
               unit, pluginClass, st.voiceIndex_4, guid, st.value_18);
        clear(VoiceFaultStatus::kOutOfScratchpad);
    }
    if (st.flags_0.load() & VoiceFaultStatus::kOutOfWorkarea) {
        mod::BrbLog(0, "\tRackUnit:   %s \n\tPluginClass:   %s \n\tReason:   OUT OF WORKAREA MEMORY! \n\tVoice index:   %d \n"
                  "\tModule GUID:   0x%04x\n\tAlloc size:   %d\n",
               unit, pluginClass, st.voiceIndex_4, guid, st.value_18);
        clear(VoiceFaultStatus::kOutOfWorkarea);
    }
    if (st.flags_0.load() & VoiceFaultStatus::kDeadlineMiss) {
        const double missedMs = static_cast<double>(st.value_18) * 1000.0 /
                                static_cast<double>(plat::GetTimeBaseFrequency());
        mod::BrbLog(1, "\tRackUnit:   %s \n\tPluginClass:   %s \n\tReason:   BRB OUTPUT DRIVER DEADLINE MISS! \n"
                  "\tVoice index:   %d \n\tModule GUID:   0x%04x\n\tMissed by:   %.3f ms\n",
               unit, pluginClass, st.voiceIndex_4, guid, missedMs);
        clear(VoiceFaultStatus::kDeadlineMiss);
    }
}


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

valloc::HwVoice* g_sessionVoices[2] = {};
std::atomic<bool> g_sessionProcessing{false};

// @func 0x0070CD28 StopSession
int32_t StopSession() {
    constexpr uint32_t kSessionRunning = 2, kReportsMuted = 4;
    if (!(r13::g_brbReportFlags & kSessionRunning)) {
        mod::BrbLog(3, "brb_StopSession(): session already stopped");
        return 0;
    }
    valloc::HwVoiceRequestStop(g_sessionVoices[0], true);
    if (g_sessionVoices[1]) valloc::HwVoiceRequestStop(g_sessionVoices[1], true);
    r13::g_brbReportFlags &= ~kSessionRunning;
    uint32_t waitedMs = 0;
    while (g_sessionProcessing && waitedMs < 200) {
        small2::SleepMicroseconds(10000);
        waitedMs += 10;
    }
    if (waitedMs >= 200) mod::BrbLog(2, "brb_StopSession(): session processing time-out!");
    if (!(r13::g_brbReportFlags & kReportsMuted)) {
        mod::BrbLog(3, "----------------------------------------");
        mod::BrbLog(3, "\t\tbrb_StopSession(): OK");
        mod::BrbLog(3, "----------------------------------------\n");
    }
    return 0;
}

// @func 0x00710454 UnlinkInstance
void UnlinkInstance(mod::ModuleHost* host, uint32_t slot) {
    const mod::ModuleLayout* layout = host->voice_18->layout_18;
    const uint32_t pair = layout->links_248[slot].index;
    if (pair >= layout->instance_244) return;
    const uint32_t channel = host->voice_18->channel_10 >> 24;
    small2::ChannelBlock* block = nullptr;
    small2::GetChannelBlock(channel, &block);  // NOTE: the port keeps the channel state in g_brbChannels
    mod::ModuleHost*& linked = host->links_20[slot - 1];
    if (!linked) return;
    // The channel's busy/active word (small2::AtomicState20 is just that word).
    auto* state = reinterpret_cast<small2::AtomicState20*>(&g_brbChannels[channel].lock_20);
    const bool sameChannel = (linked->voice_18->channel_10 >> 24) == channel;
    const bool wasActive = sameChannel ? state->AcquireBusy() : false;
    reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(host->params_10) + 0x18)[pair] = 0;
    linked = nullptr;
    if (sameChannel) state->SetActive(wasActive);
}


namespace {
// Input port formats: top byte = channel layout (< 5), next byte = format record index
// (< 0x16, or 0xFF = current), low half = sample rate (at most 48 kHz).
bool IsValidInputFormat(uint32_t format) {
    const uint32_t layout = format >> 24;
    const uint32_t record = (format >> 16) & 0xFF;
    return layout < 5 && (record < 0x16 || record == 0xFF) && (format & 0xFFFF) <= 48000;
}
r13::PositionRef FormatRef(uint32_t format) {
    return r13::PositionRef{uint8_t(format >> 24), uint8_t(format >> 16)};
}
}  // namespace

// @func 0x007101D4 ConnectPort
int32_t ConnectPort(mod::ModuleHost* host, uint32_t slot, uintptr_t target) {
    mod::ModuleHost* dest = reinterpret_cast<mod::ModuleHost*>(target);
    // NOTE: the session voices are module hosts; the port stores them as HwVoice views.
    if (target == 1) dest = reinterpret_cast<mod::ModuleHost*>(g_sessionVoices[0]);
    else if (target == 2) dest = reinterpret_cast<mod::ModuleHost*>(g_sessionVoices[1]);

    const mod::ModuleLayout* layout = host->voice_18->layout_18;
    const uint32_t sourceStage = host->voice_18->channel_10 >> 24;
    const uint32_t pair = layout->links_248[slot].index;
    const uint32_t destStage = dest->voice_18->channel_10 >> 24;
    if (destStage == 0) {
        mod::BrbLog(1, "brbVoice::ConnectPort(): CANNOT CONNECT TO A SYNTH VOICE!");
        return -11;
    }
    const mod::ModuleLayout* destLayout = dest->voice_18->layout_18;
    const uint32_t inputFormat = destLayout->links_248[0].value;
    const uint32_t outputFormat = layout->links_248[slot].value;
    if (!IsValidInputFormat(inputFormat)) {
        mod::BrbLog(1, "brbVoice::ConnectPort(): DESTINATION PORT IS INVALID!");
        return -11;
    }
    const r13::PositionRef out = FormatRef(outputFormat), in = FormatRef(inputFormat);
    if (!r13::PositionAtOrAfter(&out, reinterpret_cast<const r13::PositionTable*>(&g_outputRouting), &in)) {
        mod::BrbLog(1, "brbVoice::ConnectPort(): CHANNEL CONFIG OF SOURCE VOICE PORT IS INCOMPATIBLE WITH INPUT PORT OF TARGET VOICE!");
        return -11;
    }
    if (destStage < sourceStage) {
        mod::BrbLog(1, "brbVoice::ConnectPort(): OUTPUT MUST BE FROM SAME OR LATER STAGE RACK!");
        return -11;
    }

    small2::ChannelBlock* block = nullptr;
    small2::GetChannelBlock(sourceStage, &block);  // NOTE: the port keeps the channel state in g_brbChannels
    auto* state = reinterpret_cast<small2::AtomicState20*>(&g_brbChannels[sourceStage].lock_20);
    const bool sameStage = destStage == sourceStage;
    const bool wasActive = sameStage ? state->AcquireBusy() : false;
    // Copy the target's own input pair into this output's link pair.
    auto pairs = [](mod::ModuleHost* h) {
        return reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(h->params_10) + 0x18);
    };
    pairs(host)[pair] = pairs(dest)[destLayout->links_248[0].index];
    host->links_20[slot - 1] = dest;
    if (sameStage) state->SetActive(wasActive);
    return 0;
}

// @func 0x0071056C UnlinkAllInstances
void UnlinkAllInstances(mod::ModuleHost* host) {
    for (uint32_t slot = 1; slot < 5; ++slot) UnlinkInstance(host, slot);
}

namespace {
void InvalidSynthParameter(int line) {
    ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", line);
}
}  // namespace

// @func 0x006F3120 SetSamplerPitch
void SetSamplerPitch(SamplerVoice* voice, float rateHz) {
    if (!voice) {
        InvalidSynthParameter(0xFA2);
        return;
    }
    const uint32_t id = 0x01017A7D;  // iSampler::kMID_PITCH
    void* data = nullptr;
    const int32_t rc = mod::ReserveModuleParams(voice->host_6C, &id, &data);
    if (rc != 0) std::printf("voice->LockModuleParams(iSampler::kMID_PITCH, &pparams) failed (returned %i)\n", rc);
    if (!data) return;
    *static_cast<float*>(data) = std::clamp(rateHz / 48000.0f, -16.0f, 16.0f);
    mod::MarkModuleChanged(voice->host_6C, id);
}

namespace {
// 20 log10(gain), kept within -32 .. 0 dB.
float AttenuationDb(float gain) {
    float db = r13::FLog(gain, 1) * 20.0f;
    if (db < -32.0f) return -32.0f;
    return db > 0.0f ? 0.0f : db;
}
}  // namespace

// @func 0x006ED328 BandFilterFromGains
void BandFilterFromGains(float lowGain, float highGain, float* centerHz, float* octaves) {
    const float lowDb = AttenuationDb(lowGain);
    const float highDb = AttenuationDb(highGain);
    // Corner frequencies 3 dB down: the low corner rises from 80 Hz, the high one falls from
    // 2 kHz, at slopes chosen from how strong each attenuation is.
    const float lowSlope = lowDb > -3.0f ? 1.0f : 6.0f;
    const float highSlope = highDb > -3.0f ? (highDb / -3.0f) * 1.45f + 0.7f : 4.0f;
    const float lowCorner = PowF(2.0f, (-3.0f - lowDb) / lowSlope) * 80.0f;
    const float highCorner = PowF(2.0f, (-3.0f - highDb) / -highSlope) * 2000.0f;
    const float width = std::clamp(r13::FLog(highCorner / lowCorner, 0) * 1.442695f, 0.05f, 14.5507f);
    *octaves = width;
    *centerHz = lowCorner * PowF(2.0f, width * 0.5f);
}

// @func 0x006ED588 SetVoiceFilter
void SetVoiceFilter(SamplerVoice* voice, uint32_t index, FilterParams* params) {
    mod::ModuleHost* host = voice->filterHost_70 ? voice->filterHost_70 : voice->host_6C;
    if (index > 4) {
        ErrorPrintf("ERROR: illegal filter index: %i\n", index);
        return;
    }
    if (params->type_0 == 9) {
        float center = 0, width = 0;
        BandFilterFromGains(params->value_4, params->value_8, &center, &width);
        params->type_0 = 4;
        params->value_8 = center;
        params->value_C = width;
    }
    const uint32_t id = host->voice_18->layout_18->paramIds_128[index + 4];
    void* data = nullptr;
    const int32_t rc = mod::ReserveModuleParams(host, &id, &data);
    if (rc != 0) std::printf("voice->LockModuleParams(modID, &pparams) failed (returned %i)\n", rc);
    if (!data) return;
    auto* out = static_cast<FilterParams*>(data);
    *out = *params;
    if (out->value_C == 0.0f) out->value_C = 1.92093e-08f;  // a zero width is not allowed
    mod::MarkModuleChanged(host, id);
}

// @func 0x006F2C3C ApplyVoiceEffects
void ApplyVoiceEffects(SamplerVoice* voice, const VoiceEffectOverrides* overrides, const VoiceEffectRecord* records) {
    if (!voice || !records) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", 0xEC6);
        return;
    }
    constexpr uint32_t kDistortionId = 0x03011E0D;  // iSampler::kMID_DISTORTION
    constexpr uint32_t kDistortionOverride = 0x10;
    for (const VoiceEffectRecord* rec = records; rec->type_0 != 0;
         rec = reinterpret_cast<const VoiceEffectRecord*>(reinterpret_cast<const uint8_t*>(rec) + rec->size_4)) {
        switch (rec->type_0) {
            case 1: {
                const auto* f = static_cast<const VoiceFilterRecord*>(rec);
                if (overrides && (overrides->mask_0 & (1u << f->index_A))) {
                    SetVoiceFilter(voice, f->index_A, const_cast<FilterParams*>(&overrides->filters_4[f->index_A]));
                } else {
                    FilterParams params{f->type_18, f->value_14, f->value_C, f->value_10};
                    SetVoiceFilter(voice, f->index_A, &params);
                }
                break;
            }
            case 2: {
                const auto* d = static_cast<const VoiceDistortionRecord*>(rec);
                int32_t mode = d->mode_8;
                float a = d->a_C, b = d->b_10;
                if (overrides && (overrides->mask_0 & kDistortionOverride)) {
                    mode = overrides->distortionMode_4C;
                    a = overrides->distortionA_44;
                    b = overrides->distortionB_48;
                }
                mod::ModuleHost* host = voice->filterHost_70 ? voice->filterHost_70 : voice->host_6C;
                void* data = nullptr;
                const int32_t rc = mod::ReserveModuleParams(host, &kDistortionId, &data);
                if (rc != 0)
                    std::printf("voice->LockModuleParams(iSampler::kMID_DISTORTION, &pparams) failed (returned %i)\n", rc);
                if (!data) break;
                struct Distortion { int32_t mode; float a, b; };
                *static_cast<Distortion*>(data) = {mode, a, b};
                mod::MarkModuleChanged(host, kDistortionId);
                break;
            }
            case 5: {
                // NOTE: the original only applies sends when overrides are passed.
                if (!overrides) break;
                const auto* sends = static_cast<const VoiceSendRecord*>(rec);
                // NOTE: the synth context doubles as the sampler voice (SynthVoiceContext view).
                auto* ctx = reinterpret_cast<valloc::SynthVoiceContext*>(voice);
                for (int i = 0; i < 3; ++i) {
                    if (sends->dest_14[i] == -1) continue;
                    ctx->sendLevel_8[i] = sends->level_8[i];
                    ctx->sendDest_14[i] = static_cast<uint32_t>(sends->dest_14[i]);
                }
                break;
            }
            default:
                break;
        }
    }
}

// @func 0x006F23C0 SetSamplerEnvelope
void SetSamplerEnvelope(SamplerVoice* voice, const SamplerEnvelope& env) {
    constexpr uint32_t kEnvelopeId = 0x02016F1E;  // iSampler::kMID_ENVELOPE
    // Curve selector -> segment shape. Rising (attack) segments bend the opposite way.
    auto shape = [](int32_t curve, bool rising) {
        if (curve == 1) return rising ? -5.0f : 5.0f;
        if (curve == 2) return rising ? 5.0f : -5.0f;
        return 0.0f;
    };
    void* data = nullptr;
    int32_t rc = mod::ReserveModuleParams(voice->host_6C, &kEnvelopeId, &data);
    if (rc != 0) std::printf("pv->LockModuleParams(iSampler::kMID_ENVELOPE, &pparams) failed (returned %i)\n", rc);
    if (!data) return;
    auto* out = static_cast<adsr::Envelope*>(data);
    out->count_0 = 4;
    out->segments_4[0] = {1.0f, shape(env.attackCurve_4, true), env.attackTime_0, env.decayTime_8 > 0 ? 1 : 2};
    out->segments_4[1] = {env.sustainLevel_10, shape(env.decayCurve_C, false), env.decayTime_8, 2};
    out->segments_4[2] = {env.sustainTarget_14, shape(env.sustainCurve_1C, false), env.sustainTime_18,
                          env.sustainHolds_20 ? 2 : 3};
    out->segments_4[3] = {0.0f, shape(env.releaseCurve_28, false), env.releaseTime_24, 4};
    mod::MarkModuleChanged(voice->host_6C, kEnvelopeId);
}

PanDefaults g_panDefaults{};

// @func 0x006ED050 WriteOutMixerPan
void WriteOutMixerPan(PanVoice* voice, float distance0, float spread0, float angle0, float elevation0) {
    constexpr uint32_t kOutMixerPanId = 0x0D013992;  // iSampler::kMID_OUTMIXER_PAN
    constexpr float kDegToRad = 0.0174533f;
    PanDefaults slots = g_panDefaults;
    slots.angle[0] = angle0;
    slots.elevation[0] = elevation0;
    slots.distance[0] = distance0;
    slots.spread[0] = spread0;
    for (uint32_t i = 0; i < voice->channels_2C; ++i) {
        slots.angle[i + 1] = r26::PanPositionAngle(voice->angleA_30[i]);
        slots.elevation[i + 1] = float(voice->angleB_3C[i]) * kDegToRad;
        slots.distance[i + 1] = voice->distance_48[i];
        slots.spread[i + 1] = voice->spread_54[i];
    }
    mod::ModuleHost* host = voice->hostOverride_70 ? voice->hostOverride_70 : voice->host_6C;
    void* data = nullptr;
    const int32_t rc = mod::ReserveModuleParams(host, &kOutMixerPanId, &data);
    if (rc != 0)
        std::printf("voice->LockModuleParams( iSampler::kMID_OUTMIXER_PAN, &pParams ) failed (returned %i)\n", rc);
    if (!data) return;
    struct Slot {
        float angle, elevation, distance, spread;
    };
    auto* out = static_cast<Slot*>(data);
    for (uint32_t i = 0; i < voice->channels_2C + 1; ++i)
        out[i] = {slots.angle[i], slots.elevation[i], slots.distance[i],
                  voice->mode_68 == 4 ? slots.distance[i] : slots.spread[i]};
    mod::MarkModuleChanged(host, kOutMixerPanId);
}

PanVoice* g_synthContexts = nullptr;
uint32_t g_synthContextCount = 0;

// @func 0x006ED718 SynthTickWithOutputs
int32_t SynthTickWithOutputs(uint32_t ticks) {
    constexpr float kDegToRad = 0.0174533f;
    constexpr uint32_t kSpeakerCode = 0x80000000u, kLfeCode = 0x80000006u;
    for (uint32_t i = 0; i < g_synthContextCount; ++i) g_synthContexts[i].dirty_6A = 0;
    // LR1 instances: byte +0xC of the handle entry requests a pause, byte +0xD a resume.
    for (int slot = 0; slot < 8; ++slot) {
        r13::VoiceHandleEntry& entry = r13::g_voiceHandles[slot];
        mod::ModuleHost* host = g_lr1Hosts[slot];
        if (!g_lr1Units[slot] || !host) continue;
        auto* requests = reinterpret_cast<uint8_t*>(&entry.field_C);
        if (requests[0]) {
            small::FlagOwner{reinterpret_cast<small::AtomicFlags64*>(host->params_10)}.RaiseFlag3();
            requests[0] = 0;
        }
        if (requests[1]) {
            small2::AtomicFlags10{host->params_10}.Acknowledge();
            requests[1] = 0;
        }
    }
    voice::SynthTick(ticks);
    for (uint32_t i = 0; i < g_synthContextCount; ++i) {
        PanVoice& v = g_synthContexts[i];
        const mod::ModuleHost* host = v.host_6C;
        const bool playing = host->states_14->load() & 1;
        if (!playing) {
            float level;
            std::memcpy(&level, reinterpret_cast<const uint8_t*>(host->params_10) + 0xC, sizeof level);
            if (level >= 0.2f) continue;  // NOTE: kept as in the original (quiet released voices are refreshed)
        }
        if (!v.dirty_6A) continue;
        const float elevation = static_cast<float>(v.param_24) * kDegToRad;
        const float angle = r26::PanPositionAngle(v.flags_20);
        float distance = v.distance_0, spread = v.spread_4;
        if (v.flags_20 & kSpeakerCode) {
            distance = v.flags_20 == kLfeCode ? 0.0f : v.distance_0;
            spread = v.flags_20 == kLfeCode ? v.distance_0 : 0.0f;
        }
        WriteOutMixerPan(&v, distance, spread, angle, elevation);
    }
    return static_cast<int32_t>(ticks);
}

int32_t g_speakerMode = 0;

// @func 0x006F40D0 SynthSetSpeakerMode
int32_t SynthSetSpeakerMode(int32_t mode, const uint32_t* customAnglesDeg) {
    constexpr float kDegToRad = 0.0174533f, kTwoPi = 6.28319f;
    constexpr uint32_t kOutMixerSetupId = 0x0C01D43C;  // iSampler::kMID_OUTMIXER_SETUP
    constexpr uint32_t kOutMixerPanId = 0x0D013992;    // iSampler::kMID_OUTMIXER_PAN
    constexpr uint32_t kSurroundRouting = 0x10;
    float angles[8];
    const float* custom = nullptr;
    if (customAnglesDeg) {
        for (int i = 0; i < 8; ++i) {
            float a = kTwoPi - static_cast<float>(customAnglesDeg[i]) * kDegToRad;
            while (a >= kTwoPi) a -= kTwoPi;
            angles[i] = a;
        }
        custom = angles;
    }
    uint32_t code;
    if (mode >= 0 && mode <= 2) code = 1;
    else if (mode == 3) code = 0xB;
    else if (mode == 4) code = 0xD;
    else {
        ErrorPrintf("snd_SynthSetSpeakerMode(): %s(%d) : Invalid speaker mode.\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0x136A);
        return g_speakerMode;
    }
    if (spk::SetSpeakerModeByCode(code, custom) < 0) return g_speakerMode;
    r26::g_currentPanRouting = code;
    valloc::g_voiceRoutingMode = mode == 2;
    if (g_speakerMode == mode) return mode;

    auto applyRouting = [](uint32_t& word) {
        if (valloc::g_voiceRoutingMode) word |= kSurroundRouting;
        else word &= ~kSurroundRouting;
    };
    for (uint32_t i = 0; i < g_synthContextCount; ++i) {
        PanVoice& v = g_synthContexts[i];
        const bool playing = v.host_6C->states_14->load() & 1;
        if (!playing) {
            float level;
            std::memcpy(&level, reinterpret_cast<const uint8_t*>(v.host_6C->params_10) + 0xC, sizeof level);
            if (level >= 0.2f) continue;
        }
        mod::ModuleHost* host = v.hostOverride_70 ? v.hostOverride_70 : v.host_6C;
        void* data = nullptr;
        int32_t rc = mod::ReserveModuleParams(host, &kOutMixerSetupId, &data);
        if (rc != 0)
            std::printf("voice->LockModuleParams( iSampler::kMID_OUTMIXER_SETUP, &pParams ) failed (returned %i)\n", rc);
        if (data) {
            applyRouting(static_cast<uint32_t*>(data)[3]);
            mod::MarkModuleChanged(host, kOutMixerSetupId);
        }
        data = nullptr;
        rc = mod::ReserveModuleParams(host, &kOutMixerPanId, &data);
        if (rc != 0)
            std::printf("voice->LockModuleParams( iSampler::kMID_OUTMIXER_PAN, &pParams ) failed (returned %i)\n", rc);
        if (data) mod::MarkModuleChanged(host, kOutMixerPanId);
    }
    for (int slot = 0; slot < 8; ++slot) {  // the LR1 instances (the original looks each up by handle)
        if (!r13::g_voiceHandles[slot].handle_0 || !g_lr1Hosts[slot]) continue;
        mod::ModuleHost* host = g_lr1Hosts[slot];
        void* data = nullptr;
        ReserveAllModuleParams(host, &data);
        if (!data) continue;
        applyRouting(static_cast<uint32_t*>(data)[0x70 / 4]);
        small2::AtomicFlags10{host->params_10}.MarkChannels(0x180);
    }
    g_speakerMode = mode;
    void* data = nullptr;
    int32_t rc = ReserveAllModuleParams(mod::g_masterHost, &data);
    if (rc != 0) std::printf("s_masterVoicePrimary->LockPluginParams( &pparams ) failed (returned %i)\n", rc);
    if (data) {
        rc = small2::AtomicFlags10{mod::g_masterHost->params_10}.MarkChannels(0x2000);
        if (rc != 0)
            std::printf("s_masterVoicePrimary->UnlockPluginParams( 1L << iMasterStandard::kIndex_outMixer_pan ) failed "
                        "(returned %i)\n", rc);
    }
    return mode;
}

// @func 0x006F2F88 SetVoicePan
void SetVoicePan(PanVoice* voice, uint32_t flags, uint32_t param, const PanSource* source) {
    if (!voice) {
        InvalidSynthParameter(0xF7D);
        return;
    }
    voice->flags_20 = flags;
    voice->param_24 = (flags & 0x80000000u) ? 0 : param;
    for (uint32_t i = 0; i < voice->channels_2C; ++i) {
        const uint32_t a = source->angleA_84[i];
        voice->angleA_30[i] = a % 360;
        const uint32_t b = (a & 0x80000000u) ? a : source->angleB_90[i];
        voice->angleB_3C[i] = b % 360;
    }
    voice->dirty_6A = 1;
}

mod::ModuleHost* g_lr1Hosts[8] = {};
bool g_lr1GlobalFlag = false;

namespace {
// s_FindEffectSlotByHandle (inlined in the original): slot index or -1.
int FindLr1Slot(uint32_t handle) {
    for (int i = 0; i < 8; ++i)
        if (r13::g_voiceHandles[i].handle_0 == handle) return i;
    ErrorPrintf("%s(%d) : s_FindEffectSlotByHandle(): LR1 instance not found!\n",
                "src\\common\\boomrang\\snd_synth_interface.cpp", 0x130);
    return -1;
}
mod::ModuleHost* FindLr1(uint32_t handle) {
    const int slot = FindLr1Slot(handle);
    return slot < 0 ? nullptr : g_lr1Hosts[slot];
}
void MarkChannels(mod::ModuleHost* host, int32_t mask) {
    small2::AtomicFlags10 flags{host->params_10};
    flags.MarkChannels(mask);
}
struct Lr1Params {
    uint8_t pad_0[0xC];
    Lr1Settings settings_C;
    uint8_t pad_40[0x14];
    FilterParams filter_54;
    uint8_t pad_64[0xC];
    uint32_t tapFlags_70;
    struct Tap {
        float azimuth, elevation, level, spread;
    } taps_74[4];
};
}  // namespace

// @func 0x006F38D8 SetLr1Settings
void SetLr1Settings(uint32_t handle, const Lr1Settings* settings) {
    if (!handle || !settings) {
        InvalidSynthParameter(0x118A);
        return;
    }
    const Lr1Settings copy = *settings;
    mod::ModuleHost* host = FindLr1(handle);
    if (!host) return;
    void* data = nullptr;
    ReserveAllModuleParams(host, &data);
    if (!data) return;
    static_cast<Lr1Params*>(data)->settings_C = copy;
    MarkChannels(host, 2);
}

// @func 0x006F3D70 SetLr1Filter
void SetLr1Filter(uint32_t handle, const FilterParams* params) {
    if (!handle || !params || params->type_0 < 0 || params->type_0 > 9) {
        InvalidSynthParameter(0x1236);
        return;
    }
    mod::ModuleHost* host = FindLr1(handle);
    if (!host) return;
    void* data = nullptr;
    ReserveAllModuleParams(host, &data);
    if (!data) return;
    FilterParams& out = static_cast<Lr1Params*>(data)->filter_54;
    if (params->type_0 == 9) {
        float center = 0, width = 0;
        BandFilterFromGains(params->value_4, params->value_8, &center, &width);
        out = {4, 1.0f, center, width};
    } else {
        out = *params;
    }
    MarkChannels(host, 0x40);
}

// @func 0x006F3AE0 SetLr1Tap
void SetLr1Tap(uint32_t handle, float level, uint32_t tap, uint32_t, uint32_t, uint32_t azimuthDeg,
               uint32_t elevationDeg, uint32_t, uint32_t flags, float spread) {
    if (!handle || tap >= 4 || elevationDeg > 360 || azimuthDeg > 360 || level < 0.0f || spread < 0.0f) {
        InvalidSynthParameter(0x11D7);
        return;
    }
    mod::ModuleHost* host = FindLr1(handle);
    if (!host) return;
    void* data = nullptr;
    ReserveAllModuleParams(host, &data);
    if (!data) return;
    auto* p = static_cast<Lr1Params*>(data);
    uint32_t f = p->tapFlags_70 & ~(2u | 4u | 0x10u);
    if (flags & 1) f |= 2;
    if (flags & 2) f |= 4;
    if (g_lr1GlobalFlag) f |= 0x10;
    p->tapFlags_70 = f;
    constexpr float kDegToRad = 0.0174533f, kTwoPi = 6.28319f;
    Lr1Params::Tap& t = p->taps_74[tap];
    t.level = level;
    t.azimuth = kTwoPi - static_cast<float>(azimuthDeg) * kDegToRad;
    t.elevation = static_cast<float>(elevationDeg) * kDegToRad;
    t.spread = spread;
    MarkChannels(host, 0x180);
}

// @func 0x00715F84 AtomicBitmap::Claim
uint32_t AtomicBitmap::Claim() {
    uint32_t remaining = bitCount_0;
    uint32_t word = cursor_8 / 32;
    while (remaining) {
        const bool partialLast = word + 1 == wordCount_4 && (bitCount_0 & 31);
        const uint32_t bits = partialLast ? (bitCount_0 & 31) : 32;
        for (uint32_t b = 0; b < bits; ++b) {
            const uint32_t mask = 1u << b;
            if (!(words_C[word].fetch_or(mask) & mask)) {
                cursor_8 = word * 32 + b;
                return cursor_8;
            }
        }
        word = word + 1 >= wordCount_4 ? 0 : word + 1;
        remaining -= bits;
    }
    return 0xFFFFFFFFu;
}

BrbChannel g_brbChannels[4];

// @func 0x0070DCC0 BrbChannel::InsertSorted
int32_t BrbChannel::InsertSorted(BrbSource* record) {
    const uint32_t count = static_cast<uint32_t>(list_0.count);
    const uint64_t key = (uint64_t(record->keyHi_10) << 32) | record->keyLo_14;
    uint32_t pos = count;
    bool placed = false;
    for (uint32_t i = 0; i < count; ++i) {
        const Entry& e = entries_30[i];
        if (e.keyHi == record->keyHi_10 && e.keyLo == record->keyLo_14) return 0;
        if (!placed && key < ((uint64_t(e.keyHi) << 32) | e.keyLo)) {
            pos = i;
            placed = true;
        }
    }
    std::memmove(&entries_30[pos + 1], &entries_30[pos], (count - pos) * sizeof(Entry));
    entries_30[pos] = Entry{record->keyHi_10, record->keyLo_14, record};
    return 1;
}

// @func 0x006F7A50 ApplyChannelParams
void ApplyChannelParams(hand::SoundInstance* target, const ChannelParamSource* source, int32_t channel,
                        const hand::SoundInstance* parent) {
    const uint32_t flags = source->flags_0;
    if (flags & 0x4) {
        float v = source->volume_4[channel];
        if (parent) v *= parent->baseVolume_11C;
        if (static_cast<int32_t>(v) < 0) v = 0.0f;  // NOTE: truncating test, as in the original
        else if (v > 1.0f) v = 1.0f;
        target->baseVolume_11C = v;
    }
    if (flags & 0x8) {
        uint32_t a = source->azimuth_44[channel];
        target->userData_130 = a;
        if (!(a & 0x80000000u)) {
            if (parent) a += parent->userData_130;
            target->userData_130 = a % 360;
        }
    }
    if (flags & 0x10) {
        uint32_t e = source->elevation_84[channel];
        if (parent) e += parent->elevation_140;
        target->elevation_140 = e % 360;
    }
}

mod::ModuleHost* g_lr1BusHosts[16] = {};

// @func 0x006EF4FC SynthLr1Detach
void SynthLr1Detach(uint32_t handle) {
    if (!handle) {
        InvalidSynthParameter(0x1121);
        return;
    }
    const int slot = FindLr1Slot(handle);
    if (slot < 0) return;
    r13::VoiceHandleEntry& entry = r13::g_voiceHandles[slot];
    if (entry.index_8 < 0) return;
    // Module hosts double as hardware voices (control = params, play = states).
    mod::ModuleHost* bus = g_lr1BusHosts[entry.index_8];
    mod::ModuleHost* lr1 = g_lr1Hosts[slot];
    valloc::HwVoiceRequestStop(reinterpret_cast<valloc::HwVoice*>(bus), false);
    UnlinkInstance(bus, 1);
    valloc::HwVoiceRequestStop(reinterpret_cast<valloc::HwVoice*>(lr1), false);
    UnlinkAllInstances(lr1);
    entry.index_8 = -1;
}

// @func 0x006F3604 SynthLr1Insert
void SynthLr1Insert(uint32_t handle, uint32_t bus) {
    if (!handle || bus >= 8) {
        InvalidSynthParameter(0x10E6);
        return;
    }
    for (const r13::VoiceHandleEntry& e : r13::g_voiceHandles) {
        if (e.index_8 == static_cast<int32_t>(bus)) {
            ErrorPrintf("snd_SynthLR1Insert(): Buss %d is already occupied!", bus);
            return;
        }
    }
    const int slot = FindLr1Slot(handle);
    if (slot < 0) return;
    r13::g_voiceHandles[slot].index_8 = static_cast<int32_t>(bus);
    mod::ModuleHost* busHost = g_lr1BusHosts[bus];
    mod::ModuleHost* lr1 = g_lr1Hosts[slot];
    // bus voice -> LR1 at full send level, LR1 -> master.
    ConnectPort(busHost, 1, reinterpret_cast<uintptr_t>(lr1));
    void* params = nullptr;
    ReserveAllModuleParams(busHost, &params);
    if (params) {
        *static_cast<float*>(params) = 1.0f;
        CommitModuleParams(busHost, false, 0);
    }
    ConnectPort(lr1, 1, reinterpret_cast<uintptr_t>(mod::g_masterHost));
    params = nullptr;
    ReserveAllModuleParams(lr1, &params);
    CommitModuleParams(lr1, false, 0);
}

int32_t g_outputBusCount = 16;  // NOTE: 0x011D886C, set when the synth starts

// @func 0x006F3F40 SynthLr1SetOutput
void SynthLr1SetOutput(uint32_t handle, int32_t output) {
    if (!handle || output < -1 || output + 1 > g_outputBusCount) {
        InvalidSynthParameter(0x12A8);
        return;
    }
    const int slot = FindLr1Slot(handle);
    if (slot < 0) return;
    mod::ModuleHost* lr1 = g_lr1Hosts[slot];
    mod::ModuleHost* target = output == -1 ? mod::g_masterHost : mod::g_busHosts[output];
    // NOTE: the original compares with the host's second link word (+0x24).
    if (lr1->links_20[1] != target) ConnectPort(lr1, 1, reinterpret_cast<uintptr_t>(target));
}

// @func 0x006D72C8 ApiSynthLr1SetOutput
void ApiSynthLr1SetOutput(uint32_t handle, int32_t output) {
    if (output < -1 || !handle) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0x1B4C);
        return;
    }
    SynthLr1SetOutput(handle, output);
}

// @func 0x006ECD58 SetLr1FilterApi
void SetLr1FilterApi(uint32_t handle, const FilterParams* params) { SetLr1Filter(handle, params); }

// @func 0x006ECD10 SynthLr1InsertApi
void SynthLr1InsertApi(uint32_t handle, uint32_t bus) { SynthLr1Insert(handle, bus); }

// @func 0x006ECD34 SynthLr1DetachApi
void SynthLr1DetachApi(uint32_t handle) { SynthLr1Detach(handle); }

BrbSource* g_lr1Units[8] = {};
const uint32_t* g_synthPluginPacks[4] = {};

// @func 0x006EF66C SynthLr1Destroy
void SynthLr1Destroy(uint32_t handle, bool synchronous) {
    if (!handle) {
        InvalidSynthParameter(0x10A9);
        return;
    }
    if (!synchronous && !r13::g_voiceHandleRelease) {
        ErrorPrintf("snd_SynthLR1Destroy(): ERROR: A SndEventCallback must be set in order to use asynchronous "
                    "destroy!\n");
        return;
    }
    // Take it off its bus first (stops both voices and drops their links).
    const int busSlot = FindLr1Slot(handle);
    if (busSlot >= 0 && r13::g_voiceHandles[busSlot].index_8 >= 0) SynthLr1Detach(handle);

    const int slot = FindLr1Slot(handle);
    if (slot < 0) return;
    r13::VoiceHandleEntry& entry = r13::g_voiceHandles[slot];
    BrbSource* unit = g_lr1Units[slot];
    g_lr1Units[slot] = nullptr;
    entry.field_4 = 0;
    entry.field_C = 0;
    entry.index_8 = -1;
    uint32_t releaseHandle = entry.handle_0;
    if (synchronous) {
        entry.handle_0 = 0;
        releaseHandle = 0;
        g_lr1Hosts[slot] = nullptr;
    }
    // Asynchronous destroys release the handle from the removal callback (LR1DestroyedCB).
    auto destroyed = [](void* arg) { r13::ReleaseVoiceHandle(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arg))); };
    const int32_t rc = unit ? RemoveRackUnit(unit, synchronous, synchronous ? nullptr : +destroyed,
                                             reinterpret_cast<void*>(static_cast<uintptr_t>(releaseHandle)))
                            : 0;
    if (rc != 0)
        std::printf("brb_DestroyRackUnit( pru, synchronous, synchronous ? NULL : LR1DestroyedCB, "
                    "g_effectList[slot].pVoice ) failed (returned %i)\n", rc);
    if (synchronous) --r13::g_voiceHandleCount;
}

uint32_t g_synthInitFlags = 0;  // NOTE: 0x011D8868, the synth init's flags word

namespace {
// Default reverb settings of a new LR1 instance (0x00B0025C).
constexpr Lr1Settings kLr1DefaultSettings = {
    0, {1.0f, 0.021f, 0.0f, 0.783f, 0.0f, 1.0f, 0.629f, 1.0f, 0.818f, 1.0f, 1.0f, 0.0f}};
constexpr float kPi = 3.14159265f;
}  // namespace

// @func 0x006F3268 SynthLr1Create
uint32_t SynthLr1Create(bool surround) {
    int slot = -1;
    for (int i = 0; i < 8; ++i) {
        if (r13::g_voiceHandles[i].handle_0 == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        ErrorPrintf("%s(%d) : snd_SynthLR1Create(BOOMRANG): Too many LR1 instances!\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0x1015);
        return 0;
    }
    r13::VoiceHandleEntry& entry = r13::g_voiceHandles[slot];
    char name[16];
    std::snprintf(name, sizeof name, "LR1:%d", slot);
    // NOTE: the original sets the word at 0x011D8858 to 2 around the call; nothing reads it.
    const uint32_t sid = brb::kSidLr1;
    if (brb::CreateRackUnit(&sid, 1, 0, nullptr, nullptr, nullptr, &g_lr1Units[slot], name, 0) < 0) {
        ErrorPrintf("snd_SynthLR1Create(BRB): Failed to create LR1 instance!\n");
        return 0;
    }
    BrbSource* unit = g_lr1Units[slot];
    int32_t rc = InsertRackUnit(unit, nullptr, 0);
    if (rc != 0) std::printf("brb_InsertRackUnitLast( g_effectList[slot].pRackUnit ) failed (returned %i)\n", rc);
    // NOTE: untracked: the unit is not stealable, so the handle can never be taken back.
    PoolVoice* voice = nullptr;
    rc = valloc::AllocRackVoice(unit, 100, &voice, true);
    if (rc != 0)
        std::printf("g_effectList[slot].pRackUnit->AllocVoice( brbVoice::MaxPriority, &g_effectList[slot].pVoice) "
                    "failed (returned %i)\n", rc);
    auto* host = reinterpret_cast<mod::ModuleHost*>(voice);  // a pool voice is a module host
    g_lr1Hosts[slot] = host;

    void* data = nullptr;
    if (host) {
        rc = ReserveAllModuleParams(host, &data);
        if (rc != 0) std::printf("pReverbVoice->LockPluginParams(&pParams) failed (returned %i)\n", rc);
    }
    if (data) {
        auto* p = static_cast<Lr1Params*>(data);
        auto words = [p](uint32_t offset) -> uint32_t& {
            return *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(p) + offset);
        };
        // Header: wet level 1.0, then two block counts (10 / 20).
        *reinterpret_cast<float*>(p) = 1.0f;
        words(4) = 10;
        words(8) = 20;
        words(0x40) = 1;
        words(0x44) = 15;
        words(0x48) = words(0x4C) = words(0x50) = 0;
        p->filter_54 = FilterParams{0, 1.0f, 0.0f, 1.0f};
        words(0x68) = 4;
        words(0x6C) = 0;
        // Taps: stereo uses one tap all round; surround spreads four taps at the diagonals.
        const uint32_t extraFlag = (g_synthInitFlags & 0x10) ? 0x100 : 0;
        if (surround) {
            p->tapFlags_70 = extraFlag | 0xC43;
            p->taps_74[0] = {kPi / 4, 0.0f, 1.0f, 1.0f};
            p->taps_74[1] = {3 * kPi / 4, 0.0f, 1.0f, 1.0f};
            p->taps_74[2] = {5 * kPi / 4, 0.0f, 1.0f, 1.0f};
            p->taps_74[3] = {7 * kPi / 4, 0.0f, 1.0f, 1.0f};
        } else {
            p->tapFlags_70 = extraFlag | 0x443;
            p->taps_74[0] = {0.0f, 2 * kPi, 1.0f, 1.0f};
        }
        p->settings_C = kLr1DefaultSettings;
        MarkChannels(host, -1);
    }
    entry.index_8 = -1;
    ++r13::g_voiceHandleCount;
    // Port: handles are slot tags; the original returned the voice pointer.
    entry.handle_0 = 0x4C520000u | static_cast<uint32_t>(slot + 1);
    return entry.handle_0;
}

// @func 0x006ECCC0 SynthLr1CreateApi
uint32_t SynthLr1CreateApi(bool surround) { return SynthLr1Create(surround); }

// @func 0x006ECCE8 SynthLr1DestroyApi
void SynthLr1DestroyApi(uint32_t handle, bool synchronous) { SynthLr1Destroy(handle, synchronous); }

// @func 0x006EF96C SynthShutdown
void SynthShutdown() {
    int32_t rc = StopSession();
    if (rc != 0) std::printf("brb_StopSession(NULL) failed (returned %i)\n", rc);
    if (r13::g_voiceHandleCount != 0) {
        for (const r13::VoiceHandleEntry& e : r13::g_voiceHandles)
            if (e.handle_0) SynthLr1Destroy(e.handle_0, true);
    }
    constexpr int kMasteringPrimary = 9;
    for (int i = 0; i < 10; ++i) {
        BrbSource*& unit = valloc::g_rackUnits[i];
        if (!unit) continue;
        rc = RemoveRackUnit(unit, i == kMasteringPrimary, nullptr, nullptr);
        if (rc != 0)
            std::printf("brb_DestroyRackUnit( s_rackUnits[i], i == kRackUnit_MasteringPrimary) failed (returned %i)\n",
                        rc);
        unit = nullptr;
    }
    for (mod::ModuleHost*& bus : mod::g_busHosts) bus = nullptr;
    mod::g_masterHost = nullptr;
    mod::g_headsetHost = nullptr;
    static const char* const kPackNames[4] = {"brb_spu_mp3_sampler_surround", "scream_spu_plugin_pack_aux_master",
                                              "scream_spu_plugin_pack_synth_submix",
                                              "scream_spu_plugin_pack_mp3"};
    for (int i = 0; i < 4; ++i) {
        if (!g_synthPluginPacks[i]) continue;
        rc = SessionUnregisterPluginPack(g_synthPluginPacks[i]);
        if (rc != 0)
            std::printf("brb_UnregisterPluginPackFromMem(_binary_%s_file_start) failed (returned %i)\n", kPackNames[i],
                        rc);
        g_synthPluginPacks[i] = nullptr;
    }
}

// @func 0x006D73DC SynthLr1SetSettings
void SynthLr1SetSettings(uint32_t handle, const Lr1Settings* settings) {
    if (!settings) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0x1C7E);
        return;
    }
    SetLr1Settings(handle, settings);
}

// @func 0x006D71B0 ApiSynthLr1SetTap
void ApiSynthLr1SetTap(uint32_t handle, float level, uint32_t unused, uint32_t a, uint32_t azimuthDeg,
                       uint32_t elevationDeg, uint32_t c, uint32_t flags, float spread) {
    if (level < 0.0f || level > 1.0f || spread < 0.0f || spread > 1.0f || azimuthDeg > 359 || elevationDeg > 360) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/api.cpp", 0x1B13);
        return;
    }
    SynthLr1SetFirstTap(handle, level, unused, a, azimuthDeg, elevationDeg, c, flags, spread);
}

// @func 0x006ECD7C SynthLr1SetTap
void SynthLr1SetTap(uint32_t handle, float level, uint32_t tap, uint32_t a, uint32_t b, uint32_t azimuthDeg,
                    uint32_t elevationDeg, uint32_t c, uint32_t flags, float spread) {
    SetLr1Tap(handle, level, tap, a, b, azimuthDeg, elevationDeg, c, flags, spread);
}

// @func 0x006F3A9C SynthLr1SetFirstTap
void SynthLr1SetFirstTap(uint32_t handle, float level, uint32_t, uint32_t a, uint32_t azimuthDeg,
                         uint32_t elevationDeg, uint32_t c, uint32_t flags, float spread) {
    SynthLr1SetTap(handle, level, 0, a, azimuthDeg, azimuthDeg, elevationDeg, c, flags, spread);
}

namespace {
void LockBusy(std::atomic<uint32_t>& word) {
    uint32_t cur = word.load();
    for (;;) {
        if (cur & 2) {
            cur = word.load();
            continue;
        }
        if (word.compare_exchange_weak(cur, cur | 2)) return;
    }
}
// Releases the busy bit, leaving the low two bits at 1.
void UnlockActive(std::atomic<uint32_t>& word) {
    uint32_t cur = word.load();
    while (!word.compare_exchange_weak(cur, (cur & ~3u) | 1u)) {
    }
}
}  // namespace

void BrbChannel::Lock() { LockBusy(lock_20); }
void BrbChannel::Unlock() { UnlockActive(lock_20); }

// @func 0x0070D6B0 TickRacks
void TickRacks(uint32_t ticks) {
    const uint32_t flags = r13::g_brbReportFlags;
    if (!(flags & 1) || !g_sessionVoices[0] || !(flags & 2)) return;
    for (BrbChannel& rack : g_brbChannels)
        if (!rack.muted_1C) rack.AdvanceSources(ticks);
}

// @func 0x0070E2D4 ReapRackUnits
void ReapRackUnits(BrbChannel* rack, uint32_t now, Allocator* allocator) {
    small3::ListNode* next = nullptr;
    for (small3::ListNode* n = rack->list_0.head; n; n = next) {
        next = n->next;  // NOTE: the original reads this after freeing a removed unit
        auto* unit = reinterpret_cast<BrbSource*>(n);
        const uint32_t state = unit->state_80.load(std::memory_order_acquire);
        if ((state & 2) && !(state & 4) && unit->timeout_4C.Expired()) {
            rack->Remove(unit, allocator);
            continue;
        }
        unit->field_64 = 0;
        unit->timeout_4C.now_5C = now;
    }
}

// @func 0x0070B26C InsertRackUnit
int32_t InsertRackUnit(BrbSource* unit, BrbSource* anchor, int32_t after) {
    BrbChannel& rack = g_brbChannels[unit->keyHi_10 >> 24];
    if (rack.list_0.count == 32) {
        mod::BrbLog(1, "brb_InsertRackUnit(): Maximum number of rack units (%d) exceeded!", 32);
        return -1;
    }
    if (anchor && &g_brbChannels[anchor->keyHi_10 >> 24] != &rack) {
        mod::BrbLog(1, "brb_InsertRackUnit(): Both rack units must be from the same rack!");
        return -1;
    }
    if (rack.Add(unit, anchor, after)) return 0;
    mod::BrbLog(1,
                "brb_InsertRackUnit(): %s ('%s') This SID/name combination has already been used! Rack units of the "
                "same type (SID) within the same rack MUST have unique names.",
                unit->layout_18->name_8, unit->name_1C);
    return -1;
}

// @func 0x0070D3D0 RemoveRackUnit
int32_t RemoveRackUnit(BrbSource* unit, bool wait, void (*onRemoved)(void*), void* arg) {
    const uint32_t rackIndex = unit->keyHi_10 >> 24;
    BrbChannel& rack = g_brbChannels[rackIndex];
    if (!rack.list_0.Contains(&unit->node_0)) return -1;
    auto unitOf = [](small3::ListNode* n) { return reinterpret_cast<BrbSource*>(n); };  // node_0 is first
    // Units of this and the earlier racks may feed it: drop their links to its voices.
    if (rackIndex != 0) {
        for (uint32_t i = 0; i <= rackIndex; ++i)
            for (small3::ListNode* n = g_brbChannels[i].list_0.head; n; n = n->next)
                if (unitOf(n) != unit) UnlinkPoolVoices(unitOf(n), unit);
    }
    capture::Capture& capture = capture::g_capture;
    if (capture.host_5C && static_cast<const void*>(capture.host_5C->voice_18) == unit) capture.Shutdown();
    // NOTE: brb globals +0x5C is the session clock.
    valloc::StopRack(&rack, unit, wait, onRemoved, arg, brb::g_brb.proc.clock_5C);
    brb::g_brb.proc.rackVoices_154 -= unit->count_98;
    if (wait) {
        while (r13::g_brbReportFlags & 2) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (!(r13::g_brbReportFlags & 2) || unit->timeout_4C.Expired()) break;
        }
    }
    rack.Remove(unit, brb::g_brb.allocator_2B30);
    return 0;
}

// @func 0x0070DE54 BrbChannel::Add
int32_t BrbChannel::Add(BrbSource* record, BrbSource* anchor, int32_t after) {
    LockBusy(lock_20);
    if (!InsertSorted(record)) {
        lock_20.fetch_and(~3u);
        return 0;
    }
    if (anchor) {
        if (after == 1) list_0.InsertAfter(&record->node_0, &anchor->node_0);
        else list_0.InsertBefore(&record->node_0, &anchor->node_0);
    } else if (after == 1) {
        list_0.InsertBefore(&record->node_0, list_0.head);
    } else {
        list_0.InsertAfter(&record->node_0, list_0.tail);
    }
    UnlockActive(lock_20);
    return 1;
}

// @func 0x0070E120 BrbChannel::Remove
void BrbChannel::Remove(BrbSource* record, Allocator* allocator) {
    auto* const callback = record->onRemoved_44;
    void* const callbackArg = record->onRemovedArg_48;
    LockBusy(lock_20);
    const uint32_t count = static_cast<uint32_t>(list_0.count);
    for (uint32_t i = 0; i < count; ++i) {
        if (entries_30[i].keyHi != record->keyHi_10 || entries_30[i].keyLo != record->keyLo_14) continue;
        if (i < count - 1) std::memmove(&entries_30[i], &entries_30[i + 1], (count - i - 1) * sizeof(Entry));
        break;
    }
    list_0.Remove(&record->node_0);
    UnlockActive(lock_20);
    mix::ReleaseUnit(*record);
    allocator->Free(record, 0x0FFF0147, 0, 0);
    if (callback) callback(callbackArg);
}

// @func 0x00705498 ACos
float ACos(float x) { return std::acos(x); }  // domain errors raise FE_INVALID like the original

// @func 0x007057C8 PowF
float PowF(float x, float y) { return std::pow(x, y); }

// @func 0x0070683C FModF
float FModF(float x, float y) { return std::fmod(x, y); }

// @func 0x00705DE4 SqrtF
float SqrtF(float x) { return std::sqrt(x); }

}  // namespace snd::r16

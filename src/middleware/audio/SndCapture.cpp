// See SndCapture.h.
#include "middleware/audio/SndCapture.h"

#include <chrono>
#include <cstring>
#include <thread>

#include "middleware/audio/SndFile.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndSmall2.h"

namespace snd::capture {

Capture g_capture{};

char g_captureMountPoint[12] = {};
char g_captureDirectory[0x180] = {};
char g_captureFilePrefix[32] = {};

namespace {
constexpr uint32_t kCaptureStatesId = 0x0E01F347;  // capture plugin's states module
constexpr uint32_t kAllocTag = 0x0FFF0147;
constexpr int kMaxWaitMs = 1000;

constexpr uint32_t kCaptureParamsId = 0x1401FF63;   // block the plugin fills
constexpr uint32_t kControlParamsId = 0x1201FCE9;   // start/stop control

struct CaptureStates {
    uint8_t pad_0[8];
    uint32_t busy_8;
    uint8_t pad_C[0xC];
    uint32_t channelStride_18;  // bytes between two channels' data in a frame
    uint8_t pad_1C[0x10];
    uint32_t flags_2C;          // bit 0: still recording
    uint8_t pad_30[0xC];
    uint32_t blockReady_3C;
};
struct CaptureParams {
    uint32_t field_0;
    uint8_t* block_4;           // NOTE: PS3 address
    uint32_t bytes_8;
    uint32_t control_C;         // bit 0: record
};

const CaptureStates* States(mod::ModuleHost* host) {
    void* states = nullptr;
    mod::GetModuleStates(host, &kCaptureStatesId, &states);
    return static_cast<const CaptureStates*>(states);
}
bool PluginStillRecording(mod::ModuleHost* host) { return (States(host)->flags_2C & 1) != 0; }

CaptureParams* Params(mod::ModuleHost* host, const uint32_t& id) {
    void* params = nullptr;
    mod::ReserveModuleParams(host, &id, &params);
    return static_cast<CaptureParams*>(params);
}
void Commit(mod::ModuleHost* host, const uint32_t& id) {
    small2::AtomicFlags10 flags{host->params_10};
    flags.MarkChannel(&id);
}

bool TrackBusy(const r16::AioRequest& track) { return !track.done_34 || track.error_28 != 0; }
void WaitForTrack(const r16::AioRequest& track) {
    while (TrackBusy(track)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}
uint32_t NextIndex(uint32_t i, uint32_t count) { return i + 1 < count ? i + 1 : 0; }
}  // namespace

// @func 0x007164E8 Capture::Initialize
int32_t Capture::Initialize(const r16::OutputRouting* routing, uint32_t routingIndex, uint32_t blockCount,
                            uint32_t framesPerBlock, uint32_t sampleBytes, uint32_t flags, float a, float b,
                            int32_t seconds, r16::Allocator* allocator) {
    constexpr uint32_t kInterleaved = 4, kShortSamples = 2;
    constexpr uint32_t kRequestBytes = 0x38;  // write request size in the original
    if (buffer_8 || seconds == 0) {
        Shutdown();
        if (seconds == 0) return 0;
    }
    if (routingIndex == 0) flags &= ~kInterleaved;
    const uint32_t index = routingIndex == 0xFF ? routing->currentRouting_0 : routingIndex;
    const r16::RoutingEntry& entry = routing->routings_820[index];
    uint32_t files = 0;
    if (flags & kInterleaved) {
        files = 1;
    } else {
        for (uint32_t ch = 0; ch < 8; ++ch)
            if (entry.field_8 & (1u << ch)) ++files;
    }
    nextTrack_58 = 0;
    trackCount_54 = files * blockCount - files;

    const uint32_t channels = entry.field_0;
    uint32_t frameChannels = channels;
    if (channels > 2 && (flags & kInterleaved)) frameChannels = (channels + 3) & ~3u;
    const uint32_t sampleSize = sampleBytes * ((flags & kShortSamples) ? 2 : 4);
    const uint32_t frameBytes = sampleSize * frameChannels * framesPerBlock;
    const uint32_t bufferBytes = frameBytes * blockCount;
    void* memory = allocator->Alloc(bufferBytes + trackCount_54 * kRequestBytes, kAllocTag, 0, 0);
    if (!memory) {
        mod::BrbLog(1, "brbCapture::Initialize(): FAILED TO ALLOCATE CAPTURE MEM BUFFER (%d kB)!", bufferBytes >> 10);
        return -1;
    }
    allocator_0 = allocator;
    routing_4 = routing;
    buffer_8 = static_cast<uint8_t*>(memory);
    bufferEnd_C = buffer_8 + bufferBytes;
    blockBytes_10 = sampleSize * framesPerBlock;
    frameBytes_14 = frameBytes;
    bufferBytes_18 = bufferBytes;
    writeBlock_1C = readBlock_20 = 0;
    routingIndex_24 = routingIndex;
    blockCount_28 = blockCount;
    blocksPerFile_2C = seconds == -1 ? 0xFFFFFFFFu
                                     : static_cast<uint32_t>(seconds) * 48000u / (sampleBytes * framesPerBlock);
    blockInFile_30 = 0;
    fields_34[0] = channels;
    fields_34[1] = frameChannels;
    fields_34[2] = framesPerBlock;
    fields_34[3] = sampleBytes;
    flags_44 = flags;
    field_48 = a;
    field_4C = b;
    recording_50 = blockPending_51 = 0;
    host_5C = nullptr;
    // NOTE: the port's write requests are native structs, allocated separately.
    delete[] tracks_A8;
    tracks_A8 = trackCount_54 ? new r16::AioRequest[trackCount_54] : nullptr;
    for (uint32_t i = 0; i < trackCount_54; ++i) {
        r16::AioRequest& r = tracks_A8[i];
        r = r16::AioRequest{};
        r.fd_0 = -1;
        r.buffer_10 = nullptr;
        r.error_28 = 0;
        r.id_2C = -1;
        r.bytesDone_30 = 0;
        r.done_34 = 1;
    }
    for (r16::AioOwner& file : files_68) file.fd_0 = -1;
    std::strcpy(g_captureMountPoint, "/app_home");
    std::strcpy(g_captureDirectory, "SCEA_SHARED");
    std::strcpy(g_captureFilePrefix, "brb_output_capture");
    return file::AioInit(g_captureMountPoint);
}

// @func 0x00716298 Capture::Shutdown
void Capture::Shutdown() {
    if (host_5C) {
        recording_50 = 0;
        mod::BrbLog(2, "brbCapture::Shutdown(): waiting for recording to finish...");
        for (int waited = 0; waited <= kMaxWaitMs && PluginStillRecording(host_5C); waited += 10)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        for (uint32_t i = 0; i < trackCount_54; ++i) WaitForTrack(tracks_A8[i]);
        for (r16::AioOwner& file : files_68) {
            if (file.fd_0 == -1) continue;
            file::CloseHandle(&file.fd_0);
            file.fd_0 = -1;
        }
    }
    if (g_captureMountPoint[0]) {
        file::AioFinish(g_captureMountPoint);
        g_captureMountPoint[0] = '\0';
    }
    if (buffer_8) allocator_0->Free(buffer_8, kAllocTag, 0, 0);
    allocator_0 = nullptr;
    routing_4 = nullptr;
    buffer_8 = nullptr;
    bufferEnd_C = nullptr;
    blockBytes_10 = frameBytes_14 = bufferBytes_18 = 0;
    writeBlock_1C = readBlock_20 = routingIndex_24 = blockCount_28 = blocksPerFile_2C = blockInFile_30 = 0;
    for (uint32_t& f : fields_34) f = 0;
    flags_44 = 0;
    field_48 = field_4C = 0.0f;
    recording_50 = blockPending_51 = 0;
    host_5C = nullptr;
}

// @func 0x007168E4 Capture::Process
int32_t Capture::Process() {
    if (!host_5C) return 0;
    const CaptureStates* states = States(host_5C);
    if (!recording_50) {
        if (states->flags_2C & 1) {
            // Recording was stopped: tell the plugin, keep writing what it still delivers.
            CaptureParams* control = Params(host_5C, kControlParamsId);
            control->control_C &= ~1u;
            Commit(host_5C, kControlParamsId);
        } else {
            for (uint32_t i = 0; i < trackCount_54; ++i) WaitForTrack(tracks_A8[i]);
            for (r16::AioOwner& file : files_68) {
                if (file.fd_0 == -1) continue;
                file::CloseHandle(&file.fd_0);
                file.fd_0 = -1;
            }
            host_5C = nullptr;
            return 0;
        }
    }
    if (states->busy_8) {
        blockPending_51 = 0;
        return 0;
    }
    if (blockPending_51) return 0;

    const bool interleaved = (flags_44 & 4) != 0;
    const uint32_t writeBytes = interleaved ? frameBytes_14 : blockBytes_10;
    if (states->blockReady_3C) {
        // One file for the interleaved frame, else one per channel the routing uses.
        uint32_t channelMask = 1;
        if (!interleaved) {
            uint32_t routing = routingIndex_24;
            if (routing == 0xFF) routing = routing_4->currentRouting_0;
            channelMask = routing_4->routings_820[routing].field_8;
        }
        const uint8_t* source = buffer_8 + readBlock_20 * frameBytes_14;
        int32_t result = 0;
        for (int channel = 0; channel < 8; ++channel) {
            if (!(channelMask & (1u << channel))) continue;
            r16::AioRequest& track = tracks_A8[nextTrack_58];
            if (!(flags_44 & 0x40) && TrackBusy(track))
                mod::BrbLog(1, "brbCapture::Process(): Blocking on unfinished file transfer");
            WaitForTrack(track);
            result = r16::StartAsyncWrite(&files_68[channel], &track, source, writeBytes, fileOffset_60);
            if (result <= -1) break;
            source += states->channelStride_18;
            nextTrack_58 = NextIndex(nextTrack_58, trackCount_54);
        }
        if (result <= -1) {
            mod::BrbLog(1, "brbCapture::Process(): failed to start async file write!");
            recording_50 = 0;
            return -1;
        }
        readBlock_20 = NextIndex(readBlock_20, blockCount_28);
        blockInFile_30 = NextIndex(blockInFile_30, blocksPerFile_2C);
        fileOffset_60 = blockInFile_30 == 0 ? 0 : fileOffset_60 + writeBytes;
    }

    // Hand the plugin the next block to fill.
    CaptureParams* params = Params(host_5C, kCaptureParamsId);
    params->block_4 = buffer_8 + writeBlock_1C * frameBytes_14;
    params->field_0 = 0;
    params->bytes_8 = frameBytes_14;
    Commit(host_5C, kCaptureParamsId);
    writeBlock_1C = NextIndex(writeBlock_1C, blockCount_28);
    blockPending_51 = 1;
    return 0;
}

}  // namespace snd::capture

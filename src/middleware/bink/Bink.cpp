// Bink playback: file IO, header parsing, frame timing, locks and memory helpers, the
// YUV -> RGB copy and the game's movie decoder adapter.
#include "middleware/bink/Bink.h"
#include "middleware/bink/BinkInternal.h"

#include "ape/level/ApeGuiMovie.h"
#include "ape/file/FileStream.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace bink {

namespace {

constexpr uint32_t kHeaderBytes = 0x2C;
constexpr int kMaxTracks = 256;

std::vector<uint32_t> g_soundTracks;  // set by SetSoundTracks, used by the next Open
AllocFn g_userAlloc = nullptr;
FreeFn g_userFree = nullptr;

uint32_t ReadLe32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t ReadLe16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

// Time (ms since the clock's start frame) at which the current frame is due.
uint32_t FrameDueMs(const Bink* bink) {
    const uint64_t frames = bink->frameNum - bink->startFrame;
    return static_cast<uint32_t>(frames * 1000u * bink->frameRateDiv / std::max<uint32_t>(bink->frameRate, 1));
}

void RestartClock(Bink* bink, uint32_t nowMs) {
    bink->startTimeMs = nowMs;
    bink->startFrame = bink->frameNum;
    bink->clockRunning = true;
}

}  // namespace

// ---- timer and memory ------------------------------------------------------

// @func 0x007BAA38 TimerMs
// @func 0x007B2C70 TimerMs (wrapper copy)
uint32_t TimerMs() {
    static const uint64_t base = plat::GetSystemTimeUsec();
    return static_cast<uint32_t>((plat::GetSystemTimeUsec() - base) / 1000u);
}

void SetMemory(AllocFn alloc, FreeFn free) {
    g_userAlloc = alloc;
    g_userFree = free;
}

// Blocks are 64-byte aligned. The byte before the block holds the distance back to the
// start of the underlying allocation and the byte before that how it was made (0 = C heap,
// 3 = user allocator, whose free function is kept 16 bytes before the block).
namespace {
constexpr uint8_t kFromHeap = 0;
constexpr uint8_t kFromUser = 3;
constexpr uint32_t kAllocSlack = 128;
}  // namespace

// @func 0x007BAB9C BinkAlloc
void* Alloc(uint32_t bytes) {
    if (bytes == 0 || bytes > 0xFFFFFFFDu - kAllocSlack)
        return nullptr;
    uint8_t kind = kFromHeap;
    uint8_t* raw = nullptr;
    if (g_userAlloc) {
        raw = static_cast<uint8_t*>(g_userAlloc(bytes + kAllocSlack));
        if (raw == reinterpret_cast<uint8_t*>(intptr_t(-1)))
            return nullptr;  // the user allocator refused
        if (raw)
            kind = kFromUser;
    }
    if (!raw)
        raw = static_cast<uint8_t*>(std::malloc(bytes + kAllocSlack));
    if (!raw)
        return nullptr;
    uint32_t pad = 64 - static_cast<uint32_t>(reinterpret_cast<uintptr_t>(raw) & 63);
    if (pad < 16)
        pad += 64;  // keep room for the header
    uint8_t* block = raw + pad;
    block[-1] = static_cast<uint8_t>(pad);
    block[-2] = kind;
    if (kind == kFromUser)
        std::memcpy(block - 16, &g_userFree, sizeof(FreeFn));
    return block;
}

// @func 0x007BAB04 BinkFree
void Free(void* ptr) {
    if (!ptr)
        return;
    uint8_t* block = static_cast<uint8_t*>(ptr);
    uint8_t* raw = block - block[-1];
    if (block[-2] == kFromUser) {
        FreeFn userFree;
        std::memcpy(&userFree, block - 16, sizeof(FreeFn));
        if (userFree)
            userFree(raw);
        return;
    }
    std::free(raw);
}

// @func 0x007B93D8 DefaultIoBufferSize
uint32_t DefaultIoBufferSize(uint32_t largestFrame) {
    // Room for two 128 KB-rounded frames' worth of data plus a page, at least 260 KB.
    uint32_t size = ((largestFrame + 0x1FFFF) & ~0x1FFFFu) + 0x1000;
    size = std::max<uint32_t>(size, 0x41000);
    return size & ~0xFFFu;
}

// @func 0x007BACD4 AudioDecodeBufferSize
uint32_t AudioDecodeBufferSize(uint32_t sampleRate, uint32_t channels) {
    // One transform block of 16-bit samples per channel (the block grows with the rate),
    // plus a small header, rounded down to 16 bytes.
    uint32_t blockSamples = 0x200;
    if (sampleRate >= 44100)
        blockSamples = 0x800;
    else if (sampleRate >= 22050)
        blockSamples = 0x400;
    return ((blockSamples * channels * 2) / 16 + 0xD0) & ~15u;
}

// ---- locks -------------------------------------------------------------------
// NOTE: the console wraps every lock in RAD Telemetry zones ("Waiting on %s",
// "Unlocking %s"); the port has no profiler hook, so only the locking remains.

// Takes a mutex, first trying without blocking (the console logs the wait when that fails).
// @func 0x007B2188 LockMutexTraced
void LockMutexTraced(rad::Mutex* mutex) {
    if (!rad::MutexLockTimeout(mutex, 0))
        rad::MutexLock(mutex);
}

// Takes a mutex within `timeoutMs` (0 = only try). Returns false when it stayed taken.
// @func 0x007B1EA8 LockMutexTimeoutTraced
bool LockMutexTimeoutTraced(rad::Mutex* mutex, int32_t timeoutMs) {
    if (rad::MutexLockTimeout(mutex, 0))
        return true;
    return timeoutMs != 0 && rad::MutexLockTimeout(mutex, timeoutMs);
}

// @func 0x007B2378 UnlockMutexTraced
void UnlockMutexTraced(rad::Mutex* mutex) { rad::MutexUnlock(mutex); }

// Locks two mutexes without deadlocking against a thread taking them in the other order:
// hold one, try the other, otherwise release and start from the other one.
// @func 0x007B26E8 LockMutexPair
void LockMutexPair(rad::Mutex* first, rad::Mutex* second) {
    for (;;) {
        LockMutexTraced(first);
        if (rad::MutexLockTimeout(second, 0))
            return;
        UnlockMutexTraced(first);
        LockMutexTraced(second);
        if (rad::MutexLockTimeout(first, 0))
            return;
        UnlockMutexTraced(second);
    }
}

// The instance IO lock is only used when IO runs on a background thread.
// @func 0x007B2148 TryLockInstanceIo
bool TryLockInstanceIo(Bink* bink) {
    if (bink->openFlags & kOpenNoThreadedIo)
        return true;
    return rad::MutexLockTimeout(&bink->ioLock, 0);
}

// @func 0x007B2348 LockInstanceIo
void LockInstanceIo(Bink* bink) {
    if (!(bink->openFlags & kOpenNoThreadedIo))
        LockMutexTraced(&bink->ioLock);
}

// @func 0x007B24B4 UnlockInstanceIo
void UnlockInstanceIo(Bink* bink) {
    if (!(bink->openFlags & kOpenNoThreadedIo))
        UnlockMutexTraced(&bink->ioLock);
}

// Waits (at most about a millisecond) for background IO on the instance to let go of its
// lock, without keeping it.
// @func 0x007B240C WaitInstanceIoIdle
void WaitInstanceIoIdle(Bink* bink) {
    if (bink->openFlags & kOpenNoThreadedIo)
        return;
    if (rad::MutexLockTimeout(&bink->ioLock, 1))
        UnlockMutexTraced(&bink->ioLock);
}

// @func 0x007B2E80 AtomicAddCounter
uint32_t AtomicAddCounter(volatile uint32_t* counter, uint32_t amount) { return rad::AtomicAdd32(counter, amount); }

// ---- simulated device speed -------------------------------------------------

void SetSimulate(Bink* bink, uint32_t bytesPerSecond) {
    bink->simulateRate = bytesPerSecond;
    bink->simulateDebtMs = 0;
}

// After a read of `bytes` that started at `startMs`, sleeps until the read has taken as long
// as it would on a device of the simulated speed.
// @func 0x007B2EA8 SimulateReadDelay
void SimulateReadDelay(Bink* bink, uint32_t bytes, uint32_t startMs) {
    if (bink->simulateRate == 0)
        return;
    uint32_t now = TimerMs();
    const int32_t expected = static_cast<int32_t>(uint64_t(bytes) * 1000u / bink->simulateRate);
    bink->simulateDebtMs += expected - static_cast<int32_t>(now - startMs);
    while (bink->simulateDebtMs > 0) {
        rad::SleepMs(1);
        const uint32_t later = TimerMs();
        bink->simulateDebtMs -= static_cast<int32_t>(later - now);
        now = later;
    }
}

// ---- file IO -------------------------------------------------------------------

// @func 0x007B9508 BinkFileOpen
bool FileOpen(Bink* bink, const char* path) {
    bink->file = ape::file::OpenGameFile(path);
    return bink->file != nullptr;
}

// @func 0x007B9658 BinkFileClose
void FileClose(Bink* bink) { bink->file.reset(); }

// @func 0x007B9E98 BinkFileReadHeader
bool FileReadHeader(Bink* bink, int64_t offset, void* dst, uint32_t bytes) {
    if (!bink->file || !bink->file->Seek(offset, SEEK_SET))
        return false;
    return bink->file->Read(dst, bytes) == bytes;
}

// Reads the compressed data of frame `index` (0-based) into bink->frameData.
// @func 0x007BA0E0 BinkFileReadFrame
bool FileReadFrame(Bink* bink, uint32_t index) {
    const uint32_t begin = bink->frameOffsets[index];
    const uint32_t end = bink->frameOffsets[index + 1];
    if (end < begin)
        return false;
    const uint32_t startMs = TimerMs();
    bink->frameData.resize(end - begin);
    if (!FileReadHeader(bink, begin, bink->frameData.data(), end - begin))
        return false;
    SimulateReadDelay(bink, end - begin, startMs);
    return true;
}

// ---- open / close ----------------------------------------------------------------

// @func 0x007B1D40 BinkSetSoundTrack
void SetSoundTracks(const uint32_t* trackIds, int count) {
    count = std::clamp(count, 0, 32);
    g_soundTracks.assign(trackIds, trackIds + count);
}

// @func 0x007B1D90 BinkGetFrameBuffersInfo
void GetFrameBuffersInfo(const Bink* bink, FrameBuffersInfo* info) {
    if (!bink || !info)
        return;
    auto round8 = [](uint32_t v) { return (v + 7) & ~7u; };
    info->bufferCount = bink->frames == 1 ? 1 : 2;
    info->yWidth = round8(bink->width);
    info->yHeight = round8(bink->height);
    info->cWidth = round8((bink->width + 1) / 2);
    info->cHeight = round8((bink->height + 1) / 2);
    info->hasAlpha = (bink->videoFlags & 0x100000) != 0;
}

// NOTE: the port's decoder owns its planes; registered buffers are only remembered.
// @func 0x007B1E84 BinkRegisterFrameBuffers
void RegisterFrameBuffers(Bink* bink, const void* buffers) {
    if (bink && buffers)
        bink->registeredBuffers = buffers;
}

// @func 0x007B3838 BinkByteSwap32
void ByteSwap32(void* data, uint32_t bytes) {
    uint8_t* p = static_cast<uint8_t*>(data);
    for (uint32_t words = (bytes + 3) / 4; words > 0; --words, p += 4) {
        std::swap(p[0], p[3]);
        std::swap(p[1], p[2]);
    }
}

namespace {

// Parses the fixed header, the track tables and the frame index.
bool ReadFileHeader(Bink* bink) {
    uint8_t h[kHeaderBytes];
    if (!FileReadHeader(bink, 0, h, kHeaderBytes))
        return false;
    if (h[0] != 'B' || h[1] != 'I' || h[2] != 'K' || h[3] < 'f' || h[3] > 'i') {
        plat::Log(plat::LogLevel::Error, "Bink: Not a Bink file.");
        return false;
    }
    bink->revision = static_cast<char>(h[3]);
    bink->frames = ReadLe32(h + 8);
    bink->largestFrame = ReadLe32(h + 12);
    bink->width = ReadLe32(h + 20);
    bink->height = ReadLe32(h + 24);
    bink->frameRate = ReadLe32(h + 28);
    bink->frameRateDiv = ReadLe32(h + 32);
    bink->videoFlags = ReadLe32(h + 36);
    const uint32_t trackCount = ReadLe32(h + 40);
    bink->fileTrackCount = trackCount;
    if (bink->frames == 0) {
        plat::Log(plat::LogLevel::Error, "Bink: The file doesn't contain any compressed frames yet.");
        return false;
    }
    if (bink->width == 0 || bink->height == 0 || bink->width > 7680 || bink->height > 4800 ||
        trackCount > kMaxTracks || bink->frameRate == 0 || bink->frameRateDiv == 0) {
        plat::Log(plat::LogLevel::Error, "Bink: The file has a corrupt header.");
        return false;
    }

    // Per track: max decoded size (unused here), then rate/flags, then the track id.
    std::vector<uint8_t> tables(size_t(trackCount) * 12 + (size_t(bink->frames) + 1) * 4);
    if (!FileReadHeader(bink, kHeaderBytes, tables.data(), static_cast<uint32_t>(tables.size()))) {
        plat::Log(plat::LogLevel::Error, "Bink: Error reading Bink header.");
        return false;
    }
    const uint8_t* p = tables.data() + trackCount * 4;
    bink->tracks.resize(trackCount);
    for (uint32_t i = 0; i < trackCount; ++i, p += 4) {
        bink->tracks[i].fileIndex = i;
        bink->tracks[i].sampleRate = ReadLe16(p);
        bink->tracks[i].flags = ReadLe16(p + 2);
    }
    for (uint32_t i = 0; i < trackCount; ++i, p += 4) bink->tracks[i].id = ReadLe32(p);

    bink->frameOffsets.resize(bink->frames + 1);
    bink->keyframes.resize(bink->frames + 1);
    for (uint32_t i = 0; i <= bink->frames; ++i, p += 4) {
        const uint32_t v = ReadLe32(p);
        bink->keyframes[i] = (v & 1) != 0;
        bink->frameOffsets[i] = v & ~1u;
    }
    for (uint32_t i = 0; i < bink->frames; ++i) {
        if (bink->frameOffsets[i + 1] < bink->frameOffsets[i]) {
            plat::Log(plat::LogLevel::Error, "Bink: This file has bad frame size data.");
            return false;
        }
    }
    return true;
}

}  // namespace

// Opens a movie: reads the header, keeps the requested sound tracks and sets up the decoder.
// @func 0x007B7140 BinkOpenWithOptions
Bink* OpenWithOptions(const char* path, uint32_t flags, const std::vector<uint32_t>& wantedTracks) {
    auto bink = std::make_unique<Bink>();
    bink->openFlags = flags;
    if (!FileOpen(bink.get(), path)) {
        plat::Log(plat::LogLevel::Error, "Bink: Error opening file. (%s)", path);
        return nullptr;
    }
    if (!ReadFileHeader(bink.get()))
        return nullptr;
    if (flags & kOpenSoundTracks) {
        // Keep only the listed tracks (in the order the file stores them).
        std::vector<AudioTrack> kept;
        for (const AudioTrack& t : bink->tracks) {
            if (std::find(wantedTracks.begin(), wantedTracks.end(), t.id) != wantedTracks.end())
                kept.push_back(t);
        }
        bink->tracks = std::move(kept);
    }
    for (AudioTrack& t : bink->tracks) {
        t.decoder = std::make_shared<AudioDecoder>();
        const uint32_t channels = (t.flags & kTrackStereo) ? 2 : 1;
        t.decoder->Init(t.sampleRate, channels, (t.flags & kTrackDct) != 0);
        t.pending.reserve(t.decoder->BufferBytes());
    }
    rad::MutexCreate(&bink->ioLock);
    rad::MutexCreate(&bink->priorityIoLock);
    rad::MutexCreate(&bink->soundLock);
    bink->video.Init(bink->width, bink->height, bink->revision, bink->videoFlags);
    FileSetIoBuffer(bink.get(), DefaultIoBufferSize(bink->largestFrame));
    RegisterOpen(bink.get());
    return bink.release();
}

// @func 0x007B9320 BinkOpen
Bink* Open(const char* path, uint32_t flags) {
    std::vector<uint32_t> tracks;
    if (flags & kOpenSoundTracks)
        tracks.swap(g_soundTracks);  // the track list applies to one open only
    return OpenWithOptions(path, flags, tracks);
}

// @func 0x007B4C20 BinkClose
void Close(Bink* bink) {
    if (!bink)
        return;
    UnregisterOpen(bink);
    LockInstanceIo(bink);
    FileClose(bink);
    UnlockInstanceIo(bink);
    rad::MutexDestroy(&bink->ioLock);
    rad::MutexDestroy(&bink->priorityIoLock);
    rad::MutexDestroy(&bink->soundLock);
    delete bink;
}

// ---- decoding and timing ------------------------------------------------------------

namespace {

// Decodes one track's packet (a 4-byte sample count, then whole blocks) into its pending PCM.
void DecodeSoundPacket(AudioTrack& track, const uint8_t* data, uint32_t size) {
    if (!track.decoder || size < 4)
        return;
    const uint8_t* p = data + 4;
    const uint8_t* end = data + size;
    track.pending.reserve(track.pending.size() + track.decoder->BlockBytes() / 2);
    while (p < end) {
        const size_t used = track.decoder->DecodeBlock(p, size_t(end - p), track.pending, &track.skipSamples);
        if (used == 0)
            break;
        p += used;
    }
}

}  // namespace

// Reads the current frame (or takes it from the read-ahead), decodes its sound packets and
// then the video.
// @func 0x007B67D8 BinkDecompressFrame
bool DecompressFrame(Bink* bink) {
    WaitForFrameIo(bink);
    LockInstanceIo(bink);
    const uint32_t index = bink->frameNum - 1;
    bool read = true;
    if (bink->prefetchIndex == index) {
        bink->frameData.swap(bink->prefetchData);
        bink->prefetchIndex = UINT32_MAX;
    } else {
        read = FileReadFrame(bink, index);
    }
    UnlockInstanceIo(bink);
    if (!read) {
        bink->readError = true;
        return false;
    }
    const uint8_t* p = bink->frameData.data();
    const uint8_t* end = p + bink->frameData.size();
    // Every track of the file (kept or not) has a packet: a size, then that many bytes. The
    // sound thread gets the frame's sound of all tracks at once, so they stay in step.
    LockMutexTraced(&bink->soundLock);
    bool complete = true;
    for (uint32_t i = 0; i < bink->fileTrackCount && complete; ++i) {
        const uint32_t size = end - p < 4 ? 0 : ReadLe32(p);
        complete = end - p >= 4 && size <= uint32_t(end - p - 4);
        if (!complete)
            break;
        p += 4;
        for (AudioTrack& t : bink->tracks) {
            if (t.fileIndex == i)
                DecodeSoundPacket(t, p, size);
        }
        p += size;
    }
    UnlockMutexTraced(&bink->soundLock);
    if (!complete)
        return false;
    RecordFrameTiming(bink, TimerMs());
    const bool ok = bink->video.DecodeFrame(p, size_t(end - p));
    const Picture& pic = bink->video.Current();
    bink->planes.y = &pic.y;
    bink->planes.u = &pic.u;
    bink->planes.v = &pic.v;
    bink->planes.a = bink->video.HasAlpha() ? &pic.a : nullptr;
    bink->lastFrameNum = bink->frameNum;
    ServiceBackground(bink);
    return ok;
}

// @func 0x007B7128 BinkDoFrame
bool DoFrame(Bink* bink) {
    if (!bink || bink->frameNum == 0 || bink->frameNum > bink->frames)
        return false;
    return DecompressFrame(bink);
}

// @func 0x007B64B0 BinkNextFrame
void NextFrame(Bink* bink) {
    if (!bink)
        return;
    bink->frameNum = bink->frameNum < bink->frames ? bink->frameNum + 1 : 1;
    if (bink->frameNum == 1)
        bink->clockRunning = false;  // looping restarts the clock
    ServiceSoundTracks(bink, false);
}

// @func 0x007B4488 BinkWait
bool Wait(Bink* bink) {
    if (!bink)
        return false;
    if (bink->paused)
        return true;
    const uint32_t now = TimerMs();
    if (!bink->clockRunning) {
        RestartClock(bink, now);
        return false;
    }
    const int32_t late = static_cast<int32_t>(now - bink->startTimeMs - FrameDueMs(bink));
    if (late < 0)
        return true;
    // Far behind without sound to keep pace with: start the clock again from here.
    if (bink->tracks.empty() && late > 2 * static_cast<int32_t>(bink->FrameMs()))
        RestartClock(bink, now);
    return false;
}

// @func 0x007B5DB0 BinkShouldSkip
bool ShouldSkip(Bink* bink) {
    if (!bink || bink->paused || bink->readError || bink->tracks.empty())
        return false;
    if (bink->frameNum + 2 >= bink->frames || !bink->clockRunning)
        return false;
    const int32_t late =
        static_cast<int32_t>(TimerMs() - bink->startTimeMs - FrameDueMs(bink));
    if (late <= static_cast<int32_t>(bink->FrameMs())) {
        bink->skippedInRow = 0;
        return false;
    }
    if (bink->skippedInRow > 3) {
        // Never drop more than four frames in a row.
        bink->skippedInRow = 0;
        return false;
    }
    ++bink->skippedInRow;
    ++bink->framesSkipped;
    return true;
}

// @func 0x007B4990 BinkPause
void Pause(Bink* bink, bool pause) {
    if (!bink || bink->paused == pause)
        return;
    const uint32_t now = TimerMs();
    if (pause) {
        bink->pauseStartMs = now;
    } else if (bink->clockRunning) {
        bink->startTimeMs += now - bink->pauseStartMs;  // the paused time does not count
    }
    bink->paused = pause;
    if (SoundOutput* output = CurrentSoundOutput())
        output->SetMoviePaused(bink, pause);
}

// @func 0x007B3F10 BinkSetVolume
void SetVolume(Bink* bink, uint32_t trackId, int32_t volume) {
    if (!bink)
        return;
    for (AudioTrack& t : bink->tracks) {
        if (t.id == trackId)
            t.volume = volume;
    }
}

// @func 0x007B3A18 BinkSetSpeakerVolumes
void SetSpeakerVolumes(Bink* bink, uint32_t trackId, const int32_t* levels, int count) {
    if (!bink)
        return;
    count = std::min(count, 8);
    for (AudioTrack& t : bink->tracks) {
        if (t.id != trackId)
            continue;
        for (int i = 0; i < count; ++i) t.speakerLevels[i] = levels[i];
        t.speakersSet = true;
    }
}

// ---- pixel output ------------------------------------------------------------------

void PixelToRgb(int y, int u, int v, uint8_t rgb[3]) {
    auto clamp = [](int value) { return static_cast<uint8_t>(value < 0 ? 0 : (value > 255 ? 255 : value)); };
    const int c = (y - 16) * 298;
    const int d = u - 128;
    const int e = v - 128;
    rgb[0] = clamp((c + 409 * e + 128) >> 8);
    rgb[1] = clamp((c - 100 * d - 208 * e + 128) >> 8);
    rgb[2] = clamp((c + 516 * d + 128) >> 8);
}

// Converts the current picture (BT.601, video range) to 32-bit pixels at (destX, destY).
void CopyToBuffer(const Bink* bink, void* dest, uint32_t destPitch, uint32_t destHeight, uint32_t destX,
                  uint32_t destY, PixelFormat format) {
    if (!bink || !dest)
        return;
    const Picture& pic = bink->video.Current();
    const bool alpha = bink->video.HasAlpha();
    const uint32_t rows = std::min(bink->height, destHeight > destY ? destHeight - destY : 0u);
    for (uint32_t y = 0; y < rows; ++y) {
        uint8_t* out = static_cast<uint8_t*>(dest) + size_t(destY + y) * destPitch + size_t(destX) * 4;
        const uint8_t* ly = pic.y.pixels.data() + size_t(y) * pic.y.stride;
        const uint8_t* lu = pic.u.pixels.data() + size_t(y / 2) * pic.u.stride;
        const uint8_t* lv = pic.v.pixels.data() + size_t(y / 2) * pic.v.stride;
        const uint8_t* la = alpha ? pic.a.pixels.data() + size_t(y) * pic.a.stride : nullptr;
        for (uint32_t x = 0; x < bink->width; ++x, out += 4) {
            uint8_t rgb[3];
            PixelToRgb(ly[x], lu[x / 2], lv[x / 2], rgb);
            out[0] = format == PixelFormat::Rgba32 ? rgb[0] : rgb[2];
            out[1] = rgb[1];
            out[2] = format == PixelFormat::Rgba32 ? rgb[2] : rgb[0];
            out[3] = la ? la[x] : 255;
        }
    }
}

// ---- game movie decoder ---------------------------------------------------------------

namespace {

class BinkMovieDecoder final : public ape::MovieDecoder {
public:
    explicit BinkMovieDecoder(Bink* bink) : bink_(bink) {}
    ~BinkMovieDecoder() override { Close(bink_); }

    uint32_t Width() const override { return bink_->width; }
    uint32_t Height() const override { return bink_->height; }
    uint32_t FrameCount() const override { return bink_->frames; }
    uint32_t CurrentFrame() const override { return bink_->frameNum; }
    void SetPaused(bool paused) override { Pause(bink_, paused); }
    void SetTrackVolume(int32_t track, int32_t volume) override {
        SetVolume(bink_, static_cast<uint32_t>(track), volume);
    }
    void SetTrackSpeakers(int32_t track, const int32_t levels[8]) override {
        SetSpeakerVolumes(bink_, static_cast<uint32_t>(track), levels, 8);
    }
    bool Wait() override { return bink::Wait(bink_); }
    void DecodeFrame() override { DoFrame(bink_); }
    bool ShouldSkip() override { return bink::ShouldSkip(bink_); }
    void NextFrame() override { bink::NextFrame(bink_); }
    // A bink::FramePlanes, refreshed by every decode.
    void* FrameBuffers() override { return &bink_->planes; }

private:
    Bink* bink_;
};

std::unique_ptr<ape::MovieDecoder> CreateMovieDecoder(const char* path, const int32_t* tracks, int trackCount) {
    std::vector<uint32_t> ids(tracks, tracks + trackCount);
    SetSoundTracks(ids.data(), trackCount);
    Bink* bink = Open(path, kOpenSoundTracks);
    if (!bink)
        return nullptr;
    return std::make_unique<BinkMovieDecoder>(bink);
}

}  // namespace

void InstallMovieDecoder() { ape::SetMovieDecoderFactory(&CreateMovieDecoder); }

}  // namespace bink

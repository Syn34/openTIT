// Bink's background work: the IO thread that reads the next frame ahead of the decoder, the
// sound thread that hands decoded PCM to the sound output, and the global state both share
// (list of open movies, global locks, the installed sound system).
//
// The console runs these as lv2 PPU threads woken by RAD semaphores; the port uses the same
// RAD layer on top of std::thread.
#include "middleware/bink/BinkInternal.h"

#include <algorithm>

namespace bink {

namespace {

constexpr int32_t kIoWakeMs = 30;     // the IO thread also polls this often
constexpr int32_t kSoundMixMs = 10;   // "Sound mix delay"
constexpr size_t kTimingHistory = 16;

struct Globals {
    volatile uint32_t refs = 0;
    rad::Mutex listLock;    // "Bink list mutex"
    rad::Mutex soundLock;   // "Bink global sound mutex"
    rad::Mutex ioLock;      // "Bink global io mutex"
    std::vector<Bink*> open;

    rad::Thread ioThread;
    rad::Semaphore ioWake;
    bool ioRunning = false;
    volatile uint32_t ioQuit = 0;

    rad::Thread soundThread;
    rad::Semaphore soundWake;
    bool soundRunning = false;
    volatile uint32_t soundQuit = 0;

    SoundSystemOpen soundOpen = nullptr;
    SoundOutput* sound = nullptr;
    uint32_t moviesWithSound = 0;

    // The program may end in the middle of a movie: the threads must be gone first.
    ~Globals() {
        if (ioRunning)
            StopIoThread();
        if (soundRunning)
            StopSoundThread();
    }
};

Globals& G() {
    static Globals globals;
    return globals;
}

int32_t IoThreadMain(void*);
int32_t SoundThreadMain(void*);

void StartIoThread() {
    Globals& g = G();
    LockMutexTraced(&g.ioLock);
    if (!g.ioRunning) {
        rad::SemaphoreCreate(&g.ioWake, 0, 0x7FFFFFFF);
        g.ioQuit = 0;
        g.ioRunning = rad::ThreadCreate(&g.ioThread, &IoThreadMain, nullptr, 1, "Bink IO");
    }
    UnlockMutexTraced(&g.ioLock);
}

void StartSoundThread() {
    Globals& g = G();
    LockMutexTraced(&g.soundLock);
    if (!g.soundRunning) {
        rad::SemaphoreCreate(&g.soundWake, 0, 0x7FFFFFFF);
        g.soundQuit = 0;
        g.soundRunning = rad::ThreadCreate(&g.soundThread, &SoundThreadMain, nullptr, 2, "Bink Snd");
    }
    UnlockMutexTraced(&g.soundLock);
}

// IO thread: woken after every decoded frame (or every 30 ms), reads ahead for each movie
// whose IO lock is free. Movies are only removed from the list under the list lock, which
// the thread takes around each movie's service.
// @func 0x007B51F8 BinkIoThreadMain
int32_t IoThreadMain(void*) {
    Globals& g = G();
    while (!g.ioQuit) {
        rad::SemaphoreWait(&g.ioWake, kIoWakeMs);
        if (g.ioQuit)
            break;
        LockMutexTraced(&g.listLock);
        for (Bink* bink : g.open) {
            if (bink->openFlags & kOpenNoThreadedIo)
                continue;
            FileServiceBackground(bink);
        }
        UnlockMutexTraced(&g.listLock);
    }
    return 0;
}

// Sound thread: every few milliseconds hands each movie's decoded PCM to the output.
// @func 0x007B3330 BinkSoundThreadMain
int32_t SoundThreadMain(void*) {
    Globals& g = G();
    while (!g.soundQuit) {
        rad::SemaphoreWait(&g.soundWake, kSoundMixMs);
        if (g.soundQuit)
            break;
        LockMutexTraced(&g.listLock);
        for (Bink* bink : g.open) MixSound(bink);
        UnlockMutexTraced(&g.listLock);
    }
    return 0;
}

}  // namespace

// Creates the global locks the first time any movie (or the sound system) needs them.
// @func 0x007B2F80 BinkGlobalsAddRef
void GlobalsAddRef() {
    Globals& g = G();
    if (rad::AtomicAdd32(&g.refs, 1) == 0) {
        rad::MutexCreate(&g.listLock);
        rad::MutexCreate(&g.soundLock);
        rad::MutexCreate(&g.ioLock);
    }
}

// Drops a reference; the last one stops both threads and frees the global locks.
// @func 0x007B5F60 BinkGlobalsRelease
void GlobalsRelease() {
    Globals& g = G();
    if (g.refs == 0 || rad::AtomicAdd32(&g.refs, uint32_t(-1)) != 1)
        return;
    StopIoThread();
    StopSoundThread();
    rad::MutexDestroy(&g.listLock);
    rad::MutexDestroy(&g.soundLock);
    rad::MutexDestroy(&g.ioLock);
}

// @func 0x007B2C98 BinkStopIoThread
void StopIoThread() {
    Globals& g = G();
    LockMutexTraced(&g.ioLock);
    if (g.ioRunning) {
        g.ioQuit = 1;
        rad::SemaphorePost(&g.ioWake, 1);
        rad::ThreadWaitDone(&g.ioThread, -1, nullptr);
        rad::ThreadClose(&g.ioThread);
        rad::SemaphoreDestroy(&g.ioWake);
        g.ioRunning = false;
    }
    UnlockMutexTraced(&g.ioLock);
}

// @func 0x007B2D8C BinkStopSoundThread
void StopSoundThread() {
    Globals& g = G();
    LockMutexTraced(&g.soundLock);
    if (g.soundRunning) {
        g.soundQuit = 1;
        rad::SemaphorePost(&g.soundWake, 1);
        rad::ThreadWaitDone(&g.soundThread, -1, nullptr);
        rad::ThreadClose(&g.soundThread);
        rad::SemaphoreDestroy(&g.soundWake);
        g.soundRunning = false;
    }
    UnlockMutexTraced(&g.soundLock);
}

void RegisterOpen(Bink* bink) {
    GlobalsAddRef();
    Globals& g = G();
    LockMutexTraced(&g.listLock);
    g.open.push_back(bink);
    UnlockMutexTraced(&g.listLock);
    if (!(bink->openFlags & kOpenNoThreadedIo))
        StartIoThread();
    if (!bink->tracks.empty()) {
        LockMutexTraced(&g.soundLock);
        ++g.moviesWithSound;
        UnlockMutexTraced(&g.soundLock);
        StartSoundThread();
    }
}

void UnregisterOpen(Bink* bink) {
    Globals& g = G();
    LockMutexTraced(&g.listLock);  // waits for the threads to finish with this movie
    g.open.erase(std::remove(g.open.begin(), g.open.end(), bink), g.open.end());
    UnlockMutexTraced(&g.listLock);
    if (!bink->tracks.empty()) {
        LockMutexTraced(&g.soundLock);
        --g.moviesWithSound;
        if (g.sound)
            g.sound->Stop(bink);
        UnlockMutexTraced(&g.soundLock);
    }
    GlobalsRelease();
}

SoundOutput* CurrentSoundOutput() { return G().sound; }

// @func 0x007B31D8 BinkSetSoundSystem
bool SetSoundSystem(SoundSystemOpen open, void* param) {
    if (!open)
        return false;
    GlobalsAddRef();
    Globals& g = G();
    LockMutexTraced(&g.soundLock);
    // A different system may only replace the current one while no movie plays sound.
    if (g.soundOpen && g.soundOpen != open && g.moviesWithSound != 0) {
        UnlockMutexTraced(&g.soundLock);
        return false;
    }
    g.soundOpen = open;
    if (SoundOutput* output = open(param))
        g.sound = output;
    const bool ok = g.sound != nullptr;
    UnlockMutexTraced(&g.soundLock);
    return ok;
}

// ---- per-movie background work --------------------------------------------------------

// Lets the IO thread know a frame was consumed and waits until it is not in the middle of
// reading for this movie, so the decoder can take the IO lock.
// @func 0x007B24E8 BinkWaitForFrameIo
void WaitForFrameIo(Bink* bink) {
    if (bink->openFlags & kOpenNoThreadedIo)
        return;
    Globals& g = G();
    if (g.ioRunning)
        rad::SemaphorePost(&g.ioWake, 1);
    LockMutexTraced(&bink->priorityIoLock);
    UnlockMutexTraced(&bink->priorityIoLock);
}

// After a frame: wake the IO thread for the next read-ahead and, without a sound thread,
// pass the decoded sound on directly.
// @func 0x007B4010 BinkServiceBackground
void ServiceBackground(Bink* bink) {
    Globals& g = G();
    if (!(bink->openFlags & kOpenNoThreadedIo) && g.ioRunning)
        rad::SemaphorePost(&g.ioWake, 1);
    if (!bink->tracks.empty()) {
        if (g.soundRunning)
            rad::SemaphorePost(&g.soundWake, 1);
        else
            MixSound(bink);
    }
}

// Hands every track's pending PCM to the sound output.
// @func 0x007B27E0 BinkMixSound
void MixSound(Bink* bink) {
    LockMutexTraced(&bink->soundLock);
    SoundOutput* out = CurrentSoundOutput();
    for (AudioTrack& t : bink->tracks) {
        if (t.pending.empty() || !t.decoder)
            continue;
        if (out && !bink->paused) {
            const uint32_t ch = t.decoder->Channels() ? t.decoder->Channels() : 1;
            out->Submit(bink, t.id, t.pending.data(), t.pending.size() / ch, ch, t.decoder->SampleRate(),
                        t.volume, t.speakersSet ? t.speakerLevels : nullptr);
        }
        if (out || !bink->paused)
            t.pending.clear();
    }
    if (out && !bink->paused)
        out->Commit(bink);
    UnlockMutexTraced(&bink->soundLock);
}

// Checks each track's output. A track whose output ran dry while the movie plays is marked
// starved; with `resync` its stale pending sound is dropped so it restarts in step with the
// picture. Returns true when any track is starved.
// @func 0x007B6148 BinkServiceSoundTracks
bool ServiceSoundTracks(Bink* bink, bool resync) {
    SoundOutput* out = CurrentSoundOutput();
    if (!out || bink->tracks.empty())
        return false;
    bool anyStarved = false;
    LockMutexTraced(&bink->soundLock);
    for (AudioTrack& t : bink->tracks) {
        t.starved = !bink->paused && out->Queued(bink, t.id) == 0 && bink->framesDecoded > 1;
        if (t.starved) {
            anyStarved = true;
            if (resync)
                t.pending.clear();
        }
    }
    UnlockMutexTraced(&bink->soundLock);
    return anyStarved;
}

// Notes when a frame was decoded (the playback summary's frame-rate history) and starts the
// movie clock with the first frame.
// @func 0x007B4708 BinkRecordFrameTiming
void RecordFrameTiming(Bink* bink, uint32_t nowMs) {
    if (bink->frameTimes.size() == kTimingHistory)
        bink->frameTimes.erase(bink->frameTimes.begin());
    bink->frameTimes.push_back(nowMs);
    ++bink->framesDecoded;
    if (!bink->clockRunning) {
        bink->startTimeMs = nowMs;
        bink->startFrame = bink->frameNum;
        bink->clockRunning = true;
    }
}

// ---- background file reads ------------------------------------------------------------

// Sizes the read-ahead buffer: page aligned, whole 128 KB units.
// @func 0x007B9410 BinkFileSetIoBuffer
void FileSetIoBuffer(Bink* bink, uint32_t bytes) {
    LockInstanceIo(bink);
    bink->ioBufferBytes = std::max<uint32_t>(bytes & ~0x1FFFFu, 0x20000u);
    bink->prefetchData.clear();
    bink->prefetchData.reserve(std::min<uint32_t>(bink->ioBufferBytes, bink->largestFrame));
    bink->prefetchIndex = UINT32_MAX;
    UnlockInstanceIo(bink);
}

// Reads the frame after the one being shown into the read-ahead buffer, unless it is there
// already or the decoder holds the IO lock. Returns true when it read something.
// @func 0x007B9710 BinkFileBackgroundRead
static bool FileBackgroundRead(Bink* bink) {
    // The frame the decoder needs next: frameNum itself until it has been decoded, then
    // the one after it (wrapping for looping movies). Indices are 0-based.
    const uint32_t next = bink->lastFrameNum == bink->frameNum ? bink->frameNum % bink->frames : bink->frameNum - 1;
    if (bink->prefetchIndex == next || !bink->file)
        return false;
    const uint32_t begin = bink->frameOffsets[next];
    const uint32_t bytes = bink->frameOffsets[next + 1] - begin;
    if (bytes > std::max(bink->ioBufferBytes, bink->largestFrame))
        return false;
    bink->prefetchData.resize(bytes);
    if (!FileReadHeader(bink, begin, bink->prefetchData.data(), bytes)) {
        bink->prefetchIndex = UINT32_MAX;
        return false;
    }
    bink->prefetchIndex = next;
    return true;
}

// @func 0x007B9D78 BinkFileServiceBackground
bool FileServiceBackground(Bink* bink) {
    LockMutexTraced(&bink->priorityIoLock);
    bool did = false;
    if (TryLockInstanceIo(bink)) {
        did = FileBackgroundRead(bink);
        UnlockInstanceIo(bink);
    }
    UnlockMutexTraced(&bink->priorityIoLock);
    return did;
}

}  // namespace bink

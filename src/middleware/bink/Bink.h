// Bink movie playback API for the PC port: opening a .bik file, decoding frames in step with
// the clock, and handing the decoded planes (or RGBA pixels) to the caller.
//
// The console library streams the file on background IO and sound threads; the port reads
// each frame synchronously when it is decoded, which is plenty for movie playback from disk.
// Sound tracks are parsed and skipped (their volumes are remembered for an audio backend).
#pragma once

#include "middleware/bink/BinkVideo.h"
#include "middleware/bink/RadPlatform.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace plat {
class File;
}

namespace bink {

// Open flags (the values the game passes are kept for reference).
constexpr uint32_t kOpenSoundTracks = 0x4000;    // use the track list given to SetSoundTracks
constexpr uint32_t kOpenNoThreadedIo = 0x08000000;

// CopyToBuffer destination formats.
enum class PixelFormat { Rgba32, Bgra32 };

struct AudioTrack {
    uint32_t id = 0;
    uint32_t sampleRate = 0;
    uint16_t flags = 0;
    int32_t volume = 0x8000;        // 0..0x8000 = full
    int32_t speakerLevels[8] = {};  // per output speaker, 0x8000 = full
};

// The planes of the picture decoded last (the decoder double-buffers, so the plane
// pointers change with every frame; this struct's address does not).
struct FramePlanes {
    const Plane* y = nullptr;
    const Plane* u = nullptr;
    const Plane* v = nullptr;
    const Plane* a = nullptr;  // null without an alpha plane
};

// One open movie. Frame numbers are 1-based like the console API.
struct Bink {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t frames = 0;
    uint32_t frameNum = 1;       // frame decoded by the next DoFrame
    uint32_t lastFrameNum = 0;   // frame decoded last
    uint32_t frameRate = 30;
    uint32_t frameRateDiv = 1;
    bool readError = false;
    uint32_t openFlags = 0;
    bool paused = false;

    // Clock: the frame `startFrame` was due at `startTimeMs`.
    uint32_t startTimeMs = 0;
    uint32_t startFrame = 0;
    bool clockRunning = false;
    uint32_t pauseStartMs = 0;
    uint32_t skippedInRow = 0;
    uint32_t framesSkipped = 0;

    // Simulated device speed (bytes per second, 0 = off) and the time owed to it.
    uint32_t simulateRate = 0;
    int32_t simulateDebtMs = 0;

    char revision = 'i';
    uint32_t videoFlags = 0;
    uint32_t largestFrame = 0;
    uint32_t fileTrackCount = 0;     // sound tracks stored in the file
    std::vector<AudioTrack> tracks;  // the tracks kept open
    std::vector<uint32_t> frameOffsets;  // numFrames + 1 entries, keyframe bit stripped
    std::vector<bool> keyframes;
    std::unique_ptr<plat::File> file;
    std::vector<uint8_t> frameData;
    VideoDecoder video;
    FramePlanes planes;

    // Instance locks (IO, priority IO, sound) of the threaded console library.
    rad::Mutex ioLock;
    rad::Mutex priorityIoLock;
    rad::Mutex soundLock;

    uint32_t FrameMs() const { return frameRate ? 1000u * frameRateDiv / frameRate : 33u; }
};

// Track ids to open with the next Open that passes kOpenSoundTracks.
void SetSoundTracks(const uint32_t* trackIds, int count);

Bink* Open(const char* path, uint32_t flags);
void Close(Bink* bink);
// Reads and decodes the current frame. Returns false when the frame could not be decoded.
bool DoFrame(Bink* bink);
// Advances to the next frame (wrapping to the first after the last).
void NextFrame(Bink* bink);
// True while the current frame is not due yet.
bool Wait(Bink* bink);
// True when playback is late by more than a frame and the decoded frame should be dropped.
bool ShouldSkip(Bink* bink);
void Pause(Bink* bink, bool pause);
void SetVolume(Bink* bink, uint32_t trackId, int32_t volume);
void SetSpeakerVolumes(Bink* bink, uint32_t trackId, const int32_t* levels, int count);
// Converts the current picture to 32-bit pixels.
void CopyToBuffer(const Bink* bink, void* dest, uint32_t destPitch, uint32_t destHeight, uint32_t destX,
                  uint32_t destY, PixelFormat format);
// Simulates a device reading `bytesPerSecond` (0 turns the simulation off).
void SetSimulate(Bink* bink, uint32_t bytesPerSecond);

// Memory routed through the optional user allocator; 64-byte aligned.
using AllocFn = void* (*)(uint32_t bytes);
using FreeFn = void (*)(void* ptr);
void SetMemory(AllocFn alloc, FreeFn free);
void* Alloc(uint32_t bytes);
void Free(void* ptr);

// Milliseconds since the first call.
uint32_t TimerMs();

// Size of the IO buffer for a file whose largest frame is `largestFrame` bytes.
uint32_t DefaultIoBufferSize(uint32_t largestFrame);
// Size of one track's decode buffer.
uint32_t AudioDecodeBufferSize(uint32_t sampleRate, uint32_t channels);

// Registers the Bink decoder as the game's movie decoder (ape::SetMovieDecoderFactory).
void InstallMovieDecoder();

}  // namespace bink

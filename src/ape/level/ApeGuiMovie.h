// openTIT - Full-screen movies played through the GUI (Bink on the console).
//
// A GuiMovie owns a decoder for one movie file, its voice/music/effect
// sound tracks and the frame textures the render thread draws. The game
// creates one per movie (SlyGame::PlayGuiMovie), places and scales it, asks
// for its frame number and whether it ended, and releases it; the release
// is deferred until the render thread is done with the frame textures.
//
// The decoder itself is middleware: the port reaches it through the
// MovieDecoder interface below (no decoder is installed by default, so
// opening a movie fails the way a missing file does on the console).
#pragma once

#include "agl/AglResources.h"

#include <cstdint>
#include <memory>

namespace ape {

// The decoder of one opened movie (a Bink handle on the console).
class MovieDecoder {
public:
    virtual ~MovieDecoder() = default;
    virtual uint32_t Width() const = 0;
    virtual uint32_t Height() const = 0;
    virtual uint32_t FrameCount() const = 0;
    // 1-based number of the frame decoded last.
    virtual uint32_t CurrentFrame() const = 0;
    virtual void SetPaused(bool paused) = 0;
    // Volume (0..0x8000 = full) of a sound track, and its share on each of
    // the eight output speakers (front L/R, centre, LFE, back L/R, side L/R).
    virtual void SetTrackVolume(int32_t track, int32_t volume) = 0;
    virtual void SetTrackSpeakers(int32_t track, const int32_t levels[8]) = 0;
    // True while the next frame is not due yet.
    virtual bool Wait() = 0;
    virtual void DecodeFrame() = 0;
    // True when the decoder is behind and should drop the decoded frame.
    virtual bool ShouldSkip() = 0;
    virtual void NextFrame() = 0;
    // The decoder's frame planes (handed to the frame textures).
    virtual void* FrameBuffers() = 0;
};

// Opens `path` with the given sound tracks; null when it cannot be played.
using MovieDecoderFactory = std::unique_ptr<MovieDecoder> (*)(const char* path, const int32_t* tracks,
                                                              int trackCount);
void SetMovieDecoderFactory(MovieDecoderFactory factory);
// Output channels of the audio device (the console's game global
// 0x00F66844): more than two routes the tracks to the surround speakers.
void SetMovieAudioChannels(int channels);

// One movie frame to draw: a screen-aligned quad in clip space (left/top
// corner and extent, x right and y up from -1..1), tinted white with the
// movie's opacity, sampling the decoder's frame planes (frameWidth x
// frameHeight pixels) through the YUV conversion. The console drew it with
// its own vertex and fragment programs; the port hands it to whatever
// presents movie frames (nothing is drawn without one).
struct MovieFrameQuad {
    float left = -1.0f;
    float top = -1.0f;
    float width = 0.0f;
    float height = 0.0f;
    float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    void* planes = nullptr;
    uint32_t frameWidth = 0;
    uint32_t frameHeight = 0;
};
using MovieFramePresenter = void (*)(const MovieFrameQuad& quad);
void SetMovieFramePresenter(MovieFramePresenter presenter);

// Base of the movie object (vtable 0x00B22598): an unnamed resource.
class GuiMovieResource : public agl::AglResource {
public:
    GuiMovieResource() = default;
    ~GuiMovieResource() override;
    // The release goes through the owner's GuiMovie::Release.
    void Release() override {}
    // Slot 3: the base has no name. NOTE: the console shares this function
    // with other unnamed resource classes (AglTopology among them).
    // @func 0x007948D8 GuiMovieResource::GetName
    virtual const char* GetName() const { return ""; }
};

class GuiMovie : public GuiMovieResource {
public:
    enum State : int32_t { kPlaying = 0, kFinished = 1, kClosed = 2 };

    // Opens the movie with the voice-over track of `voLanguage` and all
    // tracks at `volume` (0x004D245C); null when it cannot be played.
    static GuiMovie* Create(const char* path, int32_t voLanguage, int32_t volume);
    ~GuiMovie() override;
    // Drops a reference; the last one closes the movie after the frames in
    // flight (0x004D22B0).
    void Release() override;

    // Centres the scaled frame on the display, then moves it by (x, y)
    // (0x004D21B4).
    void SetPosition(int32_t x, int32_t y);
    void SetScale(float scale)
    {
        scaleX = scale;
        scaleY = scale;
    }
    uint32_t Frame() const;
    void SetPaused(bool paused);
    bool Finished() const { return state != kPlaying; }
    // Render thread: decodes the frame that is due (dropping late ones) and
    // draws it; the state after the frame (0x004D28F8).
    State Draw();

    char name[0x100] = {};                    // +0x10 the file path
    std::unique_ptr<MovieDecoder> decoder;    // +0x110
    State state = kClosed;                    // +0x114
    float scaleX = 1.0f;                      // +0x118
    float scaleY = 1.0f;                      // +0x11C
    uint32_t width = 0;                       // +0x120
    uint32_t height = 0;                      // +0x124
    int32_t x = 0;                            // +0x128 top left on the display
    int32_t y = 0;                            // +0x12C
    // +0x130 the frame texture set (0xA8 bytes on the console).
    struct FrameTextures* frames = nullptr;

private:
    GuiMovie() = default;
    // Deferred destruction callback (0x004D23CC).
    static void Close(void* object);
};

} // namespace ape

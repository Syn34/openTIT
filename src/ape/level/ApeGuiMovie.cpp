// openTIT - Full-screen movies played through the GUI.
#include "ape/level/ApeGuiMovie.h"

#include "agl/AglDeferred.h"
#include "agl/AglDisplay.h"
#include "agl/AglState.h"
#include "ape/core/ApeString.h"
#include "ape/file/ApeFile.h"

#include <algorithm>
#include <cstring>

namespace ape {

// The frame textures of one movie (0xA8 bytes on the console; the decoder
// writes its planes into them).
struct FrameTextures {
    void* planes = nullptr;
};

namespace {

MovieDecoderFactory g_decoderFactory = nullptr;
int g_audioChannels = 2;
bool g_movieSystemReady = false;   // 0x00F66848
MovieFramePresenter g_framePresenter = nullptr;
// The display the movie is drawn on, in pixels (set up with the movie system).
float g_displayWidth = 1280.0f;
float g_displayHeight = 720.0f;

// Sound tracks of a movie file: music/effects 100-103 and the voice-over
// track numbered by language.
constexpr int32_t kTrackFrontMix = 100;
constexpr int32_t kTrackLfe = 101;
constexpr int32_t kTrackSurround = 102;
constexpr int32_t kTrackCentre = 103;
constexpr int32_t kFullLevel = 0x8000;

// @func 0x004D0C90 InitMovieSystem
// The movie system's shared state for the display size. The console also
// loads the YUV-to-RGB fragment programs and the quad's vertex data into GPU
// memory here; on the PC the frame presenter owns those, so only the display
// size the frame quads are placed in is kept.
bool InitMovieSystem(uint32_t displayWidth, uint32_t displayHeight)
{
    g_displayWidth = float(displayWidth);
    g_displayHeight = float(displayHeight);
    return true;
}

// @func 0x004D10C8 CreateFrameTextures
// The frame textures the decoder writes its planes into. The console makes
// one GPU texture per plane (Y, cR, cB, alpha) in its linear allocator; on
// the PC the decoder's own frame buffers are handed to the presenter.
bool CreateFrameTextures(FrameTextures* frames, MovieDecoder& decoder)
{
    frames->planes = decoder.FrameBuffers();
    return frames->planes != nullptr;
}

// Draws the frame textures as a quad with its top-left corner at pixel
// (x, y) of the display, the frame scaled by (sx, sy), with the movie's
// opacity; no depth test, culling or blending.
// @func 0x004D15C0 DrawFrame
void DrawFrame(float x, float y, float sx, float sy, float alpha, FrameTextures* frames, uint32_t width,
               uint32_t height)
{
    if (!g_framePresenter || !frames)
        return;
    MovieFrameQuad quad;
    quad.left = x / g_displayWidth * 2.0f - 1.0f;
    quad.top = y / g_displayHeight * 2.0f - 1.0f;
    quad.width = sx * 2.0f * float(width) / g_displayWidth;
    quad.height = sy * 2.0f * float(height) / g_displayHeight;
    quad.color[3] = alpha;
    quad.planes = frames->planes;
    quad.frameWidth = width;
    quad.frameHeight = height;
    g_framePresenter(quad);
}

// The console waits here until the GPU has finished reading the frame
// textures the decoder is about to overwrite (a fence of the frame set).
void WaitForFrameTextures(FrameTextures* frames)
{
    (void)frames;
}

} // namespace

void SetMovieDecoderFactory(MovieDecoderFactory factory)
{
    g_decoderFactory = factory;
}

void SetMovieAudioChannels(int channels)
{
    g_audioChannels = channels;
}

void SetMovieFramePresenter(MovieFramePresenter presenter)
{
    g_framePresenter = presenter;
}

// @func 0x004D2128 GuiMovieResource::~GuiMovieResource
// @func 0x004D2158 GuiMovieResource::~GuiMovieResource (deleting)
GuiMovieResource::~GuiMovieResource() = default;

// @func 0x004D245C GuiMovie::Create
GuiMovie* GuiMovie::Create(const char* path, int32_t voLanguage, int32_t volume)
{
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    if (!g_movieSystemReady) {
        if (!InitMovieSystem(display.width, display.height))
            return nullptr;
        g_movieSystemReady = true;
    }

    GuiMovie* movie = new GuiMovie();
    movie->frames = new FrameTextures();
    std::strncpy(movie->name, path, sizeof movie->name - 1);

    const char* devicePath = file::GetDevicePath(path);
    const int32_t tracks[5] = {voLanguage, kTrackFrontMix, kTrackLfe, kTrackSurround, kTrackCentre};
    if (g_decoderFactory)
        movie->decoder = g_decoderFactory(devicePath, tracks, 5);
    if (!movie->decoder) {
        (void)TempFormat("BINK ERROR: Unable to open the Bink file %s", devicePath);
        delete movie;
        return nullptr;
    }

    MovieDecoder& decoder = *movie->decoder;
    for (int32_t track : tracks)
        decoder.SetTrackVolume(track, volume);
    if (g_audioChannels > 2) {
        // Surround output: each track goes to its own speakers.
        const struct {
            int32_t track;
            int first, count;
        } routes[5] = {{kTrackFrontMix, 0, 2}, {voLanguage, 2, 1}, {kTrackLfe, 3, 1}, {kTrackSurround, 4, 4},
                       {kTrackCentre, 2, 1}};
        for (const auto& route : routes) {
            int32_t levels[8] = {};
            for (int i = 0; i < route.count; ++i)
                levels[route.first + i] = kFullLevel;
            decoder.SetTrackSpeakers(route.track, levels);
        }
    }
    CreateFrameTextures(movie->frames, decoder);
    movie->state = kPlaying;
    movie->width = decoder.Width();
    movie->height = decoder.Height();
    movie->SetPosition(0, 0);
    return movie;
}

// @func 0x004D22F4 GuiMovie::~GuiMovie
// @func 0x004D2354 GuiMovie::~GuiMovie (deleting)
GuiMovie::~GuiMovie()
{
    delete frames;
}

// @func 0x004D22B0 GuiMovie::Release
void GuiMovie::Release()
{
    if (DropRef())
        agl::ScheduleDestroy(this, &GuiMovie::Close);
}

// @func 0x004D23CC GuiMovie::Close
void GuiMovie::Close(void* object)
{
    auto* movie = static_cast<GuiMovie*>(object);
    movie->decoder.reset();
    movie->state = kClosed;
    if (movie->frames)
        movie->frames->planes = nullptr;
    delete movie;
}

// @func 0x004D21B4 GuiMovie::SetPosition
void GuiMovie::SetPosition(int32_t offsetX, int32_t offsetY)
{
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    const int32_t left = (int32_t(display.width) - int32_t(float(width) * scaleX)) / 2;
    const int32_t top = (int32_t(display.height) - int32_t(float(height) * scaleY)) / 2;
    x = std::max(left, 0) + offsetX;
    y = std::max(top, 0) + offsetY;
}

// @func 0x004D2268 GuiMovie::Frame
uint32_t GuiMovie::Frame() const
{
    return decoder ? decoder->CurrentFrame() : 0;
}

// @func 0x004D2284 GuiMovie::SetPaused
void GuiMovie::SetPaused(bool paused)
{
    if (decoder)
        decoder->SetPaused(paused);
}

// @func 0x004D28F8 GuiMovie::Draw
GuiMovie::State GuiMovie::Draw()
{
    if (!decoder) {
        state = kClosed;
        return state;
    }
    const float left = float(x);
    const float top = float(y);
    // NOTE: the console also turns off the GPU's wait for the vertical
    // blank here (cellGcmSetWaitFlip-type state).
    // A new frame is decoded when it is due, except while the second eye of
    // a stereo frame is drawn (that eye shows the same frame).
    if (!decoder->Wait() && agl::GetStereoMode() != agl::kAglStereo_Right) {
        WaitForFrameTextures(frames);
        decoder->DecodeFrame();
        while (decoder->ShouldSkip()) {
            decoder->NextFrame();
            decoder->DecodeFrame();
        }
        DrawFrame(left, top, scaleX, scaleY, 1.0f, frames, decoder->Width(), decoder->Height());
        if (decoder->CurrentFrame() == decoder->FrameCount()) {
            state = kFinished;
            return state;
        }
        decoder->NextFrame();
    } else {
        DrawFrame(left, top, scaleX, scaleY, 1.0f, frames, decoder->Width(), decoder->Height());
    }
    agl::InvalidateRenderState();
    return state;
}

} // namespace ape

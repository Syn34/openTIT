// openTIT - The sound library's output ring on an SDL audio device.
//
// The driver (snd::driver::Driver) renders into a ring of float blocks and
// watches how far the hardware has read it. SDL's callback is that hardware:
// it copies the ring out and moves the read position.
#if defined(OPENTIT_HAS_SDL)

#include "middleware/audio/SndDriver.h"
#include "middleware/bink/BinkSoundOutput.h"
#include "platform/Platform.h"
#include "platform/sdl/SdlBackends.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace plat::sdl {

namespace {

using snd::driver::OutputCoding;
using snd::driver::OutputRing;
using snd::driver::RingFormat;

constexpr int kSampleRate = 48000;
constexpr uint32_t kHardwareBlockFrames = 256;

class SdlRing final : public OutputRing {
public:
    explicit SdlRing(const RingFormat& format)
        : m_format(format), m_ringFrames(format.blocks * format.blockFrames)
    {
        SDL_AudioSpec wanted{};
        wanted.freq = kSampleRate;
        wanted.format = AUDIO_F32SYS;
        wanted.channels = uint8_t(format.channels);
        wanted.samples = kHardwareBlockFrames;
        wanted.callback = [](void* self, uint8_t* out, int bytes) {
            static_cast<SdlRing*>(self)->Play(reinterpret_cast<float*>(out), uint32_t(bytes));
        };
        wanted.userdata = this;
        // No changes allowed: SDL converts to whatever the device takes.
        m_device = SDL_OpenAudioDevice(nullptr, 0, &wanted, nullptr, 0);
        if (m_device != 0)
            SDL_PauseAudioDevice(m_device, 0);
    }
    ~SdlRing() override { CloseDevice(); }

    bool IsOpen() const { return m_device != 0; }
    uint64_t ReadPosition() override { return m_readFrame.load() / kHardwareBlockFrames; }
    void Close(bool /*closeSystem*/) override { CloseDevice(); }

private:
    void CloseDevice()
    {
        if (m_device != 0)
            SDL_CloseAudioDevice(m_device);   // waits for a running callback
        m_device = 0;
    }

    void Play(float* out, uint32_t bytes)
    {
        const uint32_t channels = m_format.channels;
        const uint32_t total = bytes / uint32_t(sizeof(float) * channels);
        uint32_t frames = total;
        uint32_t at = m_readFrame.load();
        while (frames != 0) {
            const uint32_t run = std::min(frames, m_ringFrames - at);
            float* source = m_format.buffer + size_t(at) * channels;
            const size_t samples = size_t(run) * channels;
            std::memcpy(out, source, samples * sizeof(float));
            // A block nobody renders again is silent instead of repeating.
            std::fill(source, source + samples, 0.0f);
            out += samples;
            frames -= run;
            at = (at + run) % m_ringFrames;
        }
        AddMovieSound(out - size_t(total) * channels, total);
        m_readFrame.store(at);
    }

    // The sound of movies does not pass through the sound library: it comes on top.
    void AddMovieSound(float* out, uint32_t frames)
    {
        int16_t movie[kHardwareBlockFrames * 2];
        for (uint32_t done = 0; done < frames;) {
            const uint32_t run = std::min(frames - done, kHardwareBlockFrames);
            const size_t played = bink::MixMovieSound(movie, run, kSampleRate);
            for (size_t i = 0; i < played; ++i) {
                float* frame = out + (done + i) * m_format.channels;
                for (int side = 0; side < 2; ++side)
                    frame[side] = std::clamp(frame[side] + float(movie[i * 2 + side]) / 32768.0f, -1.0f, 1.0f);
            }
            done += run;
        }
    }

    RingFormat m_format;
    uint32_t m_ringFrames;
    std::atomic<uint32_t> m_readFrame{ 0 };
    SDL_AudioDeviceID m_device = 0;
};

int32_t MaxChannels(OutputCoding coding)
{
    if (coding != OutputCoding::Pcm)
        return 0;
    SDL_AudioSpec spec{};
#if SDL_VERSION_ATLEAST(2, 24, 0)
    if (SDL_GetDefaultAudioInfo(nullptr, &spec, 0) != 0)
        return 2;
#endif
    return spec.channels >= 8 ? 8 : spec.channels >= 6 ? 6 : 2;
}

std::unique_ptr<OutputRing> OpenRing(const RingFormat& format)
{
    auto ring = std::make_unique<SdlRing>(format);
    if (ring->IsOpen())
        return ring;
    Log(LogLevel::Warning, "No sound output: %s\n", SDL_GetError());
    return nullptr;
}

} // namespace

void InstallAudio()
{
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        Log(LogLevel::Warning, "No sound output: %s\n", SDL_GetError());
        return;
    }
    snd::driver::g_outputDevice.maxChannels = MaxChannels;
    snd::driver::g_outputDevice.open = OpenRing;
}

void RemoveAudio()
{
    snd::driver::g_outputDevice = {};
}

} // namespace plat::sdl

#endif

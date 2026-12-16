// Boomrang output driver ("brbDriver" / "brbClient" threads) and audio output setup.
//
// The driver owns a ring of output blocks that the hardware plays in order. A periodic
// timer wakes the driver thread once per block period; it reads how far the hardware has
// got, renders every block that has become free through the render callback, and tells
// the optional client thread how many blocks were produced so the client can run its
// per-block update outside the time-critical thread.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>

namespace snd::driver {

// Hardware side of the output ring. On the PS3 this was the cellAudio port's read tag.
class OutputRing {
public:
    virtual ~OutputRing() = default;
    // Monotonic play position of the main / secondary ring, in hardware units.
    virtual uint64_t ReadPosition() = 0;
    virtual uint64_t SecondaryReadPosition() { return 0; }
    // Stop and release the ports (Shutdown). closeSystem: the driver brought the audio
    // system up itself and must take it down too.
    virtual void Close(bool closeSystem) { (void)closeSystem; }
};

enum BlockFlags : uint32_t {
    kFirstBlock = 1,  // first block rendered on this wake-up
    kLastBlock = 2,   // last block rendered on this wake-up
};

// Renders one block: interleaved float samples into `block` (and `secondary` when the
// driver has a second ring). streamTimeUs is the block's stream time, playTime the
// time-base value at which it is expected to be heard.
using RenderFn = void (*)(float* block, float* secondary, uint32_t channels,
                          uint64_t streamTimeUs, void* user, uint32_t flags,
                          uint64_t playTime);
// Per-block work on the client thread.
using ClientFn = void (*)(uint32_t channels, void* user);

class Driver {
public:
    // Configuration, set before Start.
    OutputRing* ring = nullptr;
    float* buffer = nullptr;           // ringBlocks blocks of blockSamples * channels floats
    float* secondary = nullptr;        // optional: ringBlocks blocks of 2 * channels floats
    uint32_t blockSamples = 256;
    uint32_t channels = 2;
    uint32_t leadBlocks = 2;           // blocks kept between the hardware and the writer
    uint32_t ringBlocks = 16;          // power of two
    double blockPeriodUs = 256.0 * 1e6 / 48000.0;
    float positionScale = 1.0f;        // hardware position -> block index
    uint64_t timeBaseHz = 79800000;    // play-time clock rate
    bool systemOwnedElsewhere = false; // the audio system was initialised by someone else

    ~Driver() { Shutdown(); }

    // Starts the timer-driven driver thread and, when `client` is set, the client thread.
    // 0, or -9 when a thread could not be started.
    int Start(RenderFn render, void* renderUser, ClientFn client, void* clientUser);
    // Stops both threads. Always 0.
    int Stop();
    // Stops, closes the output and forgets the configuration. Always 0.
    int Shutdown();

    bool Running() const { return running_; }
    double StreamTimeUs() const { return streamTimeUs_; }

private:
    void DriverLoop();
    void ClientLoop();
    bool PostBlocks(uint32_t count, uint64_t batchTimeUs);

    RenderFn render_ = nullptr;
    ClientFn client_ = nullptr;
    void* renderUser_ = nullptr;
    void* clientUser_ = nullptr;
    bool configured_ = false;
    bool running_ = false;
    double streamTimeUs_ = 0.0;

    std::thread driverThread_;
    std::thread clientThread_;
    std::mutex lock_;
    std::condition_variable wake_;
    struct BlockEvent {
        uint32_t count;
        uint64_t batchTimeUs;
    };
    std::deque<BlockEvent> events_;    // client queue, depth 4
    static constexpr size_t kClientQueueDepth = 4;
};

// ---- output setup ------------------------------------------------------------------------

enum class OutputCoding : uint8_t { Pcm, Ac3, Dts };

// The platform output device as the setup routine sees it.
struct OutputDevice {
    // Most channels the device can play at 48 kHz with this coding (0: unsupported).
    int32_t (*maxChannels)(OutputCoding coding) = nullptr;
    // Switches the device to this channel count and coding. false on failure.
    bool (*configure)(uint32_t channels, OutputCoding coding) = nullptr;
};
extern OutputDevice g_outputDevice;

enum OutputFlags : uint32_t {
    kOutputQuiet = 0x08,    // no banner in the log
    kOutputNoAc3 = 0x20,
    kOutputNoDts = 0x40,
};

// Picks the widest output the device offers (PCM, or AC3/DTS when they give more
// channels), configures it and returns the channel count. forcedChannels 2/6/8 skips
// detection and configuration and returns that count instead.
uint32_t ConfigureAudioOutput(bool quietOverride, uint32_t flags, int32_t forcedChannels);

}  // namespace snd::driver

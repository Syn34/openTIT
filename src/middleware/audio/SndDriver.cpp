// See SndDriver.h.
#include "middleware/audio/SndDriver.h"

#include "platform/Platform.h"

#include <chrono>
#include <cmath>

#include "middleware/audio/SndModules.h"

namespace snd::driver {

namespace {
uint64_t TimeBaseNow(uint64_t hz) {
    using namespace std::chrono;
    const auto ns = duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    return static_cast<uint64_t>(static_cast<double>(ns) * static_cast<double>(hz) / 1e9);
}
}  // namespace

// @func 0x007123B0 Driver::Start
int Driver::Start(RenderFn render, void* renderUser, ClientFn client, void* clientUser) {
    render_ = render;
    renderUser_ = renderUser;
    client_ = client;
    clientUser_ = clientUser;
    configured_ = true;
    running_ = true;
    try {
        driverThread_ = std::thread(&Driver::DriverLoop, this);   // "brbDriver"
        if (client_) clientThread_ = std::thread(&Driver::ClientLoop, this);  // "brbClient"
    } catch (...) {
        Stop();
        return -9;
    }
    return 0;
}

namespace {
// Stand-in for the audio hardware when no device ring is attached: the play position
// advances with the wall clock in 256-frame blocks at 48 kHz.
class ClockRing : public OutputRing {
public:
    explicit ClockRing(uint32_t hardwareBlocks) : blocks_(hardwareBlocks) {}
    uint64_t ReadPosition() override {
        const auto elapsed = std::chrono::steady_clock::now() - start_;
        const double seconds = std::chrono::duration<double>(elapsed).count();
        return static_cast<uint64_t>(seconds * 48000.0 / 256.0) % blocks_;
    }
private:
    uint32_t blocks_;
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};
constexpr uint32_t kHardwareBlockFrames = 256;
constexpr uint32_t kSampleRate = 48000;

uint32_t NearestPowerOfTwo(uint32_t v) {
    uint32_t p = 1;
    while (p && p <= v) p <<= 1;    // first power above v
    if (p - v > (p >> 2)) p >>= 1;  // closer to the one below
    return p;
}
}  // namespace

// @func 0x00711F10 Driver::Initialize
int Driver::Initialize(DriverSettings& settings) {
    // NOTE: the console loads the audio system module here.
    const uint32_t available = ConfigureAudioOutput(settings.flags_1C & 1, settings.flags_1C, settings.forcedChannels_4);
    if (available == 0) mod::BrbLog(2, "brbDriver_Initialize(): YOUR RECEIVER MIGHT CURRENTLY BE OFF!");
    if (settings.channels_0 < 2) {
        mod::BrbLog(1, "brbDriver_Initialize() INSUFFICIENT NUM CHANNELS ( %d )!.", settings.channels_0);
        return -1;
    }
    if (available != 0 && settings.channels_0 > available) {
        mod::BrbLog(2, "brbDriver_Initialize(): NUM CHANNELS ( %d ) CLAMPED TO %d.", settings.channels_0, available);
        settings.channels_0 = available;
    }
    if (settings.sampleRate_10 != kSampleRate) {
        mod::BrbLog(2, "brbDriver_Initialize(): HARD CODED SAMPLERATE ( %d Hz ).", kSampleRate);
        settings.sampleRate_10 = kSampleRate;
    }
    uint32_t frames = settings.blockFrames_C;
    if ((frames & (0u - frames)) != frames) frames = NearestPowerOfTwo(frames);
    frames = frames < 128 ? 128 : (frames > 512 ? 512 : frames);
    settings.blockFrames_C = frames;

    // The hardware ring: 8 blocks of 256 frames, or 32 when the latency would not fit.
    const float hwPerBlock = static_cast<float>(frames) / kHardwareBlockFrames;
    const uint32_t hwBlocks =
        static_cast<uint32_t>(static_cast<float>(settings.latencyBlocks_8) * hwPerBlock) > 8 ? 32 : 8;
    ringBlocks = static_cast<uint32_t>(static_cast<float>(hwBlocks) / hwPerBlock);
    blockSamples = frames;
    channels = settings.channels_0;
    leadBlocks = settings.latencyBlocks_8 < 1 ? 1 : settings.latencyBlocks_8;
    if (leadBlocks > ringBlocks - 1) leadBlocks = ringBlocks - 1;
    blockPeriodUs = static_cast<double>(frames) * 1e6 / static_cast<double>(settings.sampleRate_10);
    positionScale = 1.0f / hwPerBlock;

    if (!buffer) {
        ownedBuffer_.assign(size_t(ringBlocks) * blockSamples * channels, 0.0f);
        buffer = ownedBuffer_.data();
    }
    if (!ring) {
        if (g_outputDevice.open) ownedRing_ = g_outputDevice.open({buffer, ringBlocks, blockSamples, channels, hwBlocks});
        if (!ownedRing_) ownedRing_ = std::make_unique<ClockRing>(hwBlocks);
        ring = ownedRing_.get();
    }
    return 0;
}

// @func 0x007125E4 Driver::Stop
int Driver::Stop() {
    if (!running_) return 0;
    {
        std::lock_guard<std::mutex> guard(lock_);
        configured_ = false;
        running_ = false;
    }
    wake_.notify_all();
    if (driverThread_.joinable()) driverThread_.join();
    if (clientThread_.joinable()) clientThread_.join();
    events_.clear();
    return 0;
}

// @func 0x00712720 Driver::Shutdown
int Driver::Shutdown() {
    Stop();
    if (ring) ring->Close(!systemOwnedElsewhere);
    systemOwnedElsewhere = false;
    ring = nullptr;
    buffer = nullptr;
    ownedRing_.reset();
    ownedBuffer_.clear();
    secondary = nullptr;
    render_ = nullptr;
    client_ = nullptr;
    renderUser_ = clientUser_ = nullptr;
    streamTimeUs_ = 0.0;
    return 0;
}

bool Driver::PostBlocks(uint32_t count, uint64_t batchTimeUs) {
    {
        std::lock_guard<std::mutex> guard(lock_);
        if (events_.size() >= kClientQueueDepth) return false;
        events_.push_back({count, batchTimeUs});
    }
    wake_.notify_all();
    return true;
}

// Driver thread: once per block period, render every ring block the hardware has freed.
// @func 0x00712930 Driver::DriverLoop
void Driver::DriverLoop() {
    plat::RaiseThreadPriority();
    streamTimeUs_ = 0.0;
    const uint32_t mask = ringBlocks - 1;
    const uint32_t blockFloats = blockSamples * channels;
    // Blocks rendered now are heard leadBlocks periods from now.
    const uint64_t leadTicks =
        static_cast<uint64_t>(leadBlocks * blockPeriodUs * static_cast<double>(timeBaseHz) / 1e6);
    const auto period = std::chrono::duration<double, std::micro>(blockPeriodUs);

    bool primed = false;
    uint32_t next = 0, nextSecondary = 0;
    auto tick = std::chrono::steady_clock::now();
    for (;;) {
        tick += std::chrono::duration_cast<std::chrono::steady_clock::duration>(period);
        {
            std::unique_lock<std::mutex> guard(lock_);
            wake_.wait_until(guard, tick, [this] { return !running_; });
            if (!running_) break;
        }

        auto toBlock = [this](uint64_t pos) {
            return static_cast<uint32_t>(std::floor(static_cast<float>(pos) * positionScale));
        };
        const uint32_t hw = toBlock(ring->ReadPosition());
        if (!primed) {
            const uint32_t hwSecondary = secondary ? toBlock(ring->SecondaryReadPosition()) : 0;
            next = (hw + leadBlocks) & mask;
            nextSecondary = (hwSecondary + leadBlocks) & mask;
            primed = true;
        }

        uint32_t count = hw > next ? hw - next : ringBlocks - next + hw;
        if (count >= ringBlocks) count = 0;
        const uint64_t batchTime = static_cast<uint64_t>(streamTimeUs_);

        for (uint32_t i = 0; i < count; ++i) {
            uint32_t flags = (i == 0 ? kFirstBlock : 0) | (i + 1 == count ? kLastBlock : 0);
            float* block = buffer + size_t(next) * blockFloats;
            float* second = secondary ? secondary + size_t(nextSecondary) * channels * 2 : nullptr;
            render_(block, second, channels, static_cast<uint64_t>(streamTimeUs_), renderUser_,
                    flags, TimeBaseNow(timeBaseHz) + leadTicks);
            streamTimeUs_ += blockPeriodUs;
            next = (next + 1) & mask;
            nextSecondary = (nextSecondary + 1) & mask;
        }

        if (client_ && count != 0 && !PostBlocks(count, batchTime))
            mod::BrbLog(2, "BRB DRIVER: ! EVENT QUEUE FULL -> CLIENT THREAD FALLING BEHIND !");
    }
}

// Client thread: runs the client callback once per block the driver reported.
// @func 0x00712D4C Driver::ClientLoop
void Driver::ClientLoop() {
    plat::RaiseThreadPriority();
    for (;;) {
        BlockEvent event;
        {
            std::unique_lock<std::mutex> guard(lock_);
            wake_.wait(guard, [this] { return !running_ || !events_.empty(); });
            if (!running_) break;
            event = events_.front();
            events_.pop_front();
        }
        for (uint32_t i = 0; i < event.count; ++i) client_(blockSamples, clientUser_);
    }
}

// ---- output setup ------------------------------------------------------------------------

OutputDevice g_outputDevice;

namespace {
int32_t MaxChannels(OutputCoding coding) {
    if (g_outputDevice.maxChannels) return g_outputDevice.maxChannels(coding);
    return coding == OutputCoding::Pcm ? 2 : 0;  // NOTE: port default, plain stereo PCM
}
const char* CodingName(OutputCoding coding) {
    switch (coding) {
        case OutputCoding::Dts: return "DTS";
        case OutputCoding::Ac3: return "AC3";
        default: return "PCM";
    }
}
constexpr const char* kStars = "*******************************************************************";
}  // namespace

// @func 0x00711C60 ConfigureAudioOutput
uint32_t ConfigureAudioOutput(bool quietOverride, uint32_t flags, int32_t forcedChannels) {
    const int32_t pcm = MaxChannels(OutputCoding::Pcm);
    const int32_t ac3 = (flags & kOutputNoAc3) ? 0 : MaxChannels(OutputCoding::Ac3);
    const int32_t dts = (flags & kOutputNoDts) ? 0 : MaxChannels(OutputCoding::Dts);

    // Encoded output only when it carries more channels than plain PCM; AC3 wins ties.
    OutputCoding coding = OutputCoding::Pcm;
    int32_t detected = pcm;
    if (ac3 > pcm || dts > pcm) {
        coding = ac3 > dts ? OutputCoding::Ac3 : OutputCoding::Dts;
        detected = ac3 > dts ? ac3 : dts;
    }

    int32_t channels = detected;
    const bool forced = forcedChannels == 2 || forcedChannels == 6 || forcedChannels == 8;
    if (forced) {
        channels = forcedChannels;
    } else if (g_outputDevice.configure &&
               !g_outputDevice.configure(static_cast<uint32_t>(channels), coding)) {
        mod::BrbLog(3, "cellAudioOutConfigure() FAILED!");
    }

    if (!(flags & kOutputQuiet)) {
        mod::BrbLog(3, kStars);
        if (forced && !quietOverride)
            mod::BrbLog(3, "Maximum detected channel count (%d) overridden to %d!", detected, channels);
        else
            mod::BrbLog(3, "Audio output: %d channels of %s @ 48kHz sample rate", channels,
                        CodingName(coding));
        mod::BrbLog(3, kStars);
    }
    return static_cast<uint32_t>(channels);
}

}  // namespace snd::driver

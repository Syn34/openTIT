// See SndDriver.h.
#include "middleware/audio/SndDriver.h"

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
    for (;;) {
        BlockEvent event;
        {
            std::unique_lock<std::mutex> guard(lock_);
            wake_.wait(guard, [this] { return !running_ || !events_.empty(); });
            if (!running_) break;
            event = events_.front();
            events_.pop_front();
        }
        for (uint32_t i = 0; i < event.count; ++i) client_(channels, clientUser_);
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

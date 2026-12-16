#include "middleware/audio/SndRackProcs.h"

#include <algorithm>

#include "middleware/audio/SndBrb.h"

namespace snd::brb {
namespace {

RackOutputSink g_outputSink = nullptr;

// Adds `in` into `out`, remapping channels: matching channels copy straight across, a mono
// input feeds every output channel, extra input channels fold onto the last output channel.
void MixBus(const RackJob::Bus& in, RackJob::Bus& out, float gain) {
    if (!in.samples || !out.samples || !in.channels || !out.channels) return;
    const uint32_t frames = std::min(in.frames, out.frames);
    for (uint32_t f = 0; f < frames; ++f) {
        const float* src = in.samples + f * in.channels;
        float* dst = out.samples + f * out.channels;
        if (in.channels == 1) {
            for (uint32_t c = 0; c < out.channels; ++c) dst[c] += src[0] * gain;
        } else {
            for (uint32_t c = 0; c < in.channels; ++c)
                dst[std::min(c, out.channels - 1)] += src[c] * gain;
        }
    }
}

void ClearBus(RackJob::Bus& bus) {
    if (bus.samples) std::fill(bus.samples, bus.samples + bus.channels * bus.frames, 0.0f);
}

}  // namespace

void SetRackOutputSink(RackOutputSink sink) { g_outputSink = sink; }

// Submix / premaster group: the input bus (already the sum of the child voices) goes to the
// main output bus. NOTE: the per-send gains live in parameter modules whose layout is only
// known to the SPU code; sends 2..4 (aux) are left silent and the main send is unity.
void SubmixProc(RackJob& job, uint32_t packet, uint32_t) {
    if (packet != 0) return;
    ClearBus(job.buses[1]);
    MixBus(job.buses[0], job.buses[1], 1.0f);
    for (int i = 2; i < 5; ++i) ClearBus(job.buses[i]);
}

// Aux sink: accumulates the aux send into its return bus.
void AuxSinkProc(RackJob& job, uint32_t, uint32_t) {
    MixBus(job.buses[0], job.buses[1], 1.0f);
}

// Master (standard / headset): input to output with a hard limiter at full scale.
// NOTE: the original runs a compressor/EQ chain (FRS compressor tunables); not reproduced.
void MasterProc(RackJob& job, uint32_t packet, uint32_t) {
    if (packet != 0) return;
    RackJob::Bus& out = job.buses[1];
    ClearBus(out);
    MixBus(job.buses[0], out, 1.0f);
    if (out.samples)
        for (uint32_t i = 0; i < out.channels * out.frames; ++i)
            out.samples[i] = std::clamp(out.samples[i], -1.0f, 1.0f);
}

// Output primary / secondary: hands the final mix to the driver.
void OutputProc(RackJob& job, uint32_t packet, uint32_t) {
    if (packet != 0 || !g_outputSink) return;
    const RackJob::Bus& in = job.buses[0];
    if (!in.samples) return;
    const bool secondary = job.cls && job.cls->sid_220 == kSidOutputSecondary;
    g_outputSink(secondary, in.samples, in.channels, in.frames);
}

void RegisterBuiltInRackProcs() {
    RegisterNativeRackProc(kSidSubmixFat, SubmixProc);
    RegisterNativeRackProc(kSidPremasterGroupSubmix, SubmixProc);
    RegisterNativeRackProc(kSidAuxSinkMono, AuxSinkProc);
    RegisterNativeRackProc(kSidMasterStandard, MasterProc);
    RegisterNativeRackProc(kSidMasterHeadset, MasterProc);
    RegisterNativeRackProc(kSidOutputPrimary, OutputProc);
    RegisterNativeRackProc(kSidOutputSecondary, OutputProc);
}

}  // namespace snd::brb

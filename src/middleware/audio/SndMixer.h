// The Boomrang mixer on the CPU: what the SPU procedures of the plugin classes did. Once
// per output block every voice of every rack unit takes its pending commands and renders:
// samplers decode, shape, filter and pan their sound into the voices they are connected to;
// aux buses, reverbs, submixes and the master pass their input on; the output voice writes
// the driver's block.
//
// The procedures' code is not part of the PPU executable. Their parameters, defaults and
// routing are the library's own; the signal processing is written for the port. NOTE: the
// filter, envelope and reverb curves are therefore close to the console, not bit exact.
#pragma once

#include <cstdint>

namespace snd::r16 { struct BrbSource; }

namespace snd::mix {

// One output block. Buses that carry speakers hold eight samples per frame, one per output
// slot (see SndSpeakers.h: centre, front left, side left, back left, back right, side right,
// front right, LFE).
struct Block {
    uint32_t frames = 0;
    float* output = nullptr;        // the driver's block, interleaved
    uint32_t outputChannels = 0;    // 2, 6 or 8
};

// Runs the voices of one rack unit for the block.
void RenderUnit(r16::BrbSource& unit, const Block& block);
// Frees what the mixer keeps for the unit's voices (the unit is about to go).
void ReleaseUnit(r16::BrbSource& unit);

}  // namespace snd::mix

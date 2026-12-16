// SCREAM grain interpreter handlers (src/common/grains.cpp). A sound is a list of 8-byte
// grains; each handler executes one grain for a sound instance and returns the delay in
// ticks before the next grain (0 = continue now, -1 = stop the sound).
// Grain data bytes: [0] opcode-specific, [1..3] arguments. Register operands are signed:
// 0..3 address the instance's local registers, -1..-64 the global registers.
// With grain tracing on, every handler logs "<tick>: handle <h>, grain <i>: <name>".
#pragma once

#include <cstdint>

#include "middleware/audio/SndBank.h"

namespace snd::hand { struct SoundInstance; }
namespace snd::valloc { struct StreamPlayParams; }

namespace snd::grain {

using Instance = hand::SoundInstance;

enum GrainType : uint8_t {
    kLoopStart = 0x15,
    kLoopEnd = 0x16,
    kMarker = 0x23,
};

// Fills the MultiStream play request for the stream sound a Stream grain names.
void BuildStreamPlayParams(Instance* s, const GrainList* list, const uint8_t* grain, valloc::StreamPlayParams* out);
int32_t Stream(Instance* s, const GrainList* list, uint8_t* data);
int32_t XrefNum(Instance* s, const GrainList* list, uint8_t* data);
int32_t Null(Instance* s, const GrainList* list, uint8_t* data);
int32_t Plugin(Instance* s, const GrainList* list, uint8_t* data);
int32_t KeyOffVoices(Instance* s, const GrainList* list, uint8_t* data);
int32_t SilenceVoices(Instance* s, const GrainList* list, uint8_t* data);
int32_t LoopStart(Instance* s, const GrainList* list, uint8_t* data);
int32_t LoopEnd(Instance* s, const GrainList* list, uint8_t* data);
int32_t LoopContinue(Instance* s, const GrainList* list, uint8_t* data);
int32_t StopSound(Instance* s, const GrainList* list, uint8_t* data);
int32_t RandomDelay(Instance* s, const GrainList* list, uint8_t* data);
int32_t SetRegister(Instance* s, const GrainList* list, uint8_t* data);
int32_t SetRegisterRandom(Instance* s, const GrainList* list, uint8_t* data);
int32_t IncrementRegister(Instance* s, const GrainList* list, uint8_t* data);
int32_t DecrementRegister(Instance* s, const GrainList* list, uint8_t* data);
int32_t TestRegister(Instance* s, const GrainList* list, uint8_t* data);
int32_t Marker(Instance* s, const GrainList* list, uint8_t* data);
int32_t GotoMarker(Instance* s, const GrainList* list, uint8_t* data);
int32_t GotoRandomMarker(Instance* s, const GrainList* list, uint8_t* data);
int32_t Delay(Instance* s, const GrainList* list, uint8_t* data);
int32_t WaitForVoices(Instance* s, const GrainList* list, uint8_t* data);
int32_t AddRegister(Instance* s, const GrainList* list, uint8_t* data);
int32_t OnStopMarker(Instance* s, const GrainList* list, uint8_t* data);
int32_t CopyRegister(Instance* s, const GrainList* list, uint8_t* data);
int32_t RandomPitchbend(Instance* s, const GrainList* list, uint8_t* data);
int32_t SetPitchbend(Instance* s, const GrainList* list, uint8_t* data);
int32_t AddPitchbend(Instance* s, const GrainList* list, uint8_t* data);
int32_t RandomPlay(Instance* s, const GrainList* list, uint8_t* data);
int32_t PlayCycle(Instance* s, const GrainList* list, uint8_t* data);
int32_t StreamMultiTrackVolumes(Instance* s, const GrainList* list, uint8_t* data);
int32_t Reverb(Instance* s, const GrainList* list, uint8_t* data);
int32_t BranchToChildSound(Instance* s, const GrainList* list, uint8_t* data);
int32_t Ducker(Instance* s, const GrainList* list, uint8_t* data);
int32_t StopChildSound(Instance* s, const GrainList* list, uint8_t* data);

// Runs the instance's current grain (dispatching on its opcode) and steps to the next one.
// True when the sound is finished.
bool ExecuteGrain(Instance* s);
// Synth tick of a block sound: runs its grains as their delays expire; true when finished.
bool TickBlockSound(Instance* s);
extern int32_t g_grainFastForward;        // 0x011D6098
extern int32_t g_grainFastForwardBudget;  // 0x011D609C

// Goto Marker jumps taken this tick (cleared by the tick driver); more than 8 defers.
extern int32_t g_gotoJumpsThisTick;  // 0x011D70A0

}  // namespace snd::grain

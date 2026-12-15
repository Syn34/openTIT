// Sony audio (989snd sndhand.cpp / blocksnd.cpp / MultiStream) functions ported in round 26.
#pragma once

#include <cstdint>

#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndHandles.h"

namespace snd::r26 {

// Stop handler of block sounds (handle type 5). Without `force` the sound jumps to its
// on-stop marker grain when it has one (the wait before the following grain is armed);
// otherwise the grain program ends. Returns true when the instance is completely finished
// (no grain running, no children and no voices left).
bool StopBlockSound(hand::SoundInstance* instance, int32_t force);

// Takes an instance off the active list and frees it: its handle becomes inactive, its
// attachments are released, its group count drops and it leaves its parent's family. With
// `withChildren` the children are released first; otherwise they move up to the parent.
// Releasing a root that still has children always releases them (and reports cause 0x78).
void ReleaseInstance(hand::SoundInstance* instance, int32_t withChildren);

// Stops an instance. `stopChildren` also stops the whole child tree first; `silence`
// cuts voices immediately instead of keying them off; `fromParent` marks a stop that
// came through a parent sound (instance flag 0x20). An instance whose type handler asks
// for it (or a forced stop) is silenced, has its LFOs stopped and is released.
void StopInstance(hand::SoundInstance* instance, int32_t stopChildren, int32_t silence, int32_t fromParent);

// Stops every active instance playing `sound`.
void StopAllInstancesOfSound(const void* sound, int32_t silence, int32_t fromParent);
// Detaches the parent's child playing `sound` and stops it; true when one was found.
bool StopChildPlaying(hand::SoundInstance* parent, const void* sound);
// Asks each registered handler type whether its active instances have finished and stops
// those that have.
void StopFinishedInstances();
// Chain of countdown records fired when an instance finishes. A record that is not busy
// (flags bit 31 clear) counts down (kind 1) and runs its callback when the count reaches
// zero; the chain is walked from its tail. Returns the callback's result (1 = handled).
struct CountdownRecord {
    uint32_t flags_0;
    int32_t count_4;
    int32_t kind_8;
    CountdownRecord* next_C;
    int32_t (*fire_10)(CountdownRecord* record, hand::SoundInstance* instance);
};
int32_t FireCountdownChain(CountdownRecord* record, hand::SoundInstance* instance);

// Works out where a sample's loop starts and trims the sample header/trailer for the
// voice: `data`/`size` describe the sample data, *loopStart receives the loop address (or
// a flag for the third format) and 0 for no loop. `fromHeader` takes the loop from the
// data's own header/trailer; otherwise `loop` loops the whole sample.
// Formats: 0x80000000 PCM with a 16-byte header {loop start, length} in samples,
// 0x80000001 VAG ADPCM (16-byte blocks; a trailer block 0xFFFFFFFF carries the loop
// sample), 0x80000002 a format that only reports whether it loops.
void ResolveSampleLoop(bool fromHeader, bool loop, uint32_t format, uint8_t** data, uint32_t* size, uintptr_t* loopStart);

// Angle (radians) of a pan position: plain values are degrees clockwise (converted to
// 2pi - deg); codes with bit 31 name a speaker of the current output routing (1 front
// left?, 2..6 the routing's channels, 9 / 10 halfway between a speaker pair, except in
// routings 1 and 11). NOTE: the channel naming of the codes is a guess.
extern uint32_t g_currentPanRouting;  // NOTE: 0x00F8E88C
float PanPositionAngle(uint32_t code);

// Public API: stops the sound and its children. Returns the handle when it named a live
// sound, else 0.
uint32_t StopSoundHandle(uint32_t handle, int32_t silence);

}  // namespace snd::r26

// ---- MultiStream file parsing (snd_stream_threading.cpp / snd_stream_parsing.cpp) ----
namespace snd::r13 { struct StreamDesc; struct Stream; }
namespace snd::r26 {

// Parse-thread statistics (NOTE: synth state 0x00F8E958 +0x0C / +0x10 / +0x5C) and the
// stream init flags (+0x88; bit 3 = SND_SS_INIT_NO_MULTISTREAMS).
extern uint32_t g_streamFileOpens;
extern uint32_t g_streamFileCloses;
extern uint32_t g_midiBufferAllocs;
extern uint32_t g_streamInitFlags;
constexpr uint32_t kInitNoMultiStreams = 0x8;

// Queue of files waiting to be parsed (NOTE: synth state +0xBC ring, +0xCC slots). Clients
// queue at the ring's "read" cursor; the parse thread consumes at its "write" cursor.
constexpr int kParseQueueSlots = 16;  // NOTE: capacity set at init; 16 is an upper bound
extern ms::RingIndex g_parseQueue;
extern r13::StreamDesc* g_parseQueueSlots[kParseQueueSlots];

// Shuts MultiStream down: stops every root stream sound, waits until each has finished
// its I/O, unregisters the stream handler type, stops the stream threads, frees the
// stream memory block and clears the pools. -1 when MultiStream was not initialised.
extern hand::HandlerType g_streamHandlerType;  // NOTE: 0x00F8EBE0
extern void* g_streamMemory;                   // NOTE: synth state +0 (aligned block)
extern uint32_t g_streamMemoryFrees;           // NOTE: synth state +0x50
extern int32_t g_streamPendingFlag;            // NOTE: 0x00F8DB44
int32_t StreamShutdown();

// Reads the header of the stream file (RIFF/WAVE, VPK, XVAG, VAG ...) into the description;
// non-zero when the file was recognised and parsed.
int32_t ParseStreamHeader(r13::StreamDesc* desc, uint32_t ownerHandle);
// Loads the MIDI file that goes with a stream (same path, extension "mid") into the
// description's MIDI buffer. 0, or -0x67 open / -0x6A seek or read / -0x74 too large.
int32_t LoadMidiFile(r13::StreamDesc* desc);
// Opens a stream file, parses and validates its header, seeks to the data start and hints
// the file layer about the data rate; a MIDI stream also gets its MIDI file loaded. Marks
// the description valid and returns 0, or a negative SND error (the file is closed then).
int32_t OpenStreamFile(r13::StreamDesc* desc, int64_t startOffset, uint32_t ownerHandle);
// Grows a stream's handler tree to `subStreams` x `bitStreams` handlers for a file with
// more streams than the current one; negative on failure.
// Runs the stream's pending synced action (unpause or stop of a sound) once the MIDI
// player reaches the requested boundary.
void ApplyMidiSyncedAction(r13::Stream* stream);
int32_t AddSubStreams(void* subStreamSet, r13::Stream* stream, uint8_t subStreams, uint8_t bitStreams, int32_t depth);

}  // namespace snd::r26

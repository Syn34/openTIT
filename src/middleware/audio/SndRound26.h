// Sony audio (989snd sndhand.cpp / blocksnd.cpp / MultiStream) functions ported in round 26.
#pragma once

#include <cstdint>

#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndFile.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndRound13.h"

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
// Synth tick base (NOTE: 0x00F8E5F0): a group is ticked when `ticks` reaches this over
// (group pitch x 240).
extern uint32_t g_tickBase;
// Synth tick of every active instance: recounts the per-group non-ducking instances (flag
// bit 0), runs each due instance's tick (block sounds run their grains unless paused or
// their bank is held; other handler types their tick hook) and stops finished instances;
// unfinished, unpaused ones advance their countdown chain.
void TickInstances(uint32_t ticks);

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
namespace snd::r13 { struct StreamDesc; struct Stream; struct StreamHandler; struct StreamParams; }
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
constexpr int kParseQueueSlots = 64;  // capacity set by StreamInitialize
extern ms::RingIndex g_parseQueue;
extern r13::StreamDesc* g_parseQueueSlots[kParseQueueSlots];

// Shuts MultiStream down: stops every root stream sound, waits until each has finished
// its I/O, unregisters the stream handler type, stops the stream threads, frees the
// stream memory block and clears the pools. -1 when MultiStream was not initialised.
extern hand::HandlerType g_streamHandlerType;  // NOTE: 0x00F8EBE0
extern void* g_streamMemory;                   // NOTE: synth state +0 (aligned block)
extern uint32_t g_streamMemoryFrees;           // NOTE: synth state +0x50
// MultiStream's entry points as the SCREAM grain handlers reach them (pointer at 0x00F8DB44,
// null while MultiStream is not running). NOTE: only the slots used so far are named.
}  // namespace snd::r26
namespace snd::valloc { struct StreamPlayParams; }
namespace snd::r26 {
using MidiSyncPosition = midi::MidiClock;  // MIDI player a Wait For Sync Event grain follows
struct StreamPlugin {
    // Stream grain: starts a child stream sound; its handle, or 0.
    uint32_t (*startStream_0)(valloc::StreamPlayParams* playParams);
    void* slots_4[2];
    // Number of tracks of a stream (and its track info); zero when it has none.
    int32_t (*getTracks_C)(void* stream, void* trackInfo, uint32_t* trackCount);
    // Sets per-track volumes (count-prefixed 0..1 levels), pans and flags.
    void (*setTrackVolumes_10)(void* stream, const void* volumes, uint32_t trackCount, const float* pans,
                               const int32_t* flags);
    const MidiSyncPosition* (*syncPlayer_14)();     // player that Wait For Sync Event follows
};
extern const StreamPlugin* g_streamPlugin;
int32_t StreamShutdown();

// SndStreamInitialize configuration (0x28 bytes; size_0 must be 0x28). The thread fields
// are the ones StartStreamThreads reads.
struct StreamSystemConfig {
    uint32_t size_0;
    int32_t threadPriority_4;
    int32_t threadCore_8;
    uint32_t midiBufferCount_C;   // 0: no MIDI buffers
    uint32_t midiBufferSize_10;   // 0 selects 2 KB
    uint32_t flags_14;            // 4: short file records, 8: SND_SS_INIT_NO_MULTISTREAMS
    uint32_t fileRecordCount_18;  // client file records (StreamDesc-like) to reserve
    uint32_t buffersPerStream_1C; // 0 selects 8; 1 and > 16 are invalid
    uint32_t stackSize_20;
    uint32_t extraStreams_24;     // extra streams for stealing (at most streamCount)
};
// SndStreamInitialize: sets MultiStream up for `streamCount` concurrent stream sounds with
// `bufferSize` bytes of read buffer each. One block holds the channel records (streamCount
// + extra), the channel pairs, the handlers, the read buffers, the file records and the MIDI
// buffers. Starts the stream threads, registers the stream handler type and plugs the
// stream grain entry points into the synth. 0, -3 (out of memory / too many handlers), -4
// (threads failed), -5 (already running) or -7 (bad parameters).
int32_t StreamInitialize(uint32_t streamCount, uint32_t bufferSize, const StreamSystemConfig* config);
extern uint8_t* g_streamFileRecords;      // NOTE: synth state +0xB8
extern uint32_t g_streamFileRecordSize;   // NOTE: synth state +0xB0 (0x298, or 0x198 with flag 4)
extern uint32_t g_streamFileRecordCount;  // NOTE: synth state +0xB4

// Reads the header of the stream file (RIFF/WAVE, VPK, XVAG, VAG ...) into the description;
// non-zero when the file was recognised and parsed.
int32_t ParseStreamHeader(r13::StreamDesc* desc, uint32_t ownerHandle);
// Format parsers behind ParseStreamHeader. `chunkBytes` bounds the RIFF chunk walk.
int32_t ParseWaveFile(r13::StreamDesc* desc, uint64_t chunkBytes);
int32_t ParseXvagFile(r13::StreamDesc* desc, uint32_t ownerHandle);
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
// Starts the queued stream sound at its boundary (see Stream::transition fields).
void RunQueuedTransition(r13::Stream* stream, bool onMidiEvent);
// A client's file token (SndFileParams): the file to stream and how to open it.
struct FileToken {
    const char* path_0;
    const file::FileInterface* fileOps_4;  // null = the current file interface
    uint32_t flags_8;                      // low byte -> StreamDesc::flags_10
    uint32_t field_C;                      // -> StreamDesc::field_2CC
    uint32_t pad_10[2];
    float timeOffset_18;                   // seconds -> StreamDesc::timeOffset_2D8
    int32_t context_1C;                    // client context, reported with the parse result
};
// Explicit start position of a queued file (overrides the token's).
struct StreamTiming {
    uint32_t field_0;
    float timeOffset_4;
};
// Sets the sub-stream record `desc` of the handler's stream up for a file and hands it to
// the parse thread; or, given an already parsed `source`, copies its description (and a
// private copy of its MIDI buffer) and reopens the stream. `advance` first claims the
// sub-stream slot. 0, or -1 (parse thread dead, queue full, out of MIDI buffers).
int32_t QueueStreamFile(r13::StreamHandler* handler, const FileToken* token, const StreamTiming* timing,
                        const r13::StreamDesc* source, r13::StreamDesc* desc, bool advance);
// SndStartParams of a stream sound: the stream part, then the sound parameters (+0xD4).
struct StreamStartParams {
    r13::StreamParams stream;
    hand::SoundParams sound;
};
// Starts a stream sound: takes a stream for `params`, sets up its first sub-stream for the
// file (`token`, or the already parsed `source`, see QueueStreamFile), applies the sound
// and per-channel parameters and activates it (paused when start flag 1 is set). Returns
// the sound handle, or 0 (bad parameters, no stream free, the file could not be queued).
uint32_t StartStream(const FileToken* token, const StreamTiming* timing, const StreamStartParams* params,
                     uint32_t userData, const r13::StreamDesc* source);
// SndStreamExPlayFile: starts a stream sound for a file token. The sound handle, or 0.
uint32_t StreamPlayFile(const FileToken* token, const StreamStartParams* params, uint32_t userData);
// SndSyncParams: when a queued stream sound takes over (see Stream::transition*).
struct StreamSyncParams {
    uint32_t flags_0;    // bit 0: start at once, bit 1: start (not stop) on a stop event
    int32_t unit_4;      // 0..4
    uint32_t period_8;   // 0 = 1
};
// SndStreamExQueueTransition: starts `token` paused as the next sound of the stream sound
// `handle` (replacing a sound queued before), with the given sync and fades (mode, fade in
// in/out times and levels); without a live stream it starts at once when
// sync flag 1 is set. The new sound's handle, or 0.
struct StreamFadeParams {
    uint32_t mode_0;  // 1: fade the old sound out, 2: stop it
    float fadeInTime_4, fadeInLevel_8, fadeOutTime_C, fadeOutLevel_10;
};
uint32_t StreamQueueTransition(uint32_t handle, const StreamSyncParams* sync, const StreamFadeParams* fades,
                               const FileToken* token, const StreamStartParams* params);
// SndStreamExQueueFile: queues a file to play after the current one on the stream sound
// `handle` (at most `maxQueued` waiting; a parsed `source` must match the stream's
// format). Without a live stream, `params` (if given) starts a new sound instead. The
// handle in use, or 0.
uint32_t StreamQueueFile(uint32_t handle, uint32_t maxQueued, const FileToken* token, const StreamTiming* timing,
                         const StreamStartParams* params, const r13::StreamDesc* source);
uint32_t StreamQueueFileApi(uint32_t handle, uint32_t maxQueued, const FileToken* token,
                            const StreamStartParams* params);  // public entry (token required)
// Takes and initialises a free stream handler for `params`; null when all are busy.
r13::StreamHandler* AllocateStreamHandler(const r13::StreamParams& params);
extern int32_t g_streamHandlersAllocated;  // NOTE: synth state (0x00F8E958) +0x44
struct StreamChannelPair {  // 0x10 bytes
    r13::Stream* primary_0;    // stream using the pair's buffers
    r13::Stream* secondary_4;  // stream waiting to take it over
    uint8_t* bufferBase_8;
    uint32_t bufferSize_C;
};
struct StreamPoolStats {
    int32_t pairsTaken_34, pairsLeft_38, slotsClaimed_3C, slotsFreed_40, handlersFreed_48;
};
extern StreamChannelPair* g_streamChannelPairs;  // NOTE: synth state +0xA8
extern int32_t g_streamChannelPairCount;         // NOTE: synth state +0xAC
extern uint8_t g_buffersPerStream;
extern StreamPoolStats g_streamPoolStats;
// Takes a stream handler and a stream (with a channel pair) for `params`; null on failure.
r13::Stream* AllocateStream(const r13::StreamParams& params);
// Builds the sub-stream tree of `stream` for a file with `count` sub-streams of `nested`
// bit-streams each: `stream` gets a fresh handler and count - 1 sibling streams are
// allocated (listed in root's channel table), each with `nested` levels below when
// nested > 1. 0 on success, -1 when handlers or streams ran out.
int32_t AddSubStreams(r13::Stream* root, r13::Stream* stream, uint8_t count, uint8_t nested, int32_t depth);

// Voice event callback of block sounds: releases an instance once its last voice ended
// and no grain or child keeps it alive.
void BlockSoundVoiceCallback(void* user, hand::SoundInstance* instance, int32_t event);

// Pan fields of a tone/grain record.
struct PanSource {
    uint8_t pad_0[4];
    int16_t pan_4;  // degrees, or a register / random / pan-mode selector (negative)
    uint8_t pad_6[8];
    uint16_t flags_E;
};
constexpr uint32_t kPanModeBase = 0x80000000u;
uint32_t ResolvePanAngle(const hand::SoundInstance* instance, const PanSource* source);

// Gives a stream's pool slot and channel pair back (sndsi_FreeStreamBuffer).
void ReleaseStreamSlot(r13::Stream* stream);
// Frees a stream handler record (its sound and parent links are cleared).
void ReleaseHandler(r13::StreamHandler* handler);

}  // namespace snd::r26

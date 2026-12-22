// Assorted 989snd / MultiStream helpers ported in round 13: memory range checks, stream
// pause bits, the synth's 8-entry voice-handle table, stream callback bookkeeping and
// small state resets.
#pragma once

#include <cstdint>

#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndMidiClock.h"

namespace snd::file { struct FileInterface; }
namespace snd::r16 { struct VoiceEffectRecord; }

namespace snd::r13 {

// Address-range checks used to validate buffers handed to the library (the original asked
// the kernel for the page attributes of the first and last byte).
bool IsReadableRange(const void* addr, uint32_t size);
bool IsWritableRange(const void* addr, uint32_t size);

// Stream-starvation pause (pause bit 8) of a sound, without taking the API lock.
void StreamPauseSound(uint32_t handle);
void StreamUnpauseSound(uint32_t handle);

// Synth voice-handle table (0x011D8870): 8 entries mapping a slot index to a handle.
struct VoiceHandleEntry {
    uint32_t handle_0;
    uint32_t field_4;
    int32_t index_8;
    uint32_t field_C;
};
extern VoiceHandleEntry g_voiceHandles[8];
extern int32_t g_voiceHandleCount;  // 0x00F8E918
using VoiceHandleReleaseFn = void (*)(uint32_t handle, int32_t arg1, int32_t arg2);
extern VoiceHandleReleaseFn g_voiceHandleRelease;  // 0x00F8DADC
// Handle registered for slot index 0..8, or 0.
uint32_t VoiceHandleForIndex(uint32_t index);
// Drops the entry holding `handle` and tells the release callback.
void ReleaseVoiceHandle(uint32_t handle);

// Stream channel table: the flag entry table followed by 16 channel ids (-1 = none).
struct StreamChannelTable {
    small2::FlagEntryTable flags;
    int32_t channelIds_D4[16];
    void Reset();
};

// MultiStream voice callback bookkeeping (snd_stream_scream.cpp).
extern int32_t g_streamVoicesReleased;  // NOTE: synth state (0x00F8E958) +0x30
// Callback types 1, 2 and 4 release the owner's voice id; 3 and 5 are ignored.
// `owner` is the stream handler (sound instance) the voice was started for; the voice id
// lives in its stream (Stream::field_1E94).
void StreamVoiceCallback(void* unused, hand::SoundInstance* owner, int32_t type);

// NOTE: the former DecodeState view of the brb globals is brb::Proc (SndBrb.h).

// MultiStream stream handlers (snd_stream.cpp): an array of 0x58C-byte records that begin
// with the sound instance of the stream (handle type 4, slot in bits 16..23).
// Parameters a stream sound is started with (0xD8 bytes, copied into its handler).
struct StreamParams {
    uint32_t flags_0;        // 2 / 0x10: stream mode bits, 4: instance flag 0x10000, 8: see Stream
    int8_t group_4;          // voice group
    int8_t priority_5;
    uint8_t pad_6[2];
    float volume_8;
    uint32_t pad_C;
    uint32_t mixFlags_10;    // which of the arrays below are given: 4 volumes, 8 pans, 0x10 sends
    float trackVolumes_14[16];
    int32_t trackPans_54[16];
    int32_t trackSends_94[16];
    uint32_t pad_D4;
};
struct StreamHandler {
    // The sound instance of the stream. NOTE: on the PS3 the handler fields below overlay the
    // instance's grain-block fields from +0x238 on; the port keeps them apart.
    hand::SoundInstance instance_0;
    StreamHandler* parent_238;    // handler of the parent stream (sub-streams)
    struct Stream* ownerStream_23C;
    uint32_t busy_240;      // non-zero while the handler has work in flight
    uint8_t childCount_244;
    uint8_t topOfTree_245;  // set on the root handler of a stream tree
    uint8_t pad_246[2];
    StreamParams params_248;
    uint8_t pad_320[0x3F8 - 0x320];
    uint8_t initialMix_3F8[0x64];  // the mix block (params +0x10..) as given at the start
    uint8_t pad_45C[0x4BC - 0x45C];
    uint32_t trackState_4BC[3][16];
    struct Stream* stream_57C;
    uint32_t field_580;
    uint8_t flag_584, flag_585;
    uint8_t subStreams_586;  // NOTE: format multiplier pair remembered by FormatCache
    uint8_t bitStreams_587;
    uint8_t flag_588, flag_589, flag_58A, pad_58B;
};
// Stream description (file, format) and the stream that plays it.
constexpr uint32_t kStreamDescMagic = 0x5AFE2B46;
struct StreamDesc {
    uint32_t magic_0;  // kStreamDescMagic once set up from a file token
    int32_t fd_4;                          // open file, -1 when closed
    const file::FileInterface* fileOps_8;  // file callbacks
    int32_t userContext_C;
    uint8_t flags_10;   // bit 0: MIDI file (loaded whole into a MIDI buffer)
    uint8_t flags_11;   // bit 0: holds a MIDI buffer, bit 1: header already parsed
    uint8_t valid_12;
    uint8_t sampleBytes_13;  // bytes per sample of one channel (PCM), from the header parse
    uint8_t dataType_14;  // 1 MSWAV, 2 VAG, 3 VPK, 4 XVAG, 5 MP3, 6 XVAG_MP3
    uint8_t bytesPerSample_15;  // NOTE: with field 16, multiplied into the frame size
    uint8_t field_16;
    uint8_t numChannels_17;
    // XVAG MP3 "mpin" chunk (15 words): [7] frame bytes (+0x34), [8] codec delay (+0x38),
    // [9] output frame length "OFL" (+0x3C); [12] (+0x48) is cleared after loading.
    uint32_t mpin_18[15];
    uint32_t dataSize_54;
    uint32_t sampleRate_58;
    uint32_t interleave_5C;  // bytes per channel block
    uint32_t frameSize_60;   // bytes of one complete frame (all channels)
    uint32_t samplesPerFrame_64;  // NOTE: from the WAV parse (frames * this = total samples)
    uint32_t totalSamples_68;  // NOTE: length in samples (divided by the rate for seconds)
    uint32_t field_6C;
    int64_t dataOffset_70;  // file position of the sample data
    uint8_t* midiBuffer_78;
    uint8_t field_7C;  // XVAG: a "cpan" chunk supplied the channel positions
    uint8_t pad_7D[3];
    uint32_t cpanHeader_80[4];   // XVAG "cpan" header (word 0: channel entries x 16 bytes)
    uint16_t channelMap_90[0x80];  // per channel: 0x8000 | speaker code, or a pan angle 0..359
    const char* path_190;
    uint8_t pad_194[4];
    char pathBuffer_198[0x100];  // the path of a queued request (path_190 points here)
    // The file token a queued request was made from: path, file callbacks, flags byte.
    const char* tokenPath_298;
    const file::FileInterface* tokenFileOps_29C;
    uint32_t tokenFlags_2A0;
    int64_t startOffset_2A8;  // file position the data starts from
    int32_t tokenContext_2B0; // client context of the token
    uint32_t pad_2B4;
    struct Stream* stream_2B8;  // stream the queued file is for
    int32_t result_2BC;  // queued: parse-queue slot + 1 (port; the original kept the slot's address)
    uint64_t startPosition_2C0;  // stream position when this record became the playing one
    uint32_t samplesPlayed_2C8;
    uint32_t field_2CC;  // NOTE: reported by SndStreamExGetBufferInfo
    uint32_t loopsPlayed_2D0;  // passes completed; field_2CC is the pass limit (-1 forever, -2 until a file is queued)
    uint32_t field_2D4;  // NOTE: reported by SndStreamExGetBufferInfo
    float timeOffset_2D8;  // seconds added to the played time (start offset)
};
// Client settings block applied with SndStreamExSetSettings (0x2C bytes).
struct StreamSettings {
    uint32_t words[11];
};
// One sub-stream slot of a stream (0x2E0 bytes).
// Each one is a file descriptor record (stream_2B8 = the owning stream).
struct SubStream {
    StreamDesc desc;
    uint8_t state_2DC;  // 30 initially, 0x1F running, 0x20 stop event sent
    uint8_t pad_2DD[3];
};
// The sub-stream record a stream's descriptor pointer refers to.
inline SubStream* SubStreamOf(StreamDesc* desc) { return reinterpret_cast<SubStream*>(desc); }
struct SubStreamSet {
    ms::RingIndex ring_0;
    SubStream subStreams_10[8];
};
// A stream: the root stream of a sound and each of its channels are Stream records. The root
// keeps the channel table, the file player (descriptor) in use and the read bookkeeping;
// every channel buffers its data in the ring at +8.
struct Stream {
    uint32_t field_0;
    int32_t id_4;  // channel id passed to the file player
    // The channel's buffer ring: the same 0x6A0 bytes seen as channel table (flag entries and
    // channel ids) by the stream code and as buffer manager (read slots) by the file player.
    union {
        StreamChannelTable channelTable_8;
        ms::StreamManager manager_8;
    };
    StreamHandler* handlers_6A8;  // chain of the stream's handlers (sound instances)
    void* channelPair_6AC;        // NOTE: channel-pair record the stream was given (0x6F8248)
    uint8_t claimed_6B0;          // the pool slot is in use
    uint8_t flag_6B1;
    uint8_t flag_6B2;
    int8_t priority_6B3;
    uint8_t readPending_6B4;  // a read for this channel is queued in the file player
    uint8_t paramFlag8_6B5;       // start parameter flag 8
    uint8_t pad_6B6[2];
    SubStreamSet subStreamSet_6B8;  // sub-stream bookkeeping (0x6F852C)
    Stream* channels_1DC8[16];    // channel streams (root only)
    // File-player request (the file interface's handle of the open file), -1 when closed.
    // NOTE: a 32-bit word on the PS3; pointer-sized here since a host interface may store a pointer.
    intptr_t request_1E08;
    uint32_t pad_1E0C;
    uint64_t samplesQueued_1E10;    // samples of this channel requested from the file so far
    uint64_t bufferPosition_1E18;   // stream position of the buffer queued last (its slot's +0x48)
    StreamSettings settings_1E20;   // envelope times (adsr::AdsrTimes)
    float field_1E4C;               // NOTE: starts at 1.0
    uint8_t bendDown_1E50, bendUp_1E51;  // pitch-bend ranges of a grain-started stream (semitones << 7)
    uint8_t pad_1E52[2];
    // File descriptor records the stream holds (each may own a MIDI buffer).
    StreamDesc* desc_1E54;  // file player in use
    StreamDesc* desc_1E58;  // first player attached since the last reset
    StreamDesc* desc_1E5C;  // first player ever attached
    StreamDesc* desc_1E60;
    int32_t outstanding_1E64;  // reads still queued
    int32_t state_1E68;  // 10: closed / waiting for the parse of a queued file, then 11 ...
    int32_t opened_1E6C;  // number of times a player was attached
    uint32_t rebufferTicks_1E70;  // ticks spent rebuffering
    int32_t field_1E74;
    uint8_t flag_1E78;
    uint8_t numChannels_1E79;
    uint8_t pad_1E7A[6];
    uint32_t filePosition_1E80;  // sample position in the playing file the next read starts at
    uint32_t pad_1E84;
    uint64_t field_1E88;
    uint32_t field_1E90;
    int32_t field_1E94;  // NOTE: -1 when unset
    uint32_t field_1E98;
    uint32_t queuedHandle_1E9C;  // next stream sound, started by RunQueuedTransition
    // Transition to the queued sound (from the play request's +0x1F8 block).
    uint32_t transitionFlags_1EA0;   // 1: start at once, 2: start (not stop) on a stop event
    int32_t transitionUnit_1EA4;     // as syncUnit_1EC8
    uint32_t transitionPeriod_1EA8;  // defaults to 1
    uint32_t transitionMode_1EAC;    // 1: fade the old sound out, 2: stop it
    float fadeInTime_1EB0, fadeInLevel_1EB4;
    float fadeOutTime_1EB8, fadeOutLevel_1EBC;
    // Sound started or stopped on the next MIDI boundary (see ApplyMidiSyncedAction).
    uint32_t syncedHandle_1EC0;
    uint32_t syncedAction_1EC4;  // bit 1: unpause; otherwise stop
    int32_t syncUnit_1EC8;       // 1 tick (24ths of a quarter), 2 beat, 3 measure, 4 bar group
    uint32_t syncPeriod_1ECC;    // act every n-th unit
    uint32_t mode_1ED0;          // bit 0 from start flag 2, 0x80 from start flag 0x10
    float volume_1ED4;
    // The play request the stream was started from (native pointers; 32-bit words on the PS3).
    hand::SoundInstance* owner_1ED8;            // sound that started the stream
    const uint8_t* grain_1EDC;                  // its stream grain
    const r16::VoiceEffectRecord* effects_1EE0; // voice effects of the grain, or null
    void* bank_1EE4;                            // SoundBank of the owner
    // MIDI player of the stream's MIDI file (0x68 bytes at +0x1EE8). Its flags_54 are the
    // units crossed this update: 1 tick, 2 beat, 4 measure, 0x100 note-length marker, 0x40 any.
    midi::MidiClock midiClock_1EE8;
    uint32_t pendingEvents_1F50;  // events of a loop restart, reported with the next update
    uint32_t field_1F54;

    void AdvanceState10To11();  // closed (10) -> reopened (11)
    // Makes `player` current (and first / base player where those are still unset).
    void SetDefaultTargets(StreamDesc* player);
    hand::SoundInstance* Owner() const;

    // Resets the stream for a new sound started with `params` by `handler` chain (the
    // handler's +0x21C word is set to `userData`).
    void Init(const StreamParams& params, uint32_t userData);
    // Clears the stream state (channels, sub-streams, MIDI player, default envelope).
    void Reset();
    // Frees the MIDI buffers of the stream's descriptors and queued sub-streams, stops
    // its synced/queued sounds and resets it; returns the last free error (0 when none).
    int32_t Release();
};
// Logs the path and format of the stream a root handler plays.
void DumpStreamInfo(StreamHandler* handler);

extern StreamHandler* g_streamHandlers;  // NOTE: synth state +0x9C
extern uint32_t g_streamHandlerCount;    // NOTE: synth state +0xA0
// Handler a stream handle names, or null (logs bogus handles).
StreamHandler* StreamHandlerFromHandle(uint32_t handle);
// Stream of a root stream handle, or null.
struct Stream* StreamFromHandle(uint32_t handle);

// Stream buffer ownership: a buffer is held by an owner and optionally lent to a thief.
struct StreamBufferClaim {
    void* owner_0;
    void* thief_4;
};
struct StreamBufferUser {
    uint8_t pad_0[0x6AC];
    StreamBufferClaim* claim_6AC;
    uint8_t holdsBuffer_6B0;
    void FreeStreamBuffer();  // sndsi_FreeStreamBuffer
};
extern uint32_t g_streamBufferHandOffs;  // NOTE: synth state +0x38
extern uint32_t g_streamBufferFrees;     // NOTE: synth state +0x40

// Sets the requested FPSCR-style exception flags (kFpInvalid..kFpInexact) in the
// floating-point environment, raising the corresponding exceptions.
int SetFpExceptionFlags(uint32_t mask);
// Fast single-precision 2^x (libm exp2f).
float Exp2f(float x);

// MultiStream "BRB" diagnostic report. Severity 0 fatal, 1 error, 2 warning, 3 info,
// anything else client; muted when bit 2 of the report flags is set.
extern uint32_t g_brbReportFlags;  // NOTE: 0x011DB84C (brb globals 0x011D8D00 + 0x2B4C)
void BrbReport(const char* message, int32_t severity);

// MPEG-1 Layer III frame header (0xFF 0xFB sync, no CRC).
struct Mp3FrameInfo {
    int32_t bitrateKbps_0;
    int32_t sampleRate_4;
    int32_t frameBytes_8;
    uint8_t padded_C;
    uint8_t channels_D;
};
// Returns 0 and fills `out`, or 1 when the bytes are not such a header.
int32_t ParseMp3FrameHeader(const uint8_t* header, Mp3FrameInfo* out);

// Intrusive doubly linked list kept sorted by a comparator; a node is inserted after the
// last node that does not compare below it.
struct SortedListNode {
    SortedListNode* prev_0;
    SortedListNode* next_4;
};
struct SortedList {
    SortedListNode* head_0;
    SortedListNode* tail_4;
    int32_t count_8;
    // cmp(existing, node, ctx) < 0 means node goes before `existing`.
    using Compare = int32_t (*)(SortedListNode* existing, SortedListNode* node, void* ctx);
    void Insert(SortedListNode* node, Compare cmp, void* ctx);
};

// MIDI stream buffer pool (snd_stream_threading.cpp).
struct MidiBufferUser {
    uint8_t pad_0[0x11];
    uint8_t flags_11;  // bit 0: holds a MIDI buffer
    uint8_t pad_12[0x78 - 0x12];
    uint8_t* buffer_78;
};
extern uint8_t* g_midiBuffers;         // NOTE: 0x00F8E950
extern uint32_t g_midiBufferCount;     // NOTE: 0x011D8B04
extern uint32_t g_midiBufferStride;    // NOTE: 0x011D8B00
extern uint32_t g_midiBufferUsedMask;  // NOTE: 0x011D8AFC
extern uint32_t g_midiBufferFrees;     // NOTE: synth state +0x60
// Returns the user's buffer to the pool: 0, or -0x6B for an unknown / already free buffer.
int32_t FreeMidiBuffer(MidiBufferUser* user);

// libm internals of the audio library's own math copy.
// _FExp: *x = exp(*x) * y * 2^exponentOffset; returns the Dinkumware class code
// (0 for an underflow to zero / zero factor, 1 for overflow, else FloatScale's result).
short FExpScaled(float* x, float y, short exponentOffset);
float ATan2f(float y, float x);
// _FLog: logarithm selected by base: 0 natural, 1 base 10, -1 base 2 (math errors set
// errno like the C library).
float FLog(float x, int32_t base);
// Doppler pitch offset (1/128 semitone units) for a source approaching at `velocity` m/s
// (speed of sound 340.2 m/s; velocities at or above it are clamped to 339.2).
int32_t DopplerPitchShift(float velocity);
// powf for positive bases: 2^(log2(x) * y).
float PowF(float x, float y);
// _Feraise: records the exception flags of a math error (overflow / underflow also
// raise inexact) and sets errno to EDOM (invalid, divide by zero) or ERANGE.
void MathRaise(uint32_t mask);

// 989snd copy of the BRB report, printed through the installed print callback (muted
// while g_brbMuted is set).
using PrintFn = void (*)(const char* text);
extern PrintFn g_sndPrint;   // NOTE: 0x00F8E53C
extern uint32_t g_brbMuted;  // NOTE: 0x011D73C0
void SndBrbReport(const char* message, int32_t severity);

// Register command token "<G|L><index><op><value>" from a MIDI text event: G/g addresses
// global register 0..63, L/l local register 0..3 of the sound `soundHandle`; op is '=',
// '+' or '-'.
void ApplyRegisterCommand(uint32_t soundHandle, const char* token, uint8_t length);

// Bytes needed for a decode buffer: `frames` rounded up to the channel block, scaled by
// the sample count per block, with optional 15% head room and per-channel headers.
struct DecodeLayout {
    uint8_t pad_0[0x230];
    uint32_t channels_230;
};
uint32_t DecodeBufferBytes(const DecodeLayout* layout, uint32_t frames, uint32_t samples, bool headroom);

// Position records (32 bytes from +0x820) referenced by one-byte indices; 0xFF selects
// the table's current record (word 0).
struct PositionRecord {
    uint32_t primary_0;
    uint32_t secondary_4;
    uint8_t pad_8[0x18];
};
struct PositionTable {
    uint32_t currentIndex_0;
    uint8_t pad_4[0x820 - 4];
    PositionRecord records_820[1];  // NOTE: sized by the owner
};
struct PositionRef {
    uint8_t pad_0;
    uint8_t recordIndex_1;
};
// True when b's record is at or after a's record in both components.
bool PositionAtOrAfter(const PositionRef* a, const PositionTable* table, const PositionRef* b);

}  // namespace snd::r13

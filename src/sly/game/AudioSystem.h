// openTIT - The game's audio front end: sound definitions, playing voices,
// mix states, the sound request queue and audio start-up.
//
// The console drives Sony's 989snd/SCREAM library and MultiStream. Here the
// library is reached through AudioBackend; the default backend is silent.
#pragma once

#include "ape/container/ApeTHandleList.h"

#include <cstdint>
#include <map>
#include <vector>

namespace sly {
namespace audio {

// ---------------------------------------------------------------------------
// Backend abstraction (989snd / MultiStream / cellAudio on PS3)
// ---------------------------------------------------------------------------
using SoundHandle = uint32_t;   // library voice handle, 0 = none
struct LibraryVoiceParams;
// Entity a sound is bound to (sound volume triggers and attenuators; ref
// counted through the entity's use count +0xB2 and Release, slot 10).
class AudioBus;

class AudioBackend {
public:
    virtual ~AudioBackend() = default;

    // Output setup: returns false if the audio hardware cannot be opened.
    virtual bool OpenOutput(int maxChannels) { (void)maxChannels; return true; }
    // Loads the bus/mixer description and starts the sound library.
    virtual bool StartLibrary(const void* busData, uint32_t busSize)
    {
        (void)busData; (void)busSize;
        return true;
    }
    // Directory used for one class of streamed files (0 banks, 1 music, 2 VO).
    virtual void SetStreamRoot(int index, const char* path) { (void)index; (void)path; }
    virtual bool IsPlaying(SoundHandle h) { (void)h; return false; }
    // Stops a voice; with 'release' the sound plays its release phase.
    virtual void Stop(SoundHandle h, bool release) { (void)h; (void)release; }
    virtual void UnloadBank(uint32_t bank) { (void)bank; }
    virtual void StartStream(uint32_t stream, uint32_t arg) { (void)stream; (void)arg; }
    virtual void SetMasterParams(int voices) { (void)voices; }
    // Sound script registers: per voice and global (value range -128..127).
    virtual void SetVoiceRegister(SoundHandle h, int reg, int8_t value) { (void)h; (void)reg; (void)value; }
    virtual void SetGlobalRegister(int reg, int8_t value) { (void)reg; (void)value; }
    // Pause groups: pauses the voices of the groups in 'mask' / resumes them.
    virtual void PauseGroups(uint32_t mask) { (void)mask; }
    virtual void ResumeGroups(uint32_t mask) { (void)mask; }
    // Speaker layout reported by the output (2 stereo, 3 5.1, 4 7.1).
    virtual int SpeakerMode() { return 2; }
    // The library voices a sound handle drives and the current output level
    // of one of them (used for lip sync and meters).
    virtual int SubVoiceCount(SoundHandle h) { (void)h; return 0; }
    virtual uint32_t SubVoice(SoundHandle h, int index) { (void)h; (void)index; return 0; }
    virtual float SubVoiceLevel(uint32_t subVoice) { (void)subVoice; return 0.0f; }
    // True while a voice group (bus) has voices playing.
    virtual bool IsGroupActive(uint32_t group) { (void)group; return false; }
    // A library voice has started playing (its stream is buffered).
    virtual bool SubVoiceStarted(uint32_t subVoice) { (void)subVoice; return true; }
    // Streams a library voice is currently reading.
    virtual int SubVoiceStreams(uint32_t subVoice) { (void)subVoice; return 0; }
    // Length of a library voice's sound in seconds.
    virtual float SubVoiceDuration(uint32_t subVoice) { (void)subVoice; return 0.0f; }
    // Position (seconds into the current pass) and completed loops of a
    // streamed library voice; false when the voice is not a stream.
    virtual bool SubVoiceStreamPosition(uint32_t subVoice, float* seconds)
    {
        (void)subVoice;
        (void)seconds;
        return false;
    }
    virtual bool SubVoiceStreamLoops(uint32_t subVoice, int32_t* loops)
    {
        (void)subVoice;
        (void)loops;
        return false;
    }
    // Starts sound 'soundIndex' of a loaded library bank; returns the voice
    // handle, 0 when nothing could be played.
    virtual SoundHandle PlaySound(uint32_t bank, int soundIndex, const LibraryVoiceParams& params)
    {
        (void)bank; (void)soundIndex; (void)params;
        return 0;
    }
    // Sound banks: loads a bank image (kept in memory by the caller) and
    // describes its sounds. LoadBank returns 0 on failure.
    virtual uint32_t LoadBank(const void* image) { (void)image; return 0; }
    virtual int BankSoundCount(uint32_t bank) { (void)bank; return 0; }
    virtual bool BankSoundName(uint32_t bank, int index, char* name, size_t size)
    {
        (void)bank; (void)index; (void)name; (void)size;
        return false;
    }
    // Stream count and priority authored in the bank; false without them.
    virtual bool BankSoundInfo(uint32_t bank, int index, int* streams, int* priority)
    {
        (void)bank; (void)index; (void)streams; (void)priority;
        return false;
    }
    virtual int BankSoundStreams(uint32_t bank, int index) { (void)bank; (void)index; return 0; }
    virtual bool BankSoundLoops(uint32_t bank, int index) { (void)bank; (void)index; return false; }
    virtual int BankSoundGroup(uint32_t bank, int index) { (void)bank; (void)index; return 0; }
    // Directory set with SetStreamRoot.
    virtual const char* StreamRoot(int index) { (void)index; return ""; }
    // Applies the changed values of 'params' to a playing voice.
    virtual void UpdateSound(SoundHandle h, const LibraryVoiceParams& params) { (void)h; (void)params; }
    // Sets / clears option kLibOption_Hold on a voice and its sub-voices.
    virtual void SetHold(SoundHandle h, bool hold) { (void)h; (void)hold; }
    // Volume (0..1) of a voice group, or of everything (kMasterGroup).
    static constexpr int kMasterGroup = 32;
    virtual void SetGroupVolume(int group, float volume) { (void)group; (void)volume; }
    // Playback rate of the voices of a group (time scaling).
    virtual void SetGroupPlaybackRate(int group, float rate) { (void)group; (void)rate; }
    // The three reverb slots: preset (by name) and send level.
    virtual void SetReverbPreset(int slot, const char* preset) { (void)slot; (void)preset; }
    virtual void SetReverbLevel(int slot, float level) { (void)slot; (void)level; }
    // Creates / destroys the library buses of the reverb slots.
    virtual void CreateReverbSlots(int count) { (void)count; }
    virtual void DestroyReverbSlots() {}
    // Stops the sound library and closes the output (audio shut-down).
    virtual void StopLibrary() {}
};

// Playback parameters handed to the sound library when a voice starts or
// changes (a 0xDC-byte block on the console; its first word holds the size).
// Only the values whose bit is set in 'changed' (and, for the filters and
// sends, in 'mixChanged') are applied.
enum LibraryParamBits : uint32_t {
    kLib_Pitch      = 0x00000001,
    kLib_Rate       = 0x00000002,
    kLib_Volume     = 0x00000004,
    kLib_Azimuth    = 0x00000008,
    kLib_Spread     = 0x00000010,
    kLib_Mix        = 0x00000020,   // see mixChanged
    kLib_Register0  = 0x00010000,   // << n for register n (0..3)
    kLib_Options    = 0x00100000,
};
constexpr uint32_t kLibOption_Hold = 0x2;
enum LibraryMixBits : uint32_t {
    kLibMix_Filter0    = 0x002,     // the distance / zone low-pass
    kLibMix_Filter1    = 0x004,
    kLibMix_Filter2    = 0x008,
    kLibMix_SendLevels = 0x020,
    kLibMix_SendBuses  = 0x040,
    kLibMix_DryA       = 0x080,
    kLibMix_DryB       = 0x200,
};
enum LibraryFilterType : int32_t {
    kLibFilter_None     = 0,
    kLibFilter_LowPass  = 1,
    kLibFilter_HighPass = 2,
};
struct LibraryFilter {
    int32_t type = kLibFilter_None;
    float mix = 0.0f;           // NOTE: 1.0 for the speaker filters, left 0 for filter 0
    float cutoff = 0.0f;        // Hz
    float resonance = 0.0f;
};
struct LibraryVoiceParams {
    uint32_t changed = 0;       // +0x04 LibraryParamBits
    uint32_t options = 0;       // +0x08 kLibOption_Hold for held voices
    float volume = 0.0f;        // +0x10
    int32_t azimuth = 0;        // +0x14 degrees around the listener
    int32_t spread = 0;         // +0x18 degrees (360: all around)
    int32_t pitch = 0;          // +0x1C 1/128 semitones
    float rate = 0.0f;          // +0x20 playback rate
    int8_t registers[4] = {};   // +0x24 sound script registers
    uint32_t mixChanged = 0;    // +0x28 LibraryMixBits
    LibraryFilter filters[3];   // +0x3C
    float sendLevel[3] = {};    // +0x78 reverb send levels
    int32_t sendBus[3] = {};    // +0x84
    float dryLevelA = 0.0f;     // +0x90
    float dryLevelB = 0.0f;     // +0xA4
};

AudioBackend& Backend();
void SetBackend(AudioBackend* backend);   // null restores the silent backend
// The ported sound library (AudioLibraryBackend.cpp). AudioInit selects it unless another
// backend was set before.
AudioBackend& SoundLibraryBackend();

// ---------------------------------------------------------------------------
// Sound definitions and shared references to them
// ---------------------------------------------------------------------------
enum SoundCategory : int32_t {
    kCategory_None   = -1,
    kCategory_Sfx    = 0,
    kCategory_Music  = 1,
    kCategory_Dialog = 2,
};

// Maps a category name hash ("SFX", "Music", "Dialog") to its index.
SoundCategory CategoryFromHash(uint32_t nameHash);

// A sound as described by the loaded sound banks. Only the fields used by
// the front end are modelled.
struct SoundBankDefs;
struct SoundDef {
    uint32_t nameHash = 0;      // +0x00
    const SoundBankDefs* bank = nullptr; // +0x04 bank holding the sound
    // Distance model: full volume up to minDistance, silent at maxDistance;
    // the curves are 1 - t^exponent over the normalised distance t.
    float minDistance = 0.0f;   // +0x08
    float maxDistance = 1.0f;   // +0x0C
    float dryExponent = 1.0f;   // +0x10
    float wetRange = 1.0f;      // +0x14 part of the range over which the reverb send fades
    float wetExponent = 1.0f;   // +0x18
    float minLowPass = 23999.0f; // +0x1C low-pass cut-off at maxDistance (Hz)
    float lowPassExponent = 1.0f; // +0x20
    float distanceStep = 0.0f;  // +0x24 > 0: register 1 follows distance / distanceStep
    float cullDistance = 0.0f;  // +0x28 beyond it the voice is not played / stopped
    float boxMin[3] = {};       // +0x30 box falloff ("boxFOmin")
    float boxMax[3] = {};       // +0x40 ("boxFOmax")
    bool zoned = false;         // +0x50 "restrictToZone": volume scaled by the sound volume it sits in
    bool debug = false;         // +0x51
    bool excludeFromHighPass = false; // +0x52 "bExcludeFromHPFilter"
    int16_t soundIndex = 0;     // +0x54 index in the library bank
    int32_t variantCount = 0;   // +0x58 > 0 for multi-part (queued) sounds. NOTE: also
                                // raised to the library's stream count by the audio update
    int32_t priority = 0;       // +0x5C
    bool persistent = false;    // +0x60 kept (silenced) out of range instead of culled
    SoundCategory category = kCategory_Sfx; // +0x64 voice group (0..2, 0x1E speaker)
};

// Reference-counted handle to a SoundDef (0x18-byte bucket objects kept in a
// global list at 0x00F65B7C).
struct SoundName {
    SoundDef* def = nullptr;    // +0x00 null until a bank defines the sound
    SoundName* next = nullptr;  // +0x04
    SoundName* prev = nullptr;  // +0x08
    uint32_t bank = 0;          // +0x0C bank the sound was found in (or asked for)
    uint32_t soundHash = 0;     // +0x10
    int32_t refCount = 0;       // +0x14

    static SoundName* Create(SoundDef* def);
};

// Sound definitions of one loaded bank, by sound name hash.
// Music states of a sound (bank chunk SNED, 0xFC bytes): for each of three
// states and three triggers, the value each of the three music registers
// moves to and how long the move takes.
struct MusicStateTable {
    struct Step {
        int32_t target = 0;     // iTargetRegisterValue
        float fadeDuration = 0.0f; // fFadeDuration
    };
    struct Row {
        Step registers[3];
        uint32_t pad = 0;
    };
    Row rows[3][3];
};

// A loaded sound bank (0x13C bytes on the console).
struct SoundBankDefs {
    uint32_t libraryBank = 0;   // +0x00 the sound library's bank handle
    void* bankData = nullptr;   // +0x04 bank image (audio heap)
    std::map<uint32_t, SoundDef*> defs;                // +0x08 by sound name hash
    std::map<uint32_t, MusicStateTable*> musicStates;  // +0x20 by sound name hash
    bool loaded = false;        // +0x38
    char name[0x100] = {};      // +0x39
    // Port only: the image came from LoadFile, not the audio heap. NOTE: the
    // console frees such images into the audio heap as well.
    bool imageFromFile = false;
};
// Bank registry (0x010AFEB0; it owns the registered banks, which are
// allocated with new), the level's default bank (0x00F65B60, name
// 0x010B00D8) and the always searched banks (0x010AFEB8).
void RegisterSoundBank(uint32_t bankHash, SoundBankDefs* bank);
void UnregisterSoundBank(uint32_t bankHash);
// Unloads a loaded bank: sound names that used its sounds look them up
// again in the remaining banks. False when the bank is not loaded.
bool UnloadSoundBank(uint32_t bankHash);
void SetDefaultSoundBank(uint32_t bankHash, SoundBankDefs* bank);
const SoundBankDefs* DefaultSoundBank();
void AddGlobalSoundBank(uint32_t bankHash, SoundBankDefs* bank);
SoundBankDefs* FindSoundBank(uint32_t bankHash);
uint32_t DefaultSoundBankHash();
std::vector<SoundBankDefs*> RegisteredSoundBanks();
void ClearSoundBankRegistry();
// Frees a bank: its sound records and music tables, the library bank and
// its image (AudioBanks.cpp).
void FreeSoundBank(SoundBankDefs* bank);
// Loads a sound bank file image (IFF) and registers it, or makes it the
// level's default bank. False if the bank is already loaded or failed.
bool LoadSoundBankFile(uint32_t bankHash, const char* name, void* data, uint32_t size, bool makeDefault);
// Registers the sound bank chunk handlers (SBKF/SBKH/SBKD, SBXF/SBXH/SBXD,
// SPMH/SPMD, SNEH/SNED, SVOH/SVOD).
void RegisterSoundBankChunks();
bool LoadSoundBank(uint32_t bankHash, const char* name, void* data, uint32_t size);
SoundBankDefs* LoadSoundBankFromPath(const char* path);
void ClearSoundBankLoadingState();
// Default priority / time scaling of a voice group (31 groups: SFX, Music,
// Dialog, User01..28; "Audio.DefaultGroupPriorities.*", "Audio.GroupTimeScale.*").
int32_t DefaultGroupPriority(int group);
bool GroupTimeScaled(int group);
// Audio heap allocations (bank images): the main audio heap first, then the
// one sized by SetAudioHeapSize.
void* AudioHeapAlloc(uint32_t size);
void AudioHeapFree(void* data);
void FreeMainAudioHeap();
// Looks a sound up in bank *bankHash, then the default bank, then the global
// banks; *bankHash is updated to the bank that had it. Null when audio is
// off or the sound is unknown.
SoundDef* FindSoundDef(uint32_t soundHash, uint32_t* bankHash);
// New reference (count 1) to a sound, resolved now if possible.
SoundName* CreateSoundName(uint32_t soundHash, uint32_t bankHash);
// Retries the lookup of every unresolved sound name (after a bank load).
void ResolveSoundNames();

void SoundNameAddRef(SoundName* name);
void SoundNameRelease(SoundName* name);
SoundDef* SoundNameDef(const SoundName* name);
bool SoundNameHasDef(const SoundName* name);
bool SoundNameHasVariants(SoundName* const* name);

// ---------------------------------------------------------------------------
// Playing voices. A VoiceId packs the pool slot (high 16 bits) and a serial
// (low 16 bits); serial 0 is never used, so 0 means "no voice".
// ---------------------------------------------------------------------------
using VoiceId = uint32_t;

// Mix of a voice as computed by the front end (0x39 bytes on the console).
// Each voice keeps the values last sent to the library and the wanted ones.
struct VoiceMix {
    float volume = 1.0f;        // [0] requestedVolume * emitterVolume * zoneVolume
    float requestedVolume = 1.0f; // [1]
    float emitterVolume = 1.0f; // [2] weight of the sound volume the sound sits in
    float zoneVolume = 1.0f;    // [3] occlusion by the listener's sound zone
    float dryGain = 1.0f;       // [4] distance falloff of the direct sound
    float wetGain = 1.0f;       // [5] distance falloff of the reverb sends
    float lowPass = 23999.0f;   // [6] min(distanceLowPass, zoneLowPass)
    float distanceLowPass = 23999.0f; // [7]
    float zoneLowPass = 23999.0f; // [8]
    int32_t dopplerPitch = 0;   // [9] 1/128 semitones
    float distance = 0.0f;      // [10] to the listener
    int32_t azimuth = 0;        // [11] degrees, 0..359
    int32_t elevation = 0;      // [12] degrees, -90..90
    int32_t spread = 0;         // [13] degrees; used when spreadOverride is set
    bool spreadOverride = false; // [14]
};

struct Voice {
    // Back to the state of a free pool record.
    void Reset();

    SoundHandle handle = 0;     // +0x10 library handle
    SoundDef* def = nullptr;    // +0x14
    AudioBus* emitter = nullptr; // +0x18 sound volume scaling it (not referenced)
    bool countedInCategory = false; // +0x1C 3D voice, counted in its update group
    bool culled = false;        // +0x1D persistent voice silenced out of range
    bool doppler = false;       // +0x1E
    VoiceMix sent;              // +0x20 mix last given to the library
    VoiceMix wanted;            // +0x5C
    AudioBus* attenuator = nullptr; // +0x98 (not referenced)
    float zoneVolume[2] = { 1.0f, 1.0f };        // +0x9C NOTE: smoothed zone values
    float zoneLowPass[2] = { 23999.0f, 23999.0f }; // +0xA4 (current, target)
    uint32_t trackKey = 0;      // +0xAC key in the tracked-voice map (0 = none)
    int32_t trackPriority = 0;  // +0xB0
    int32_t counterIndex = 0;   // +0xB4 update group (index into the group counters)
    SoundCategory group = kCategory_Sfx; // +0xB8
    bool held = false;          // +0xBC kept out of its exclusivity group (see kPlay_Hold)
    float position[3] = {};     // +0xC0
    bool positionDirty = false; // +0xD0 the position changed since the last update
    float velocity[3] = {};     // +0xE0
    bool velocityDirty = false; // +0xF0
};

// The pool of playing voices: on the console an ApeTHandleList of voice
// records (nodes of 0x110 bytes), so voice ids are its handles.
class VoicePool {
public:
    explicit VoicePool(int capacity = 0) : m_list(capacity) {}
    bool Full() const { return m_list.Count() >= m_list.Capacity(); }
    // Adds a voice (the list grows when full); returns its id.
    VoiceId Add(const Voice& voice) { return m_list.PushBack(voice); }
    void Remove(VoiceId id) { m_list.Erase(id); }
    Voice* Find(VoiceId id) { return m_list.Get(id); }
    // Iteration in insertion order.
    std::vector<VoiceId> Ids() const;

private:
    ape::ApeTHandleList<Voice> m_list;
};

bool AudioEnabled();
void SetAudioEnabled(bool enabled);
VoicePool& Voices();

bool IsVoiceValid(VoiceId id);
bool IsVoicePlaying(VoiceId id);
uint32_t VoiceSoundHash(VoiceId id);
// Stops a voice. With 'release' the voice keeps its slot until the release
// phase ends; otherwise it is stopped and unregistered at once.
void StopVoice(VoiceId id, bool release);
// Stops every voice of a category. Without 'force', multi-part voices that
// are still owned by a pending request are left alone.
void StopCategory(SoundCategory category, bool force);
void StopCategoryByHash(uint32_t nameHash, bool force);
// Stops the voice registered under 'key' in the tracked-voice map.
void StopTrackedVoice(uint32_t key);

// Sound script registers of a voice / of the library.
void SetVoiceRegister(VoiceId id, int reg, int8_t value);
void SetGlobalRegister(int reg, int8_t value);
// Moves a positional voice and sets its volume and spread angle (degrees).
// False when audio is off.
bool SetVoicePosition(VoiceId id, const float position[3], float volume, int32_t spread);
// Highest output level of the library voices of a sound (0 if none).
float VoiceLevel(VoiceId id);
// Playback position of a streamed sound in seconds and the loops it has
// completed, from its first library voice that streams (0 if none).
float VoiceStreamPosition(VoiceId id);
// Hooks compiled out of the shipped game: a pad's speaker output (`padMask`
// one bit per pad) switched on or off at start-up, and the level left.
void SetPadAudioOutput(uint32_t padMask, bool enable);
void OnLevelAudioLeft();
int32_t VoiceStreamLoops(VoiceId id);

// Something of the category is playing (dialog covers two voice groups).
bool IsCategoryPlaying(SoundCategory category);
bool IsCategoryPlayingByHash(uint32_t nameHash);
// The voice tracked under 'key' still exists.
bool IsTrackedVoicePlaying(uint32_t key);
// Replaces the audio heap (0x00F65B58) with a new one of 'kilobytes' KB
// (none for 0).
void SetAudioHeapSize(int kilobytes);

struct SoundRequest;
// The request's voice has started (every library voice of it is buffered,
// or the sound needs no streaming). False without a voice.
bool IsRequestReady(const SoundRequest* request);
// Length in seconds of the sound a request plays (the longest of its
// library voices); 0 while it is not ready or without a voice.
float RequestDuration(const SoundRequest* request);
// Debug names of sounds and requests; stripped from the shipping game,
// which prints "[UNKNOWN]" instead.
const char* SoundNameDebugString(const SoundName* name);
const char* SoundRequestDebugString(const SoundRequest* request);

// Pausing: everything (e.g. the pause menu) and individual pause groups.
void SetPauseAll(bool paused);
bool IsPauseAll();
// SetPauseAll was called since the last audio update (0x00F65B88).
bool PauseJustChanged();
void ClearPauseChanged();
void PauseGroups(uint32_t mask);
void ResumeGroups(uint32_t mask);
// Number of output channels of the speaker layout (2, 6 or 8).
int OutputChannelCount();
// The three multistate music registers (current value moving to target at
// rate per second; 0x010AF09C / 0x010AF0A8 / 0x010AF0B4). FadeBusVolume
// moves one of them. NOTE: its index check allows a fourth entry.
struct MusicRegister {
    float current = 1.0f;
    float target = 1.0f;
    float rate = 0.0f;
};
MusicRegister* MusicRegisters();
// Starts fading bus 'bus' (0..3) to 'volume' over 'seconds' (at once for 0).
void FadeBusVolume(uint32_t bus, float volume, float seconds);

// Queues the music to switch to (the previous queued name is released).
// While music changes are locked the current music is released instead.
// NOTE: the two flags are stored for the music update (not ported); their
// meaning is unknown.
void SetPendingMusic(SoundName* name, bool flagA, bool flagB);
void SetMusicLocked(bool locked);
SoundName* PendingMusic();
bool PendingMusicReleasesCurrent();
bool PendingMusicRestarts();
// Hands the queued music (and its reference) over / releases it.
SoundName* TakePendingMusic();
void DropPendingMusic();
SoundName* MusicName();
void ClearTrackedVoices();
// Start-up: forgets the music and queued music / zeroes the update group
// counters.
void ForgetMusic();
void ResetCounters();
void SetAudioMemoryUsed(uint32_t bytes);
// Starts the audio system: chunk handlers, sound library (AudioInit), music
// and reverb state, the persistent music bank. Returns whether audio is on.
bool StartAudioSystem();
// Shuts it down again: every voice, bank, zone and mix state goes.
void StopAudioSystem();

// Stops every voice at once and forgets the tracked voices.
void StopAllSounds();

// The music voice and its sound reference (0x010AFEA4 / 0x00F65B70).
void SetMusicVoice(VoiceId id, SoundName* name);
VoiceId MusicVoice();
// Playback rate of the time-scaled voice groups ("Audio.GroupTimeScale.*";
// "Audio.TimeScale.OverrideValue" replaces it when enabled).
void SetGlobalPlaybackRate(float rate);
// A voice's low-pass cut-off in Hz (library filter 1).
void SetVoiceLowPass(VoiceId voice, float frequency);
void SetVoiceRate(VoiceId voice, float rate);
// Pitch shift of a voice in 1/128 semitones.
void SetVoicePitch(VoiceId voice, int32_t pitch);
void StopMusic(bool release);
// Lets the interactive music states drive the music registers (0x010AF1BC).
void SetMusicStatesEnabled(bool enabled);

// Per-category live voice counters (0x010B00E0).
int32_t CategoryVoiceCount(int index);
// Tracked voices: the voice of each exclusivity group (0x010AFEF8).
void TrackVoice(uint32_t key, VoiceId id, int32_t priority = 0);
bool FindTrackedVoice(uint32_t key, VoiceId* id, int32_t* priority);
void ForgetTrackedVoice(uint32_t key, VoiceId id);
// Update groups of the 3D voices (their parameters are refreshed one group
// per frame): joins the least busy of the first 'groups' counters.
int JoinLeastBusyCounter(int groups);
void LeaveCounter(int index);
// Voice registered under 'key' (0 when none).
VoiceId TrackedVoiceId(uint32_t key);

// ---------------------------------------------------------------------------
// Mix states: up to four modifiers applied on top of the base mix. Each mix
// has 31 parameters; a modifier sets, adds to or scales each of them.
// ---------------------------------------------------------------------------
constexpr int kMixParamCount = 31;
constexpr int kMaxMixStates = 4;

enum MixOp : int32_t {
    kMixOp_None = 0,
    kMixOp_Set = 1,
    kMixOp_Add = 2,
    kMixOp_Scale = 3,
};

struct MixParam {
    MixOp op = kMixOp_None;
    float value = 0.0f;
};

struct MixState {
    uint32_t nameHash = 0;      // +0x00
    MixParam params[kMixParamCount];
};

// Volume scales applied on top of the mix by bus group.
struct AudioVolumeSettings {
    float masterScale = 1.0f;     // 0x00F65B40 (dialogue only)
    float sfxScale = 1.0f;        // 0x00F65B44
    float musicScale = 1.0f;      // 0x00F65B48
    float dialogScale = 1.0f;     // 0x00F65B4C
    float dialogOption = 1.0f;    // 0x010AED90
    float sfxOption = 1.0f;       // 0x010AEDDC
    float musicOption = 1.0f;     // 0x010AEE28
    float masterOption = 1.0f;    // 0x010AECF8
    // NOTE: the option volume between the master and dialogue ones
    // (0x010AED44); the game world scales option volume 3 by it.
    float option44 = 1.0f;
};
// Output settings of the audio options page. The speaker format and the
// centre speaker size are not used by the shipping build (empty functions);
// the dynamic range is only remembered.
void SetSpeakerFormat(uint8_t format);          // 0x0044D9B8
void SetCenterSpeakerSize(uint8_t size);        // 0x0044D9BC
void SetDynamicRange(uint8_t range);            // 0x0044D9C0
uint8_t DynamicRange();
// The volume scales (0x00F65B40.., option volumes 0x010AECF8..).
extern AudioVolumeSettings g_volumeSettings;

void SetBaseMix(const MixState* base);
// Advances the mix blend and hands the bus volumes to the library.
void ApplyMix(float dt);
// Audio update counter (0x010B00DC); interleaves the per-frame work.
uint32_t AudioFrame();
void AdvanceAudioFrame();
void PushMixState(const MixState* state, float blendTime);
void RemoveMixState(const MixState* state, float blendTime);
bool IsMixStateActive(const MixState* state);
// Recomputes the target mix; blends towards it over 'blendTime' seconds.
void RecomputeMix(float blendTime);
// Drops every pushed mix state (the base mix stays).
void ClearMixStates();
float MixParamValue(int index);

// ---------------------------------------------------------------------------
// Sound requests: queued sounds waiting for a voice (priority ordered) and
// sounds currently playing. 64 request records are pooled.
// ---------------------------------------------------------------------------
// Playback flags of SoundParams::flags.
enum SoundPlayFlags : uint32_t {
    // The voice stays out of its exclusivity group and carries library option
    // 2 until released (SetVoiceHeld). NOTE: the meaning of the library
    // option is not known; entity sound emitters set it to let a loop end.
    kPlay_Hold       = 0x00000001,
    kPlay_Positional = 0x00000002,  // 3D sound at 'position'
    kPlay_Volume     = 0x00000004,  // 'volume' is set
    kPlay_Doppler    = 0x00000008,  // pitch follows 'velocity'
    kPlay_Register0  = 0x00010000,  // << n: registers[n] is set
};

// Playback parameters copied into a request (0x44 bytes on the console).
struct SoundParams {
    float position[3] = {};     // +0x00
    float velocity[3] = {};     // +0x10
    float volume = 1.0f;        // +0x20
    uint32_t field_24 = 0;      // +0x24 NOTE: non-zero keeps a positional sound 2D
    int32_t pitch = 0;          // +0x28 overrides the doppler pitch when non-zero
    int8_t registers[4] = {};   // +0x2C
    uint32_t exclusiveGroup = 0; // +0x30 one voice per group (tracked-voice key)
    int32_t exclusivePriority = 0; // +0x34
    uint32_t flags = 0;         // +0x38 SoundPlayFlags
    AudioBus* busA = nullptr;   // +0x3C sound volume (polled sound zone trigger)
    AudioBus* busB = nullptr;   // +0x40 attenuator (entity with its own falloff)
};

struct SoundRequest {
    SoundName* name = nullptr;  // +0x00
    VoiceId voice = 0;          // +0x04
    SoundParams params;         // +0x10
    bool immediate = false;     // +0x60 goes straight to the playing list
    bool hasVoice = false;      // +0x61
    bool detached = false;      // +0x62
    bool queued = false;        // +0x63 linked into one of the lists
    bool field_64 = false;      // +0x64 hand-over asked for while it could not happen
    bool field_65 = false;
    bool startedThisUpdate = false; // +0x66 its voice was started by this queue update
    bool startable = false;     // +0x67 picked to start by the queue update
    VoiceId resumeVoice = 0;    // +0x68 culled voice to restart instead of a new one
    int32_t refCount = 0;       // +0x6C
    float elapsed = 0.0f;       // +0x70 seconds since its voice started
    SoundRequest* prev = nullptr; // +0x74
    SoundRequest* next = nullptr; // +0x78
};

class SoundQueue {
public:
    static constexpr int kRequestCount = 64;
    SoundQueue();

    // Takes a free record and queues 'name' with 'params' (or the restart
    // of the culled voice 'resumeVoice').
    SoundRequest* Request(VoiceId resumeVoice, SoundName* name, const SoundParams* params, bool immediate);
    SoundRequest* RequestImmediate(SoundName* name, const SoundParams* params);
    void Release(SoundRequest* request);
    SoundRequest* FindPlaying(SoundName* const* name) const;
    // Owner of a voice, searching the playing then the waiting list.
    SoundRequest* FindByVoice(VoiceId id) const;
    // Advances the queue: retires finished requests, shares the stream
    // budget out by priority and starts the requests that fit.
    void Update(float dt);
    // Stops and retires every request whose sound is not from the level's
    // default bank.
    void RetireForeignRequests();

private:
    void UpdateList(float dt, SoundRequest* head, int* streamBudget);
    bool StartRequest(SoundRequest* request);
    // Takes a request out of its list; it is recycled, or parked in the
    // pending list while references remain.
    void Retire(SoundRequest* request);
    void Recycle(SoundRequest* request);
    void Insert(SoundRequest* request);
    void Unlink(SoundRequest* request);

    SoundRequest m_records[kRequestCount];
    SoundRequest* m_free = nullptr;        // +0x2000
    SoundRequest* m_pending = nullptr;     // +0x2004
    SoundRequest* m_playingHead = nullptr; // +0x2008
    SoundRequest* m_playingTail = nullptr; // +0x200C
    SoundRequest* m_waiting = nullptr;     // +0x2010
};

SoundQueue& Requests();   // 0x010A8C40

// Reference to an engine audio bus object; AddRef bumps its use count
// (bus + 0xB2), Release goes through its virtual slot 10.
void BusAddRef(AudioBus* bus);
void BusRelease(AudioBus* bus);
void SetRequestBusA(SoundParams& params, AudioBus* bus);
void SetRequestBusB(SoundParams& params, AudioBus* bus);
void CopySoundParams(SoundParams& dst, const SoundParams& src);

// ---------------------------------------------------------------------------
// Banks, streams and start-up
// ---------------------------------------------------------------------------
struct LoadedBank {
    uint32_t bank = 0;          // library bank id
    void* fileData = nullptr;   // file image kept while the bank is loaded
};
void UnloadBank(LoadedBank* bank);
void StartStream(const uint32_t* stream, uint32_t arg);
bool IsStreamPlaying(SoundHandle h);
// Allocation hook used by the bank loader; tracks the audio memory total.
void* AudioAlloc(uint32_t size);
void AudioFree(void* data);
uint32_t AudioMemoryUsed();

// File callbacks of the sound library (AudioFileCallbacks.cpp): 0 on
// success, a negative library error code otherwise.
// The signatures are those of snd::file::FileInterface.
int32_t AudioFileOpen(const char* path, int32_t* handle, int32_t deadlineMs, int32_t priority, int32_t userContext);
// Returns the new position.
int64_t AudioFileSeek(int32_t handle, int64_t offset, int32_t whence, int32_t userContext);
int32_t AudioFileRead(int32_t handle, void* buffer, uint64_t size, uint32_t* bytesRead, int32_t deadlineMs,
                      int32_t priority, int32_t userContext);
int32_t AudioFileClose(int32_t handle, int32_t userContext);

// Asynchronous stream file callbacks (AudioFileCallbacks.cpp). The library
// streams from up to kAudioAsyncFiles files at a time (its file index), each
// with up to kAudioAsyncReads reads in flight (its bitstream index). Every
// operation is queued on the I/O scheduler with the stream's priority and a
// deadline in milliseconds, and polled with the matching Is*Complete call.
constexpr int kAudioAsyncFiles = 36;
constexpr int kAudioAsyncReads = 16;
// 0 when the open was queued (*request receives the file record the library
// passes back to the other calls), -2 otherwise (*request is -1).
int32_t AudioAsyncOpen(const char* path, intptr_t* request, int32_t deadlineMs, int32_t priority,
                       int32_t userContext, int32_t fileIndex);
// 1 once the open finished (or none is pending), 0 while it runs.
int32_t AudioAsyncIsOpenComplete(intptr_t request, int32_t userContext, int32_t fileIndex);
// 0 when the file has no read in flight, -2 otherwise (the oldest one is
// dropped).
int32_t AudioAsyncOpenBitstream(intptr_t request, int32_t userContext, int32_t fileIndex);
// 0 when the read was queued, -4 otherwise.
int32_t AudioAsyncRead(intptr_t request, void* buffer, uint32_t size, int64_t offset, int32_t deadlineMs,
                       int32_t priority, int32_t userContext, int32_t fileIndex, int32_t readIndex);
// 1 when the read completed in full (or none is pending), 0 while it runs,
// -4 after a short read.
int32_t AudioAsyncIsReadComplete(intptr_t request, int32_t userContext, int32_t fileIndex, int32_t readIndex);
// Cancels every read of the file; 0.
int32_t AudioAsyncCloseBitstream(intptr_t request, int32_t userContext, int32_t fileIndex);
// Drops a pending open and queues the close of the file: 0, or -5 when the
// close could not be queued.
int32_t AudioAsyncClose(intptr_t request, int32_t userContext, int32_t fileIndex);
// Installs these callbacks (and the synchronous ones) in the sound library.
void InstallAudioFileInterface();

// Points the VO stream root at the current voice language.
void UpdateVoiceOverPath();
// Opens the audio output and starts the sound library.
bool AudioInit();

} // namespace audio
} // namespace sly

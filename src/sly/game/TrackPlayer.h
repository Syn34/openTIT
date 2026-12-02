// openTIT - The level's track player (game world +0x1281F8, 0x48 bytes,
// constructor 0x0031F6D8, code 0x0031D4A4-0x0032120C).
//
// It plays the level's animation sets (LevelParams::AnimSets): scenery that
// scrolls past along straight tracks, as seen from a moving train or boat.
// Each "layer" is a lane with its own speed; each "SET" holds groups of
// geometry (copied a number of times, with death triggers attached) that
// travel along their lane from a start point to an end point, fading in
// and out. A sequence lists the SETs to play in turn, each for a time; a
// lane is kept filled with runs of the current SET's groups.
#pragma once

#include "sly/game/LevelParams.h"
#include "ape/container/ApeTSortedMap.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>
#include <deque>

namespace ape::world { class ApeObj; }
namespace sly::objects { class DeathTrigger; }

namespace sly {

class TrackPlayer;
struct TrackLane;
struct TrackItem;

// A fixed-capacity queue (the console's ring buffers: begin, end, write,
// read, capacity and count words).
template <class T>
struct TrackRing {
    std::deque<T> items;
    uint32_t capacity = 0;
    bool Full() const { return items.size() >= capacity; }
    bool PushBack(const T& value)
    {
        if (Full())
            return false;
        items.push_back(value);
        return true;
    }
};

// One placed copy of a group's geometry with its triggers (0x2C bytes).
struct TrackCopy {
    struct Trigger {                           // 0x20 bytes
        ape::Vec3 offset{};                    // +0x00 from the copy
        objects::DeathTrigger* trigger = nullptr;   // +0x10
    };
    explicit TrackCopy(uint32_t capacity) : objects(capacity), triggers(capacity) {}
    // Moves the objects to the frame's position and the triggers to their
    // offsets (0x0031D4A4).
    void Place(const ape::Matrix34& frame);

    ape::ApeTArray<ape::world::ApeObj*> objects;   // +0x00 clones of the group's geometry
    ape::ApeTArray<Trigger> triggers;              // +0x14
    TrackItem* item = nullptr;                     // +0x28
};

// A group travelling down its lane: its copies, how far it has come and its
// fade (0x2C bytes).
struct TrackRun {
    enum Fade : int32_t { kFadingIn = 0, kShown = 1, kFadingOut = 2, kGone = 3 };
    // Starts the run: `behind` is where the run in front of it is (or
    // `atStart` for an empty lane), `instant` skips the fade in (0x0031D740).
    void Start(float behind, TrackItem* owner, TrackLane* way, bool atStart, bool instant);
    // Moves on by the lane's speed; false once gone (0x0031DCC0).
    bool Update(float dt);
    // Hides the copies and switches their triggers off (0x0031DB24).
    void Stop();
    void SetAlpha(uint8_t alpha);

    ape::ApeTArray<TrackCopy*> copies{4};      // +0x00
    TrackItem* item = nullptr;                 // +0x14
    TrackLane* lane = nullptr;                 // +0x18
    float distance = 0.0f;                     // +0x1C along the track from its start point
    float fadeTime = 0.0f;                     // +0x20
    float fadeTimer = 0.0f;                    // +0x24
    int32_t fade = kShown;                     // +0x28 Fade
};

// A group of a SET on its lane (0x90 bytes): the track it runs on and the
// copies it cycles through.
struct TrackItem {
    TrackItem(const LevelParams::AnimGroup* groupDef, TrackLane* way);
    // Finds the track and makes the copies (0x0031E1D8).
    void Build();
    // Hides every copy and puts them all back in the pool (0x0031EA3C).
    void Reset(bool dropTriggers);
    // The copies' death triggers (0x0031EC38).
    void CreateTriggers();
    // Releases the copies and their objects (0x0031E890).
    void Destroy();
    // The next copy of the pool (cycled round, 0x00320190 inline).
    TrackCopy* TakeCopy();

    ape::ApeTArray<TrackCopy*> copies;         // +0x00
    TrackRing<TrackCopy*> pool;                // +0x14
    ape::Matrix34 frame{};                     // +0x30 at the start point, facing the end point
    ape::Vec3 direction{0.0f, 0.0f, 1.0f, 0.0f};   // +0x70
    float length = 0.0f;                       // +0x80 start point to end point
    const LevelParams::AnimGroup* def = nullptr;   // +0x84
    TrackLane* lane = nullptr;                 // +0x88
};

// A lane (0x20 bytes): batches of runs in the order they started.
struct TrackLane {
    using Batch = ape::ApeTArray<TrackRun*>;
    explicit TrackLane(const LevelParams::AnimLayer* layerDef);
    // Frees every run (0x0031E040).
    void Clear();

    TrackRing<Batch*> batches;                 // +0x00
    const LevelParams::AnimLayer* def = nullptr;   // +0x18
    bool running = false;                      // +0x1C bit 31
};

// A SET (0x18 bytes): its groups.
struct TrackGroup {
    explicit TrackGroup(const LevelParams::AnimSet* setDef) : def(setDef) {}
    // One item per group whose lane exists (0x0031F44C).
    void Build(TrackPlayer& player);

    ape::ApeTArray<TrackItem*> items{4};       // +0x00
    const LevelParams::AnimSet* def = nullptr; // +0x14
};

class TrackPlayer {
public:
    enum Flags : uint32_t {
        kFlag_SpawnPending = 0x80000000u,   // the current step has no duration: spawn at once
        kFlag_Fade         = 0x40000000u,   // the pending spawn fades in
        kFlag_ForceUpdate  = 0x20000000u,   // update even when stopped
    };

    explicit TrackPlayer(const LevelParams::AnimSets& sets);   // 0x0031F6D8
    ~TrackPlayer();
    // Builds the lanes and SETs and resets (0x0031FB90).
    void Start();
    // Every SET's triggers (0x003200B4).
    void LevelStart();
    // Frees everything (0x0031FEE8).
    void Destroy();
    // Back to the start of `sequence` (the default for 0) (0x0031F968).
    void Reset(bool dropTriggers, uint32_t sequence);
    // Index of a sequence, 0 when unknown (0x0031F8EC).
    uint32_t FindSequence(uint32_t name) const;
    // Duration of step `index` of the current sequence (0x0031F8AC).
    float StepDuration(uint32_t index) const;
    // Picks a sequence without resetting the lanes (the WorldTrack script command).
    void SelectSequence(uint32_t name);
    // Moves the lanes on and plays the sequence (0x00320E68).
    void Update(float dt);

    TrackLane* FindLane(uint32_t name);
    TrackGroup* FindGroup(uint32_t name);

    float speed = 1.0f;                        // +0x40 playback speed (0 stops)

private:
    // Starts the current step's groups on every lane, behind what runs
    // there (0x00320190).
    void SpawnStep(bool instant);
    // Counts the step down; on to the next step(s) when it runs out
    // (0x00320708).
    void AdvanceStep(float dt, bool instant);
    // Starts `count` more rounds of the current step on one lane (0x003208B0).
    void Refill(TrackLane* lane, int count, bool instant);
    // A run of `item` behind the lane's last batch.
    TrackRun* NewRun(TrackItem* item, TrackLane* lane, float behind, bool atStart, bool instant);
    const LevelParams::SequenceStep* CurrentStep() const;

    ape::ApeTSortedMap<TrackLane*> lanes;      // +0x00
    ape::ApeTSortedMap<TrackGroup*> groups;    // +0x18
    const LevelParams::AnimSets* sets = nullptr;   // +0x30
    uint32_t sequence = 0;                     // +0x34
    uint32_t step = 0;                         // +0x38
    float stepTimer = 0.0f;                    // +0x3C
    uint32_t flags = 0;                        // +0x44 Flags
};

} // namespace sly

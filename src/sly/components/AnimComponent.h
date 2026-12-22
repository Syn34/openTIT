// openTIT - <Anim> component (type 2, vtable 0x00B1C880, 0x1C4 bytes).
//
// Connects an entity to its animation set: on construction it takes an anim
// set slot (AnimClipManager) for its set and every parent set, it keeps the
// entity's animation controller and the names of up to eight animation
// layers with their last known state, and it owns the sounds the animations
// attached to the entity (stopped when they end or the component goes away).
#pragma once

#include "sly/entity/Entity.h"
#include "sly/game/AudioSystem.h"

#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape::anim { class AnimSet; struct AnimClipDef; struct AnimClipEvent; struct AnimSetSlot; }

namespace sly {
namespace anim { class AnimController; class AnimLayer; }
namespace components {

struct AnimComponentDesc;

class AnimComponent : public entity::EntityComponent {
public:
    static constexpr int kMaxLayers = 8;
    static constexpr uint32_t kMaxSounds = 8;

    // State kept per animation layer (0x28 bytes).
    struct LayerSlot {
        uint32_t anim = 0;            // +0x00 layer (clip) name hash
        const ape::anim::AnimClipDef* clip = nullptr; // +0x04
        float eventTime = 0.0f;       // +0x08 local time the events were last run for
        float time = 0.0f;            // +0x0C local time at the last refresh
        const char* playAnimName = nullptr;   // +0x10 animation the clip resolved to
        uint32_t playAnimHash = 0;    // +0x14
        float controlValue = 0.0f;    // +0x18 control value of a blend clip
        const ape::anim::AnimSet* clipSet = nullptr;   // +0x1C set (or parent) the clip was found in
        bool done = false;            // +0x20 finished at the last refresh
        uint32_t loops = 0;           // +0x24 completed loops at the last refresh
    };
    // A sound started by an animation (+0x180).
    struct AttachedSound {
        audio::VoiceId voice = 0;
        uint32_t tag = 0;             // NOTE: caller supplied, meaning unknown
    };

    // 0x00260464.
    explicit AnimComponent(const AnimComponentDesc* desc);
    // 0x00297900 / 0x00297B54: releases the anim set slots and stops the sounds.
    ~AnimComponent() override;
    // Slot 4 (0x002977B4): releases the anim set slots and stops the sounds.
    void ResetState() override;
    // Slot 6 (0x00297E00): drops finished sounds (skipped for a zero step).
    void Update(float dt) override;
    // Slot 7 (0x00297E38): nothing.
    void PostUpdate(float dt) override;

    // 0x002980AC: takes the owner's controller (building its layers from the
    // anim tree when it has none yet) and records up to eight layer names.
    void SetController(anim::AnimController* controller);
    // 0x00297E3C: name hash of the anim set of the current slot (0 = none).
    uint32_t CurrentSetName() const;
    // 0x00298B44: the current anim set (or one of its parents) has `clip`.
    bool HasClip(uint32_t clip) const;
    // 0x00298874: the layer slot of `anim` holds a looping clip.
    bool IsLoopingLayer(uint32_t anim) const;
    // 0x00298D98: records the state of the layer `anim` in its slot.
    void RefreshLayerSlot(uint32_t anim);

    // 0x00276EC0: plays the clip `clip` on the layer `anim` (the
    // controller's first layer when there is no such layer) with `speed`,
    // from `startTime`, blending over `blendTime`; with `duration` > 0 the
    // speed is chosen so that the rest of the clip takes that long. Sounds
    // attached for the layer (any layer for ~0u) are stopped first.
    // `skeletonMap` names the skeleton map the layer is retargeted through
    // (0 = none); `easeCurve` / `weightList` go to AnimLayer::Play.
    bool PlayClip(float speed, float startTime, float blendTime, float duration, uint32_t clip, uint32_t anim,
                  bool loop, uint32_t skeletonMap, int easeCurve = -1, uint32_t weightList = 0);
    // 0x00298270: plays the clip `clip` additively on the layer `anim` as its
    // secondary control (weighted by field_17C). False when there is no
    // controller or clip. NOTE: the last argument is not used.
    bool PlayAdditive(uint32_t clip, uint32_t anim, bool loop, uint32_t unused);
    // Queries and controls by layer (0 = default layer); a missing layer reads as
    // done / time 0.
    void StopSecondary(uint32_t anim);                       // 0x00298748
    void SetLayerTime(float time, bool normalized, uint32_t anim);   // 0x00276A20
    float LayerSpeed(uint32_t anim) const;                   // 0x00276AD8
    float LayerDuration(uint32_t anim) const;                // 0x00276B40
    void SetLayerSpeed(float speed, uint32_t anim);          // 0x00276E4C
    bool IsDone(uint32_t anim, bool countLoops) const;       // 0x0029879C
    // Name hash of the clip held by the layer slot of `anim` (0 when none).
    uint32_t SlotClipName(uint32_t anim) const;
    bool IsSecondaryDone(uint32_t anim, bool countLoops) const; // 0x00298808
    void ResetLoops(uint32_t anim);                          // 0x002988EC
    float Progress(uint32_t anim) const;                     // 0x00298948 time / length
    float LayerTime(bool normalized, uint32_t anim) const;   // 0x002989D8
    // 0x00298AC8: root motion of the layer `anim` over `dt` into `out`
    // (left alone without a controller or such a layer).
    void LayerRootMotion(float dt, ape::Matrix34& out, uint32_t anim) const;

    // 0x00254438: handle of the anim set slot the component holds for the
    // set `setName` (0 when it holds none).
    uint32_t SlotHandleForSet(uint32_t setName) const;
    // 0x00297EDC: makes `setName` the current anim set; slots are taken for
    // the set and its parents up to the first one already held.
    void SetAnimSet(uint32_t setName);
    // 0x00298EE4: refreshes the slots of the controller's first eight layers.
    void RefreshLayerSlots();
    // 0x00254814: stops the layer `anim` (and the sounds attached for it,
    // every sound for ~0u), runs its clip's end events and forgets the clip.
    void StopLayer(uint32_t anim);
    // 0x002775A8: plays the clip named `clip` of the current anim set on the
    // layer `anim`: the set resolves it to one animation (or two blended by
    // `controlValue`), the start events of the clip run afterwards. Clips the
    // set does not know are played as plain animations. `speedScale` scales
    // the clip's speed; a non-zero `blendTime` is replaced by the clip's
    // blend-in; `duration` > 0 fits the playback into that time.
    // `listener` is the skeleton map name hash for clips the set does not
    // know; `easeCurve` / `weightList` likewise only apply to those (a set
    // clip uses its blend type and channel map unless `weightList` is set).
    bool PlayAnim(float speedScale, float blendTime, float controlValue, float duration, uint32_t clip,
                  uint32_t anim, bool loop, int listener, int easeCurve = -1, uint32_t weightList = 0);
    // 0x0029817C: the same with the clip given by name.
    bool PlayAnimByName(float speedScale, float blendTime, float controlValue, float duration, const char* clip,
                        uint32_t anim, bool loop, int listener);
    // 0x00277210: plays two animations on the layers `animA` and `animB`
    // (weights `weightA` / `weightB`), the second one's speed matched to the
    // first one's length; without both layers only `clipA` plays on a new
    // layer. Sounds attached for `animA` (every sound for ~0u) stop first.
    bool PlayBlend(float weightA, float weightB, float speed, float blendTime, float startTime, uint32_t clipA,
                   uint32_t clipB, uint32_t animA, uint32_t animB, bool loop, uint32_t skeletonMapA,
                   uint32_t skeletonMapB, int easeCurve = -1);

    // 0x00299674: runs the timed events of the clips playing on the
    // controller's first eight layers.
    void RunTimedEvents();
    // 0x00299050: the events of the clip on layer `anim` whose time (or
    // percentage, loop count or float value) was passed since the last call.
    void RunLayerTimedEvents(uint32_t anim);

    // 0x002983C0: plays the clip named `clip` of the current anim set
    // additively on the layer `anim` (PlayAdditive for clips the set does
    // not know).
    bool PlayAdditiveAnim(uint32_t clip, uint32_t anim, bool loop);

    // 0x00298C10: plays `sound` at the owner's position (positional flag
    // added to `params`) and keeps the voice with `tag` in `sounds` (at
    // most eight; a ninth only warns). Returns the voice (0 for none).
    audio::VoiceId AttachSound(const audio::SoundName* sound, audio::SoundParams* params, uint32_t tag);

    uint32_t animSetName = 0;                // +0x18 "set"
    void* animTree = nullptr;                // +0x1C "tree"
    uint32_t currentSlot = 0;                // +0x20 anim set slot handle of the set itself
    anim::AnimController* controller = nullptr;  // +0x24
    LayerSlot layers[kMaxLayers];            // +0x28
    ape::ApeTArray<uint32_t> setSlots;       // +0x168 slot handles of the set and its parents
    float field_17C = 1.0f;                  // +0x17C
    AttachedSound sounds[kMaxSounds];        // +0x180
    uint32_t soundCount = 0;                 // +0x1C0

private:
    anim::AnimLayer* Layer(uint32_t anim) const;
    LayerSlot* FindSlot(uint32_t anim);
public:
    const LayerSlot* FindSlot(uint32_t anim) const;
private:
    void ReleaseSetSlots();
    // The set slot record of a handle (null when stale).
    const ape::anim::AnimSetSlot* SetSlot(uint32_t handle) const;
    // 0x00276BA4 / 0x00254564: the events of the clip on layer `anim` that
    // fire when it starts (int trigger <= 0) or ends (bool trigger).
    void RunStartEvents(uint32_t anim);
    void RunEndEvents(uint32_t anim);
    // Walks the events of the clip on `slot`, looking each one up through
    // the set and its parents.
    template <class Pred>
    void RunClipEvents(const LayerSlot& slot, const ape::anim::AnimSetSlot* setSlot, Pred matches);
    // 0x00254210: runs the knowledge result an anim event refers to.
    static void RunEventResult(const ape::anim::AnimSetSlot& setSlot, const ape::anim::AnimClipEvent& event);
    void StopAllSounds();
    // 0x00297BA8: forgets the voices whose sound request has ended.
    void UpdateSounds();
};

} // namespace components
} // namespace sly

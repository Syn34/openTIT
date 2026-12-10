// openTIT - <Anim> component (type 2, vtable 0x00B1C880).
#include "sly/components/AnimComponent.h"
#include "sly/game/AudioVoices.h"

#include <algorithm>
#include <cmath>

#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"

#include "sly/knowledge/Knowledge.h"

#include "ape/anim/ApeAnimClip.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"

namespace sly {
namespace components {

namespace {

// The clip named `clip` in `set` or the nearest parent that has one
// (the console recurses through the parents).
// @func 0x00760C54 FindClipInSet
// @func 0x007606C0 FindClipInSet (overload reporting the set)
const ape::anim::AnimClipDef* FindClipInSet(const ape::anim::AnimSet* set, uint32_t clip,
                                            const ape::anim::AnimSet** foundIn = nullptr)
{
    for (; set; set = set->parent) {
        if (set->clips) {
            if (const ape::anim::AnimClipDef* found = *set->clips->Find(clip)) {
                if (foundIn)
                    *foundIn = set;
                return found;
            }
        }
    }
    return nullptr;
}

} // namespace

// @func 0x00260464 AnimComponent::AnimComponent
AnimComponent::AnimComponent(const AnimComponentDesc* desc)
    : EntityComponent(desc), animSetName(desc->animSet), animTree(FindAnimTree(desc->animTree)),
      setSlots(4)
{
    // One anim set slot for the set and each of its parents; the set's own
    // slot is the current one.
    ape::anim::AnimClipManager* clips = GameAnimClipManager();
    bool first = true;
    for (ape::anim::AnimSet* set = clips ? clips->FindSet(animSetName) : nullptr; set; set = set->parent) {
        // NOTE: the console passes the owner entity as the slot's user value;
        // the port's 32-bit field cannot hold a pointer.
        uint32_t handle = 0;
        clips->AcquireSlot(ape::anim::AnimSetSlotRequest{ set, 0 }, &handle);
        setSlots.PushBack(handle);
        if (first) {
            first = false;
            currentSlot = handle;
        }
    }
}

void AnimComponent::ReleaseSetSlots()
{
    ape::anim::AnimClipManager* clips = GameAnimClipManager();
    for (uint32_t handle : setSlots) {
        if (clips)
            clips->ReleaseSlot(handle);
    }
}

void AnimComponent::StopAllSounds()
{
    while (soundCount > 0) {
        audio::StopVoice(sounds[0].voice, true);
        --soundCount;
        sounds[0] = sounds[soundCount];
        sounds[soundCount] = AttachedSound{};
    }
}

// @func 0x00297900 AnimComponent::~AnimComponent
// @func 0x00297B54 AnimComponent::~AnimComponent (deleting)
AnimComponent::~AnimComponent()
{
    ReleaseSetSlots();
    StopAllSounds();
}

// @func 0x002977B4 AnimComponent::ResetState
void AnimComponent::ResetState()
{
    // NOTE: the handles stay in the array (the console does the same).
    ReleaseSetSlots();
    StopAllSounds();
}

// @func 0x00297E00 AnimComponent::Update
void AnimComponent::Update(float dt)
{
    if (dt >= 1e-5f || dt <= -1e-5f)
        UpdateSounds();
}

// @func 0x00297BA8 AnimComponent::UpdateSounds
void AnimComponent::UpdateSounds()
{
    for (uint32_t i = 0; i < soundCount; ++i) {
        audio::SoundParams params;
        if (audio::UpdateVoiceParams(sounds[i].voice, &params))
            continue;
        audio::StopVoice(sounds[i].voice, true);
        --soundCount;
        sounds[i] = sounds[soundCount];
        sounds[soundCount] = AttachedSound{};
        --i;
    }
}

// @func 0x00297E38 AnimComponent::PostUpdate
void AnimComponent::PostUpdate(float) {}

// @func 0x002980AC AnimComponent::SetController
void AnimComponent::SetController(anim::AnimController* controller_)
{
    controller = controller_;
    if (!controller)
        return;
    if (!controller->layers || controller->layers->Count() == 0)
        AnimControllerBuildLayers(controller, animTree);
    if (!controller->layers)
        return;
    for (uint32_t i = 0; i < controller->layers->Count() && i < uint32_t(kMaxLayers); ++i)
        layers[i].anim = (*controller->layers)[i]->anim;
}

// @func 0x00297E3C AnimComponent::CurrentSetName
uint32_t AnimComponent::CurrentSetName() const
{
    ape::anim::AnimClipManager* clips = GameAnimClipManager();
    if (!clips || (currentSlot & 0xFFFF) == 0)
        return 0;
    const ape::anim::AnimSetSlot* slot = clips->slots.Get(currentSlot);
    return slot && slot->set ? slot->set->nameHash : 0;
}

// @func 0x00298B44 AnimComponent::HasClip
bool AnimComponent::HasClip(uint32_t clip) const
{
    ape::anim::AnimClipManager* clips = GameAnimClipManager();
    if (!clips || (currentSlot & 0xFFFF) == 0)
        return false;
    const ape::anim::AnimSetSlot* slot = clips->slots.Get(currentSlot);
    return slot && slot->set && FindClipInSet(slot->set, clip) != nullptr;
}

// @func 0x002541C0 AnimComponent::FindSlot
AnimComponent::LayerSlot* AnimComponent::FindSlot(uint32_t anim)
{
    for (LayerSlot& slot : layers) {
        if (slot.anim == anim)
            return &slot;
    }
    return nullptr;
}

const AnimComponent::LayerSlot* AnimComponent::FindSlot(uint32_t anim) const
{
    return const_cast<AnimComponent*>(this)->FindSlot(anim);
}

anim::AnimLayer* AnimComponent::Layer(uint32_t anim) const
{
    return controller ? controller->FindLayer(anim) : nullptr;
}

// @func 0x00298874 AnimComponent::IsLoopingLayer
bool AnimComponent::IsLoopingLayer(uint32_t anim) const
{
    const LayerSlot* slot = FindSlot(anim);
    if (!slot || !slot->clip)
        return false;
    return (slot->clip->flags & ape::anim::kClip_Loop) != 0;
}

// @func 0x00298D98 AnimComponent::RefreshLayerSlot
void AnimComponent::RefreshLayerSlot(uint32_t anim)
{
    LayerSlot* slot = FindSlot(anim);
    if (!slot)
        return;
    anim::AnimLayer* layer = Layer(anim);
    slot->done = layer ? layer->IsDone(false) : true;
    slot->time = layer ? layer->LocalTime() : 0.0f;
    slot->loops = layer ? layer->OverflowCount() : 0;
}

// Debug switch 0x0105AE90: clips start without blending.
static bool s_noAnimBlend = false;

// @func 0x00276EC0 AnimComponent::PlayClip
bool AnimComponent::PlayClip(float speed, float startTime, float blendTime, float duration, uint32_t clip,
                             uint32_t animName, bool loop, uint32_t skeletonMap, int easeCurve,
                             uint32_t weightList)
{
    for (uint32_t i = 0; i < soundCount; ++i) {
        if (sounds[i].tag != animName && animName != ~0u)
            continue;
        audio::StopVoice(sounds[i].voice, true);
        --soundCount;
        sounds[i] = sounds[soundCount];
        sounds[soundCount] = AttachedSound{};
        --i;
    }
    auto* binding = controller ? static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(clip)) : nullptr;
    if (!binding)
        return false;   // NOTE: the console warns with the owner's name
    if (s_noAnimBlend)
        blendTime = 0.0f;
    anim::AnimLayer* layer = controller->FindLayer(animName);
    if (!layer) {
        layer = controller->Play(binding, speed, blendTime, startTime, loop, skeletonMap, easeCurve, weightList);
    } else {
        layer->Play(binding, speed, blendTime, startTime, loop, easeCurve, weightList);
    }
    layer->SetSkeletonMap(skeletonMap);
    if (duration > 0.0f) {
        const float fitted = (layer->Duration() - startTime) / duration;
        if (anim::AnimLayer* named = controller->FindLayer(animName))
            named->SetPlaybackSpeed(fitted);
    }
    return true;
}

// @func 0x00298270 AnimComponent::PlayAdditive
bool AnimComponent::PlayAdditive(uint32_t clip, uint32_t anim, bool loop, uint32_t /*unused*/)
{
    auto* binding = controller ? static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(clip)) : nullptr;
    if (!binding)
        return false;   // NOTE: the console warns with the owner's name
    anim::AnimLayer* layer = controller->FindLayer(anim);
    if (!layer)
        return true;    // NOTE: warns as well, but reports success
    binding->blendHint = anim::HkaAnimationBinding::kBlend_Additive;
    // NOTE: the caller's fourth argument lands in an unused register; no
    // bone weight list is applied.
    layer->AddSecondaryControl(binding, loop, 1.0f, 0.0f, 0);
    layer->SetSecondaryMasterWeight(field_17C);
    return true;
}

const ape::anim::AnimSetSlot* AnimComponent::SetSlot(uint32_t handle) const
{
    ape::anim::AnimClipManager* clips = GameAnimClipManager();
    if (!clips || (handle & 0xFFFF) == 0)
        return nullptr;
    return clips->slots.Get(handle);
}

// @func 0x00254438 AnimComponent::SlotHandleForSet
uint32_t AnimComponent::SlotHandleForSet(uint32_t setName) const
{
    for (uint32_t handle : setSlots) {
        const ape::anim::AnimSetSlot* slot = SetSlot(handle);
        if (slot && slot->set && slot->set->nameHash == setName)
            return handle;
    }
    return 0;
}

// @func 0x00297EDC AnimComponent::SetAnimSet
void AnimComponent::SetAnimSet(uint32_t setName)
{
    if (setName == CurrentSetName())
        return;
    if (uint32_t held = SlotHandleForSet(setName)) {
        currentSlot = held;
        return;
    }
    ape::anim::AnimClipManager* clips = GameAnimClipManager();
    if (!clips)
        return;
    // The set and its parents up to the first one already held get a slot;
    // the requested set's slot becomes the current one.
    uint32_t name = setName;
    while (SlotHandleForSet(name) == 0) {
        ape::anim::AnimSet* set = clips->FindSet(name);
        if (!set)
            return;
        // NOTE: the console passes the owner entity as the slot's user value.
        uint32_t handle = 0;
        clips->AcquireSlot(ape::anim::AnimSetSlotRequest{ set, 0 }, &handle);
        setSlots.PushBack(handle);
        if (name == setName)
            currentSlot = handle;
        if (!set->parent)
            return;
        name = set->parent->nameHash;
    }
}

// @func 0x00298EE4 AnimComponent::RefreshLayerSlots
void AnimComponent::RefreshLayerSlots()
{
    const ape::anim::AnimSetSlot* slot = SetSlot(currentSlot);
    if (!slot || !slot->set || !controller || !controller->layers)
        return;
    for (uint32_t i = 0; i < controller->layers->Count() && i < uint32_t(kMaxLayers); ++i)
        RefreshLayerSlot((*controller->layers)[i]->anim);
}

namespace {

// The knowledge list of a library handle (index << 16 | serial), or null.
knowledge::KnowledgeData* KnowledgeListData(uint32_t handle)
{
    knowledge::KnowledgeLibrary* library = knowledge::Library();
    const uint16_t serial = uint16_t(handle & 0xFFFF);
    const uint32_t index = handle >> 16;
    if (!library || serial == 0 || index >= uint32_t(library->capacity))
        return nullptr;
    if (!library->used[index] || library->serial[index] != serial || !library->slots[index])
        return nullptr;
    return library->slots[index]->data.get();
}

constexpr int32_t kEntry_StandaloneResult = 9;   // knowledge entry type of an anim event's result

} // namespace

// @func 0x00254210 AnimComponent::RunEventResult
// The set slot's copy of the anim set's knowledge list holds one standalone
// result per anim event; the event's user data is its entry index.
void AnimComponent::RunEventResult(const ape::anim::AnimSetSlot& setSlot, const ape::anim::AnimClipEvent& event)
{
    knowledge::KnowledgeData* list = KnowledgeListData(setSlot.userData);
    if (!list)
        return;
    const int16_t index = int16_t(event.userData);
    if (index >= int16_t(list->entryCount))
        return;
    knowledge::KEntry* entry = list->Entry(index);
    if (!entry || entry->type != kEntry_StandaloneResult)
        return;
    knowledge::KRef* ref = &entry->result.ref;
    knowledge::KRuntime* runtime = knowledge::CauseRuntime(ref, list);
    if (!runtime || (runtime->flags & 0x8000u))
        return;
    const knowledge::KResultType& type = knowledge::g_resultTypes[ref->type];
    if (type.field_18)
        type.field_18(ref, list);
    type.execute(ref, list);
    if (type.reset)
        type.reset(ref, list);
}

template <class Pred>
void AnimComponent::RunClipEvents(const LayerSlot& slot, const ape::anim::AnimSetSlot* setSlot, Pred matches)
{
    const ape::anim::AnimClipDef* clip = slot.clip;
    if (!clip || !setSlot)
        return;
    for (uint32_t i = 0; i < clip->eventCount; ++i) {
        ape::anim::AnimClipEvent* event = ape::anim::GetClipEvent(clip, int(i), setSlot->set->pool);
        // A clip inherited from a parent set keeps its events in the
        // parent's pool; the parent's slot runs them.
        while (!event && setSlot && setSlot->set->parent) {
            ape::anim::AnimSet* parent = setSlot->set->parent;
            event = ape::anim::GetClipEvent(clip, int(i), parent->pool);
            const uint32_t handle = SlotHandleForSet(parent->nameHash);
            if ((handle & 0xFFFF) == 0)
                break;
            setSlot = SetSlot(handle);
        }
        if (!setSlot)
            return;
        if (event && matches(*event))
            RunEventResult(*setSlot, *event);
    }
}

// @func 0x00276BA4 AnimComponent::RunStartEvents
void AnimComponent::RunStartEvents(uint32_t anim)
{
    const LayerSlot* slot = FindSlot(anim);
    if (!slot)
        return;
    RunClipEvents(*slot, SetSlot(currentSlot), [slot](const ape::anim::AnimClipEvent& event) {
        return event.animHash == slot->playAnimHash && event.trigger == ape::anim::AnimClipEvent::kTrigger_Int &&
               event.intValue < 1;
    });
}

// @func 0x00254564 AnimComponent::RunEndEvents
void AnimComponent::RunEndEvents(uint32_t anim)
{
    const LayerSlot* slot = FindSlot(anim);
    if (!slot)
        return;
    RunClipEvents(*slot, SetSlot(currentSlot), [slot](const ape::anim::AnimClipEvent& event) {
        return event.trigger == ape::anim::AnimClipEvent::kTrigger_Bool &&
               (event.animHash == 0 || event.animHash == slot->playAnimHash);
    });
}

// @func 0x00254814 AnimComponent::StopLayer
void AnimComponent::StopLayer(uint32_t anim)
{
    for (uint32_t i = 0; i < soundCount; ++i) {
        if (sounds[i].tag != anim && anim != ~0u)
            continue;
        audio::StopVoice(sounds[i].voice, true);
        --soundCount;
        sounds[i] = sounds[soundCount];
        sounds[soundCount] = AttachedSound{};
        --i;
    }
    if (anim::AnimLayer* layer = Layer(anim))
        layer->Stop(false);
    RunEndEvents(anim);
    if (LayerSlot* slot = FindSlot(anim)) {
        slot->clip = nullptr;
        slot->clipSet = nullptr;
    }
}

// @func 0x00277210 AnimComponent::PlayBlend
bool AnimComponent::PlayBlend(float weightA, float weightB, float speed, float blendTime, float startTime,
                              uint32_t clipA, uint32_t clipB, uint32_t animA, uint32_t animB, bool loop,
                              uint32_t skeletonMapA, uint32_t skeletonMapB, int easeCurve)
{
    for (uint32_t i = 0; i < soundCount; ++i) {
        if (sounds[i].tag != animA && animA != ~0u)
            continue;
        audio::StopVoice(sounds[i].voice, true);
        --soundCount;
        sounds[i] = sounds[soundCount];
        sounds[soundCount] = AttachedSound{};
        --i;
    }
    if (!controller)
        return false;
    auto* bindingA = static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(clipA));
    if (!bindingA)
        return false;
    auto* bindingB = static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(clipB));
    if (!bindingB)
        return false;
    if (s_noAnimBlend)
        blendTime = 0.0f;
    anim::AnimLayer* layerA = controller->FindLayer(animA);
    anim::AnimLayer* layerB = layerA ? controller->FindLayer(animB) : nullptr;
    if (!layerA || !layerB) {
        if (anim::AnimLayer* layer =
                controller->Play(bindingA, speed, blendTime, startTime, loop, skeletonMapA, easeCurve, 0))
            layer->SetSkeletonMap(skeletonMapA);
        return true;
    }
    layerA->Play(bindingA, speed, blendTime, startTime, loop, easeCurve, 0);
    layerA->effectiveWeight = weightA;
    layerA->weight = weightA;
    layerA->SetSkeletonMap(skeletonMapA);
    layerB->Play(bindingB, speed, blendTime, startTime, loop, easeCurve, 0);
    layerB->effectiveWeight = weightB;
    layerB->weight = weightB;
    layerB->SetSkeletonMap(skeletonMapB);
    // The second animation keeps pace with the first.
    layerB->SetPlaybackSpeed(layerB->Duration() / (speed * layerA->Duration()));
    return true;
}

// @func 0x002775A8 AnimComponent::PlayAnim
bool AnimComponent::PlayAnim(float speedScale, float blendTime, float controlValue, float duration, uint32_t clip,
                             uint32_t animName, bool loop, int listener, int easeCurve,
                             uint32_t weightList)
{
    LayerSlot* slot = FindSlot(animName);
    ape::anim::AnimPlayDesc desc{};
    ape::anim::AnimPlayContext ctx{};
    const ape::anim::AnimSetSlot* setSlot = SetSlot(currentSlot);
    const ape::anim::AnimSet* clipSet = nullptr;
    const ape::anim::AnimClipDef* clipDef =
        setSlot && setSlot->set ? FindClipInSet(setSlot->set, clip, &clipSet) : nullptr;
    if (!controller)
        return false;

    if (!slot || !clipDef) {
        if (slot) {
            slot->clip = nullptr;
            slot->clipSet = nullptr;
        }
        return PlayClip(speedScale, 0.0f, blendTime, duration, clip, animName, loop, uint32_t(listener), easeCurve,
                        weightList);
    }

    // The previous clip of the layer ends.
    RunEndEvents(animName);
    if (clipDef->flags & ape::anim::kClip_ControlDriven) {
        ape::anim::AnimClipManager* clips = GameAnimClipManager();
        if (clips && clipDef->controlType >= 0 && uint32_t(clipDef->controlType) < clips->controlTypeCount)
            ctx.controlValue = controlValue;
        else
            ape::TempFormat("Unknown Anim ctrl value type pass used!");
    }
    setSlot->set->PlayClip(clipDef, desc, ctx, listener);
    ape::anim::AnimPlayAnim& first = desc.anims[0];
    if (first.flag2A) {
        // Start somewhere random in the animation.
        if (auto* binding = static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(first.animHash)))
            first.startTime = binding->animation->duration * ape::RandomUnit(ape::g_gameRandom);
    }
    if (desc.flags & ape::anim::AnimPlayDesc::kDesc_Failed)
        return false;

    slot->clip = desc.clip;
    slot->clipSet = clipSet;
    slot->time = 0.0f;
    if (desc.animCount < 1 || desc.animCount > 2)
        return false;

    // NOTE: a clip with a sync type starts with a zero speed (the sync
    // drives it); the owner applies root motion for clips that force their
    // animation position.
    auto noteClip = [&]() {
        slot->controlValue = ctx.controlValue;
        slot->playAnimName = first.animName;
        slot->playAnimHash = first.animHash;
        if (desc.clip->syncType != -1)
            first.speed = 0.0f;
        if (desc.clip->flags & ape::anim::kClip_ForceSyncAnimPos)
            owner->flags |= entity::kEnt_RootMotion;
        else
            owner->flags &= ~uint32_t(entity::kEnt_RootMotion);
    };
    if (desc.animCount == 2) {
        noteClip();
        PlayBlend(1.0f, desc.anims[1].weight, first.speed, first.blendIn, first.startTime, first.animHash,
                  desc.anims[1].animHash, 0, desc.blendParam, first.loop, first.mapHash, desc.anims[1].mapHash,
                  first.blendType);
    }
    noteClip();
    if (blendTime != 0.0f)
        blendTime = first.blendIn;
    if (!PlayClip(first.speed * speedScale, first.startTime, blendTime, duration, first.animHash, animName,
                  first.loop, first.mapHash, first.blendType, weightList ? weightList : desc.clip->channelMapHash))
        return false;
    if (clipDef->flags & ape::anim::kClip_ScaleExtMotion)
        owner->flags2 |= entity::kEnt2_RootMotionObjectScale;
    else
        owner->flags2 &= ~uint16_t(entity::kEnt2_RootMotionObjectScale);
    RunStartEvents(animName);
    return true;
}

// @func 0x00299050 AnimComponent::RunLayerTimedEvents
void AnimComponent::RunLayerTimedEvents(uint32_t anim)
{
    LayerSlot* slot = FindSlot(anim);
    if (!slot || slot->done)
        return;
    anim::AnimLayer* layer = Layer(anim);
    const float now = layer ? layer->LocalTime() : 0.0f;
    slot->eventTime = now;
    const ape::anim::AnimClipDef* clip = slot->clip;
    if (!clip || clip->eventCount == 0)
        return;
    const ape::anim::AnimSetSlot* setSlot =
        slot->clipSet ? SetSlot(SlotHandleForSet(slot->clipSet->nameHash)) : nullptr;
    const float before = slot->time;
    const float length = layer ? layer->Duration() : 0.0f;
    const int loops = layer ? int(layer->OverflowCount()) : 0;
    const int newLoops = loops - int(slot->loops);
    if (now == before)
        return;

    // The local time windows passed since the last refresh: one window
    // within the same loop, or the rest of the old loop plus the start of
    // the new one (the other way round when playing backwards). Float
    // triggers compare against the absolute time over all loops.
    const float loopStart = float(loops) * length;
    float firstLo, firstHi, secondLo = 0.0f, secondHi = 0.0f, absLo, absHi;
    if (newLoops == 0) {
        if (std::fabs(now - before) < 1e-5f)
            return;
        firstLo = std::min(before, now);
        firstHi = std::max(before, now);
        absLo = loopStart + firstLo;
        absHi = loopStart + firstHi;
    } else {
        const float loopEnd = float(newLoops) * length + loopStart;
        if (newLoops > 0) {
            firstLo = before;
            firstHi = length;
            secondLo = 0.0f;
            secondHi = now;
            absLo = loopStart + before;
            absHi = loopEnd + now;
        } else {
            firstLo = 0.0f;
            firstHi = before;
            secondLo = now;
            secondHi = length;
            absLo = loopEnd + now;
            absHi = loopStart + before;
        }
    }

    auto eventTimeOf = [length](const ape::anim::AnimClipEvent& event) {
        const float t = event.trigger == ape::anim::AnimClipEvent::kTrigger_Time ? event.time
                                                                                 : length * event.percentage * 0.01f;
        return t < 0.0f ? 0.0f : t;
    };
    const bool clipLoops = (clip->flags & ape::anim::kClip_Loop) != 0;
    RunClipEvents(*slot, setSlot, [&](const ape::anim::AnimClipEvent& event) {
        if (event.animHash != 0 && event.animHash != slot->playAnimHash)
            return false;
        switch (event.trigger) {
        case ape::anim::AnimClipEvent::kTrigger_Int:
            return newLoops != 0 && event.intValue == loops + newLoops;
        case ape::anim::AnimClipEvent::kTrigger_Time:
        case ape::anim::AnimClipEvent::kTrigger_Percentage: {
            const float t = eventTimeOf(event);
            if (t >= firstLo && (t < firstHi || firstHi >= length))
                return true;
            return newLoops != 0 && clipLoops && t >= secondLo && (t < secondHi || length <= secondHi);
        }
        case ape::anim::AnimClipEvent::kTrigger_Float:
            return event.floatValue >= absLo && event.floatValue < absHi;
        default:
            return false;
        }
    });
}

// @func 0x00299674 AnimComponent::RunTimedEvents
void AnimComponent::RunTimedEvents()
{
    const ape::anim::AnimSetSlot* slot = SetSlot(currentSlot);
    if (!slot || !slot->set || !controller)
        return;
    // NOTE: class bits 28-29 of the owner are cleared first; events set
    // them again (meaning unknown).
    owner->classBits &= ~uint64_t(0x30000000u);
    if (!controller->layers)
        return;
    for (uint32_t i = 0; i < controller->layers->Count() && i < uint32_t(kMaxLayers); ++i)
        RunLayerTimedEvents((*controller->layers)[i]->anim);
}

// @func 0x0029817C AnimComponent::PlayAnimByName
bool AnimComponent::PlayAnimByName(float speedScale, float blendTime, float controlValue, float duration,
                                   const char* clip, uint32_t anim, bool loop, int listener)
{
    return PlayAnim(speedScale, blendTime, controlValue, duration, ape::HashNameNoCase(clip), anim, loop, listener);
}

// @func 0x002983C0 AnimComponent::PlayAdditiveAnim
bool AnimComponent::PlayAdditiveAnim(uint32_t clip, uint32_t anim, bool loop)
{
    const LayerSlot* slot = FindSlot(anim);
    if (!controller)
        return false;
    const ape::anim::AnimSetSlot* setSlot = SetSlot(currentSlot);
    const ape::anim::AnimClipDef* clipDef = setSlot && setSlot->set ? FindClipInSet(setSlot->set, clip) : nullptr;
    if (!clipDef || !slot)
        return PlayAdditive(clip, anim, loop, 0);
    if (clipDef->flags & ape::anim::kClip_ControlDriven) {
        ape::anim::AnimClipManager* clips = GameAnimClipManager();
        if (!clips || clipDef->controlType < 0 || uint32_t(clipDef->controlType) >= clips->controlTypeCount)
            ape::TempFormat("Unknown Anim ctrl value type pass used!");
    }
    ape::anim::AnimPlayDesc desc{};
    ape::anim::AnimPlayContext ctx{};
    setSlot->set->PlayClip(clipDef, desc, ctx, -1);
    anim::AnimLayer* layer = controller->FindLayer(anim);
    auto* binding = layer ? static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(desc.anims[0].animHash))
                          : nullptr;
    if (!binding)
        return false;
    binding->blendHint = anim::HkaAnimationBinding::kBlend_Additive;
    layer->AddSecondaryControl(binding, loop, 1.0f, 0.0f, 0);
    layer->SetSecondaryMasterWeight(field_17C);
    return true;
}

// @func 0x00276A20 AnimComponent::SetLayerTime
void AnimComponent::SetLayerTime(float time, bool normalized, uint32_t anim)
{
    anim::AnimLayer* layer = Layer(anim);
    if (!layer)
        return;
    if (normalized) {
        const float length = layer->Duration();
        time = length > 1e-5f ? length * time : 1.0f;
    }
    layer->SetLocalTime(time);
}

// @func 0x00276AD8 AnimComponent::LayerSpeed
float AnimComponent::LayerSpeed(uint32_t anim) const
{
    anim::AnimLayer* layer = Layer(anim);
    return layer ? layer->PlaybackSpeed() : 0.0f;
}

// @func 0x00276B40 AnimComponent::LayerDuration
float AnimComponent::LayerDuration(uint32_t anim) const
{
    anim::AnimLayer* layer = Layer(anim);
    return layer ? layer->Duration() : 0.0f;
}

// @func 0x00276E4C AnimComponent::SetLayerSpeed
void AnimComponent::SetLayerSpeed(float speed, uint32_t anim)
{
    if (anim::AnimLayer* layer = Layer(anim))
        layer->SetPlaybackSpeed(speed);
}

// @func 0x00298748 AnimComponent::StopSecondary
void AnimComponent::StopSecondary(uint32_t anim)
{
    if (anim::AnimLayer* layer = Layer(anim))
        layer->StopSecondary();
}

// Inline on the console (FindSlot and the clip's name hash).
uint32_t AnimComponent::SlotClipName(uint32_t anim) const
{
    const LayerSlot* slot = FindSlot(anim);
    return slot && slot->clip ? slot->clip->nameHash : 0;
}

// @func 0x00298AC8 AnimComponent::LayerRootMotion
void AnimComponent::LayerRootMotion(float dt, ape::Matrix34& out, uint32_t anim) const
{
    if (!controller)
        return;
    if (anim::AnimLayer* layer = controller->FindLayer(anim))
        entity::AnimLayerRootMotion(layer, dt, out);
}

// @func 0x0029879C AnimComponent::IsDone
bool AnimComponent::IsDone(uint32_t anim, bool countLoops) const
{
    anim::AnimLayer* layer = Layer(anim);
    return layer ? layer->IsDone(countLoops) : true;
}

// @func 0x00298808 AnimComponent::IsSecondaryDone
bool AnimComponent::IsSecondaryDone(uint32_t anim, bool countLoops) const
{
    anim::AnimLayer* layer = Layer(anim);
    return layer ? layer->IsSecondaryDone(countLoops) : true;
}

// @func 0x002988EC AnimComponent::ResetLoops
void AnimComponent::ResetLoops(uint32_t anim)
{
    if (anim::AnimLayer* layer = Layer(anim))
        layer->SetOverflowCount(0);
}

// @func 0x00298948 AnimComponent::Progress
float AnimComponent::Progress(uint32_t anim) const
{
    anim::AnimLayer* layer = Layer(anim);
    return layer ? layer->LocalTime() / layer->Duration() : 0.0f;
}

// @func 0x002989D8 AnimComponent::LayerTime
float AnimComponent::LayerTime(bool normalized, uint32_t anim) const
{
    anim::AnimLayer* layer = Layer(anim);
    if (!layer)
        return 0.0f;
    const float time = layer->LocalTime();
    if (!normalized)
        return time;
    const float length = layer->Duration();
    return length > 1e-5f ? time / length : 1.0f;
}

// @func 0x00298C10 AnimComponent::AttachSound
audio::VoiceId AnimComponent::AttachSound(const audio::SoundName* sound, audio::SoundParams* params, uint32_t tag)
{
    if (!sound)
        return 0;
    if (soundCount >= kMaxSounds) {
        const char* ownerName = owner ? owner->GetDebugName() : "[UNKNOWN]";
        ape::TempFormat("Too many sounds attached to %s anim comp - %s will not play", ownerName,
                        audio::SoundNameDebugString(sound));
        return 0;
    }
    const ape::Vec3& position = owner->Position();
    params->position[0] = position.x;
    params->position[1] = position.y;
    params->position[2] = position.z;
    params->flags |= audio::kPlay_Positional;
    const audio::VoiceId voice = audio::PlaySoundWithParams(sound, params);
    if (voice != 0) {
        sounds[soundCount].voice = voice;
        sounds[soundCount].tag = tag;
        ++soundCount;
    }
    return voice;
}

} // namespace components
} // namespace sly

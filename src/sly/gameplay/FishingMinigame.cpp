// openTIT - The fishing and fencing minigames' set-up and the fishing game's
// fish and catch handling (see MinigameClasses.h).
#include "sly/gameplay/MinigameClasses.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/game/GameMath.h"
#include "sly/camera/CameraModes.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/hud/HudManager.h"

#include <cmath>

namespace sly {
namespace gameplay {

namespace {

// Script states of the fishing game. NOTE: names unknown.
constexpr uint32_t kFishSwimSlow = 0x002237D4u;
constexpr uint32_t kFishSwimFast = 0x7B2E3209u;
constexpr uint32_t kTrackBandStates[3] = {0x623497B4u, 0x37E2E82Cu, 0x68D46DA2u};
constexpr uint32_t kCatchLanded = 0x7CA1A33Fu;
constexpr uint32_t kCatchLandedLast = 0x096F2755u;   // director script, enough fish landed
constexpr uint32_t kCatchLost = 0xB690EBCEu;
constexpr uint32_t kCatchSnapped = 0xF8AD2842u;
constexpr uint32_t kCatchTooFast = 0x6236A6FAu;
// Lost while in a tracking band (none for the last band).
constexpr uint32_t kEscapeStates[3] = {0x6AA200A6u, 0x6AA2031Eu, 0xE99C2A70u};

ape::ApeAnimScriptInstance* ScriptOf(entity::Entity* entity)
{
    return entity ? static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript()) : nullptr;
}

void SetScriptStateOf(entity::Entity* entity, uint32_t state)
{
    if (ape::ApeAnimScriptInstance* script = ScriptOf(entity))
        script->SetStateAndUpdate(state);
}

} // namespace

// @func 0x003D8B34 FencingMinigame::FencingMinigame
// NOTE: the meaning of flags1C bit 3 is unknown.
FencingMinigame::FencingMinigame(SlyGame* gameIn, const void* configIn, uint32_t scriptLibraryIn,
                                 uint32_t scriptNameIn, void* ownerIn)
    : Minigame(gameIn, scriptLibraryIn, scriptNameIn, ownerIn), config(configIn)
{
    flags1C |= 0x8u;
}

// @func 0x003B3148 FishingMinigame::FishingMinigame
// NOTE: the meaning of flags1C bit 4 is unknown.
FishingMinigame::FishingMinigame(SlyGame* gameIn, const goals::FishingConfig* configIn, uint32_t scriptLibraryIn,
                                 void* ownerIn)
    : Minigame(gameIn, scriptLibraryIn, configIn->lifetimeScript, ownerIn), field_38(0x20), config(configIn)
{
    flags1C |= 0x10u;
}

// @func 0x003B6F68 FishingMinigame::SetHudHidden
void FishingMinigame::SetHudHidden(bool hidden)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    Minigame::SetHudHidden(hidden);
    if (hidden)
        hud::ShowTextByName(-1.0f, config->capture_521131D6, nullptr, true, false, nullptr, kNoTint);
    else
        hud::ShowByName(config->capture_521131D6, true, true, false);
}

// @func 0x003B3298 FishingMinigame::UpdateFishAnimation
void FishingMinigame::UpdateFishAnimation()
{
    if (!fish)
        return;
    const ape::Vec3 v = fish->GetVelocity();
    const bool fast = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) >= config->speedThreshold;
    const uint32_t clip = fast ? config->fish_708ACE28 : config->fish_BC0FA89F;
    const uint32_t state = fast ? kFishSwimFast : kFishSwimSlow;

    if (clip) {
        auto* anim = static_cast<components::AnimComponent*>(fish->GetCharacterComponent());
        if (anim && anim->IsDone(0, false))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0);
    }
    if (holdFishScript)
        return;
    ape::ApeAnimScriptInstance* script = ScriptOf(fish);
    if (!script || !script->IsFinished(false))
        return;
    const ape::ApeAnimScriptState* current = script->GetState();
    if (!current || current->GetNameHash() != state)
        script->SetStateAndUpdate(state);
}

// @func 0x003B4D24 FishingMinigame::SetTrackBand
// The bands are bounded by the configured threshold percents; a pull at or
// below the lowest bound is in no band, one above the highest in band 3
// (which has no state of its own).
// NOTE: the console reads the lowest bound from the word before the
// threshold table, which the goal's parser leaves zero.
void FishingMinigame::SetTrackBand(float percent)
{
    int band = -1;
    float bound = 0.0f;
    while (band < 3 && percent > bound) {
        ++band;
        if (band < 3)
            bound = config->trackThresholds[band];
    }
    if (band == -1 || band == trackBand)
        return;
    trackBand = band;
    if (band > 2)
        return;
    const uint32_t state = kTrackBandStates[band];
    SetScriptStateOf(fish, state);
    if (hooked)
        SetScriptStateOf(hooked->entity, state);
    if (script)
        script->SetStateAndUpdate(state);
}

// @func 0x003B4A44 FishingMinigame::EndCatch
// The capture element is put away. Landed, the fish and the catch play the
// landed state and the director script too, or its final state once the
// configured number of fish has been landed. Lost, each first plays the
// lost state and then the reason: snapped, too fast, or the band's escape.
void FishingMinigame::EndCatch(bool caught, bool snapped, bool tooFast)
{
    hud::ShowByName(config->capture_B908B96B, true, true, false);
    const uint32_t escape = (trackBand >= 0 && trackBand <= 2) ? kEscapeStates[trackBand] : 0u;
    const uint32_t reason = snapped ? kCatchSnapped : (tooFast ? kCatchTooFast : escape);
    auto play = [&](ape::ApeAnimScriptInstance* target, uint32_t landedState) {
        if (!target)
            return;
        if (caught) {
            target->SetStateAndUpdate(landedState);
        } else {
            target->SetStateAndUpdate(kCatchLost);
            target->SetStateAndUpdate(reason);
        }
    };

    play(ScriptOf(fish), kCatchLanded);
    holdFishScript = 0;
    if (hooked)
        play(ScriptOf(hooked->entity), kCatchLanded);
    const uint32_t needed = static_cast<uint32_t>(config->general_E2AB5482);
    play(script, catches < needed ? kCatchLanded : kCatchLandedLast);

    trackBand = -1;
    hooked = nullptr;
}

// @func 0x003B5388 FishingMinigame::PublishTrackValue
void FishingMinigame::PublishTrackValue()
{
    constexpr uint32_t kVar_Track = 0xE965B9B4u;
    constexpr uint32_t kState_Track = 0xAAC9DC92u;
    auto publish = [this](ape::ApeAnimScriptInstance* target) {
        if (!target)
            return;
        ape::ApeAnimScriptVar* var = target->FindVar(kVar_Track);
        if (var && var->GetType() == ape::AnimScriptVarType::Float)
            static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(config->track_E965B9B4);
        target->SetStateAndUpdate(kState_Track);
    };
    publish(ScriptOf(fish));
    if (hooked)
        publish(ScriptOf(hooked->entity));
    publish(script);
}

// @func 0x003B6420 FishingMinigame::UpdateCamera
void FishingMinigame::UpdateCamera(float dt)
{
    constexpr float kSettled = 1e-5f;
    camera::FixedCameraMode* mode = cameraMode;
    if (!mode)
        return;
    float targetFov = hooked ? config->camera_0460BCBD : config->fov;
    if (std::fabs(mode->fov - targetFov) >= kSettled)
        targetFov = ApproachExp(mode->fov, targetFov, config->fovInterp, dt);
    mode->fov = targetFov;

    ape::Matrix34 view = mode->transform;
    const ape::Vec3 offset = {config->cameraOffset[0], config->cameraOffset[1], config->cameraOffset[2], 0.0f};
    ape::Vec3 focus{};
    ape::Matrix34TransformPoint(focus, offset, fish ? fish->transform : ape::world::kWorldIdentity);
    // The point of the camera's view line through the focus at the
    // camera's height.
    const ape::Vec3& axis = view.zAxis;
    const float along = (view.translation.y - focus.y) / axis.y;
    const ape::Vec3 target = {focus.x + axis.x * along, focus.y + axis.y * along, focus.z + axis.z * along, 0.0f};
    const ape::Vec3& at = view.translation;
    if (std::fabs(target.x - at.x) >= kSettled || std::fabs(at.y - target.y) >= kSettled ||
        std::fabs(at.z - target.z) >= kSettled) {
        ape::Vec3 moved{};
        ApproachExp3(moved, config->panInterp, dt, at, target);
        view.translation = {moved.x, moved.y, moved.z, view.translation.pad};
    }
    mode->transform = view;
}

} // namespace gameplay
} // namespace sly

// openTIT - Input mover: the end of an interaction (0x001DB784; see
// ActorVariants.h).
#include "sly/entity/ActorVariants.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/hud/HudManager.h"

namespace sly {
namespace entity {

namespace {
// Script states of the mover. NOTE: names unknown.
constexpr uint32_t kScript_Released = ape::NameHash("Disengage");
constexpr uint32_t kScript_Held = ape::NameHash("Reset");
constexpr uint32_t kScript_OnResetDone = ape::NameHash("OnResetDone");
constexpr uint32_t kScript_Drained = ape::NameHash("onResetComplete");
constexpr uint32_t kScript_Filled = ape::NameHash("postInput");
constexpr int kState_Filled = 6;
constexpr int kState_Released = 5;
constexpr uint32_t kDefFlag_UserCarriesMover = 1u << 26;
} // namespace

// @func 0x001D85C0 InputMoverActor::DrainPoints
void InputMoverActor::DrainPoints(float dt)
{
    if (points > 0.0f)
        points -= dt * control.field_08;
    if (points <= 0.0f) {
        if (scriptState == kScript_Held) {
            if (animScript) {
                animScript->SetStateAndUpdate(kScript_OnResetDone);
                animScript->SetStateAndUpdate(kScript_Drained);
            }
            scriptState = kScript_Drained;
        }
        points = 0.0f;
    }
    ShowFill();
}

void InputMoverActor::ShowFill()
{
    const float ratio = MaxPoints() > 0.0f ? points / MaxPoints() : 0.0f;
    if (!meter)
        return;
    meter->SetFloat(ratio);
    if (animScript)
        animScript->Update(1.0f / 60.0f);
}

// @func 0x001DA010 InputMoverActor::UpdateStickFill
void InputMoverActor::UpdateStickFill(float dt)
{
    constexpr uint32_t kStick_KeepGoingA = 0x40000000u;   // NOTE: names unknown
    constexpr uint32_t kStick_KeepGoingB = 0x20000000u;
    const uint32_t stickFlags = control.stick.flags40;
    if ((stickFlags & (kStick_KeepGoingA | kStick_KeepGoingB)) || points < MaxPoints()) {
        DrainPoints(dt);
        return;
    }
    const auto* moverDef = static_cast<const InputMoverActorDef*>(def);
    if (Entity* user = InteractionUser(EntityInteraction(this))) {
        EntityComponent* userComponent = user->GetComponent0D();
        flags25C = (flags25C & ~0x10000000u) | (userComponent->enabled ? 0x10000000u : 0u);
        userComponent->SetOption(false);
    }
    EntitySetState(this, 0, kState_Filled);
    hud::ShowByName(moverDef->field_1E8, true, false, false);
    if (scriptState != kScript_Filled) {
        if (animScript) {
            if (scriptState == kScript_Held)
                animScript->SetStateAndUpdate(kScript_OnResetDone);
            animScript->SetStateAndUpdate(kScript_Filled);
        }
        scriptState = kScript_Filled;
    }
    ShowFill();
}

// @func 0x001DB784 InputMoverActor::InteractionEnd
void InputMoverActor::InteractionEnd(bool completed)
{
    const auto* moverDef = static_cast<const InputMoverActorDef*>(def);
    EntityComponent* interaction = EntityInteraction(this);
    if (Entity* user = InteractionUser(interaction)) {
        if (moverDef->moverFlags & kDefFlag_UserCarriesMover)
            DetachChild(user);
        else
            user->DetachChild(this);
        EntityComponent* userComponent = user->GetComponent0D();
        flags25C = (flags25C & ~0x10000000u) | (userComponent->enabled ? 0x10000000u : 0u);
        userComponent->SetOption(false);
    }
    if (EntityGetState(this, 0) < kState_Released) {
        EntitySetState(this, 0, kState_Released);
        if (scriptState != kScript_Released) {
            if (animScript) {
                if (scriptState == kScript_Held)
                    animScript->SetStateAndUpdate(kScript_OnResetDone);
                animScript->SetStateAndUpdate(kScript_Released);
            }
            scriptState = kScript_Released;
        }
        flags25C = (flags25C & ~0x08000000u) | (completed ? 0x08000000u : 0u);
    }
    hud::ShowByName(moverDef->field_1E8, true, false, false);
    InteractionClearFlag20(interaction);
}

} // namespace entity
} // namespace sly

#include "sly/camera/CameraMode.h"
#include "sly/entity/GameCamera.h"

namespace sly {
namespace entity {

// @func 0x001D81F0 InputMoverActor::StopUsing
void InputMoverActor::StopUsing(bool held)
{
    constexpr uint32_t kScript_LetGo2 = ape::NameHash("endInput");
    constexpr uint32_t kDefFlag_WithdrawOnLetGo = 1u << 25;
    const auto* moverDef = static_cast<const InputMoverActorDef*>(def);
    EntityComponent* interaction = EntityInteraction(this);
    if (Entity* user = InteractionUser(interaction)) {
        if (moverDef->moverFlags & kDefFlag_UserCarriesMover)
            DetachChild(user);
        else
            user->DetachChild(this);
        if (GameCamera* camera = MainGameCamera()) {
            const float blend = held ? field_1E0[3] : field_1E0[2];
            const uint32_t cameraKind = flags25C >> 30;
            if (cameraKind == 2) {
                for (camera::CameraMode* mode = camera->TopMode(); mode; mode = camera->ModeBelow(mode)) {
                    if (mode == animCameraMode) {
                        camera->animBlendTime = blend;
                        camera->SetActive(false);
                        camera->animBlendTime = -1.0f;
                        break;
                    }
                }
            } else if (cameraKind == 1 && cameraMode) {
                camera->RemoveMode(blend, cameraMode);
                delete cameraMode;
                cameraMode = nullptr;
            }
        }
    }
    hud::ShowByName(moverDef->field_1E8, true, false, false);
    auto enterScript = [this](uint32_t wanted) {
        if (scriptState == wanted)
            return;
        if (animScript) {
            if (scriptState == kScript_Held)
                animScript->SetStateAndUpdate(kScript_OnResetDone);
            animScript->SetStateAndUpdate(wanted);
        }
        scriptState = wanted;
    };
    if (!held) {
        EntitySetState(this, 0, 8);
        if (moverDef->moverFlags & kDefFlag_WithdrawOnLetGo)
            InteractionWithdraw(interaction);
        else
            InteractionFinish(interaction);
        enterScript(kScript_LetGo2);
    } else {
        EntitySetState(this, 0, 7);
        InteractionFinish(interaction);
        enterScript(kScript_Held);
    }
    flags25C &= ~0x08000000u;
}

} // namespace entity
} // namespace sly

#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/camera/CameraModes.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kScript_BlendIn = ape::NameHash("moveToInput");
constexpr uint32_t kScript_Snapped = ape::NameHash("preInput");
constexpr uint32_t kScriptVar_User = ape::NameHash("Inputter");
constexpr uint32_t kScriptVar_UserSide = 0x55420520u;
constexpr int kState_BlendIn = 2;
constexpr int kState_Snapped = 3;
} // namespace

// @func 0x001DAAF8 InputMoverActor::InteractionBegin
bool InputMoverActor::InteractionBegin(Entity* user)
{
    const auto* moverDef = static_cast<const InputMoverActorDef*>(def);
    const bool deadUser = !user || !(user->flags & kEnt_Alive) || (user->flags >> 24) == 0xFFu;
    if (deadUser) {
        StopUsing(false);
        return true;
    }

    // The mover's camera.
    if (GameCamera* camera = MainGameCamera()) {
        const uint32_t cameraKind = flags25C >> 30;
        if (cameraKind == 2) {
            camera->animBlendTime = field_1E0[1];
            camera->SetActive(true);
            camera->animBlendTime = -1.0f;
            animCameraMode = camera->animMode;
        } else if (cameraKind == 1) {
            // The placed view (field_1D0 Euler angles, field_1C0 position, in
            // the mover's space), looking back along its z axis.
            // NOTE: the console builds the rotation inline; the Euler order is
            // assumed to be QuatFromEuler's.
            ape::Quat rotation;
            ape::QuatFromEuler(field_1D0.x, field_1D0.y, field_1D0.z, rotation);
            ape::Matrix34 view;
            ape::Matrix34FromQuat(view, rotation, field_1C0);
            for (ape::Vec3* axis : {&view.xAxis, &view.zAxis}) {
                axis->x = -axis->x;
                axis->y = -axis->y;
                axis->z = -axis->z;
            }
            ape::Matrix34PostMultiply(view, transform);
            cameraMode = new camera::FixedCameraMode(camera, view, field_1E0[0], nullptr);
            camera->PushMode(field_1E0[1], cameraMode, false);
        }
    }

    // Tell the script who is using the mover and from which side.
    if (animScript) {
        ape::ApeAnimScriptVar* var = animScript->FindVar(kScriptVar_User);
        if (var && var->GetType() == ape::AnimScriptVarType::Object)
            static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(user->object);
        var = animScript->FindVar(kScriptVar_UserSide);
        if (var && var->GetType() == ape::AnimScriptVarType::Float) {
            ape::Vec3 local = user->Position();
            ape::Matrix34InvTransformPointInPlace(local, transform);
            static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(local.x);
        }
    }

    const bool userIsChild = (moverDef->moverFlags & kDefFlag_UserCarriesMover) != 0;
    EntityChildLink link(userIsChild ? user : this);
    link.flags |= kChild_RestoreState;

    ape::Quat target;
    ape::QuatFromEuler(moverDef->field_160.x, moverDef->field_160.y, moverDef->field_160.z, target);
    uint32_t wantedScript;
    if (moverDef->field_1A0 > 0.0f) {
        SetState(0, kState_BlendIn);
        // Start from where the user stands relative to the mover; state 2
        // blends towards the definition's attachment.
        ape::Matrix34 moverInverse;
        ape::Matrix34InverseRigid(moverInverse, transform);
        ape::Matrix34 relative = user->transform;
        ape::Matrix34PostMultiply(relative, moverInverse);
        ape::Quat current;
        ape::QuatFromMatrix34(current, relative);
        if (auto* blend = reinterpret_cast<AttachBlend*>(StateData(0))) {
            blend->fromRotation = current;
            blend->toRotation = target;
            blend->fromOffset = {relative.translation.x, relative.translation.y, relative.translation.z, 0.0f};
            blend->toOffset = {moverDef->field_150.x, moverDef->field_150.y, moverDef->field_150.z, 0.0f};
        }
        link.rotation = current;
        link.offset = relative.translation;
        wantedScript = kScript_BlendIn;
    } else {
        link.rotation = target;
        link.offset = moverDef->field_150;
        SetState(0, kState_Snapped);
        wantedScript = kScript_Snapped;
    }
    if (scriptState != wantedScript) {
        if (animScript) {
            if (scriptState == kScript_Held)
                animScript->SetStateAndUpdate(kScript_OnResetDone);
            animScript->SetStateAndUpdate(wantedScript);
        }
        scriptState = wantedScript;
    }

    if (userIsChild)
        AttachChild(link);
    else
        user->AttachChild(link);
    return true;
}

} // namespace entity
} // namespace sly

#include "sly/game/SlyGame.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/AppRuntime.h"
#include "ape/input/ApeInputDevice.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

void InputMoverActor::EnterScriptState(uint32_t wanted)
{
    if (scriptState == wanted)
        return;
    if (animScript) {
        if (scriptState == kScript_Held)
            animScript->SetStateAndUpdate(kScript_OnResetDone);
        animScript->SetStateAndUpdate(wanted);
    }
    scriptState = wanted;
}

// @func 0x001D8718 InputMoverActor::UpdateCrank
void InputMoverActor::UpdateCrank(float dt)
{
    // Script states of the crank. NOTE: names from the order they run in.
    constexpr uint32_t kCrank_Grab = 0xE11E8E77u;
    constexpr uint32_t kCrank_Turning = 0xF9D49679u;
    constexpr uint32_t kCrank_FullTurn = 0xE8220A8Cu;
    constexpr uint32_t kCrank_AfterTurn = 0x9BE2000Eu;
    constexpr uint32_t kCrank_Release = 0x28E81406u;
    constexpr uint32_t kCrank_Released = 0x8F32BC88u;
    constexpr float kTwoPi = 6.2831855f;
    constexpr float kPi = 3.14159265f;
    constexpr float kNoAngle = kTwoPi;
    constexpr uint32_t kCrank_RightStick = 0x80000000u;
    constexpr uint32_t kCrank_Forward = 0x40000000u;

    Entity* user = InteractionUser(EntityInteraction(this));
    if (!user)
        return;

    // A full turn's animation has to end first.
    if (scriptState == kCrank_FullTurn) {
        if (user->IsAnimDone(0, true))
            EnterScriptState(kCrank_AfterTurn);
        return;
    }
    bool canTurn = true;
    if (scriptState == kCrank_Grab) {
        if (user->IsAnimDone(0, true))
            EnterScriptState(kCrank_Turning);
        else
            canTurn = false;
    }
    if (scriptState == kCrank_Release) {
        if (user->IsAnimDone(0, true))
            EnterScriptState(kCrank_Released);
        else
            canTurn = false;
    }

    // The stick of the user's pad.
    const int player = int8_t(user->flags >> 24);
    const AppPlayer& pad = g_game->players[player].Pad();
    const bool right = (control.mode3.flags18 & kCrank_RightStick) != 0;
    const float sx = pad.GetAnalog(right ? ape::input::kAnalog_RightX : ape::input::kAnalog_LeftX);
    const float sy = pad.GetAnalog(right ? ape::input::kAnalog_RightY : ape::input::kAnalog_LeftY);
    const float angle = std::atan2(sy, sx);
    const float pushSq = sx * sx + sy * sy;

    bool fullTurn = false;
    if (field_254 != kNoAngle) {
        if (pushSq < control.mode3.rangeSq) {
            // Let go of the stick.
            if (scriptState == kCrank_Turning)
                EnterScriptState(kCrank_Release);
            field_258 = 0.0f;
        } else {
            if (scriptState != kCrank_Grab && scriptState != kCrank_Turning && scriptState != kCrank_FullTurn &&
                scriptState != kCrank_Release) {
                if (MaxPoints() > shownPoints)
                    EnterScriptState(kCrank_Grab);
                canTurn = false;
            }
            // The turn since the last frame, wrapped into [-pi, pi] and
            // counted in the crank's direction.
            float delta = angle - field_254;
            const float half = delta >= 0.0f ? kPi : -kPi;
            delta += half;
            delta = delta - std::trunc(delta / kTwoPi) * kTwoPi - half;
            if (!(control.mode3.flags18 & kCrank_Forward))
                delta = -delta;
            field_258 = (delta < 0.0f && field_258 < 0.0f) ? 0.0f : field_258 + delta;
            if (field_258 > kTwoPi && canTurn) {
                EnterScriptState(kCrank_FullTurn);
                fullTurn = true;
                field_258 = 0.0f;
            }
        }
    }
    field_254 = angle;

    // A full turn adds field_14 to the target points.
    shownPoints = std::clamp(shownPoints + (fullTurn ? control.mode3.field_14 : 0.0f), 0.0f, MaxPoints());
    StepPoints(dt);
}

void InputMoverActor::StepPoints(float dt)
{
    constexpr uint32_t kScript_Done = ape::NameHash("OnComplete");
    constexpr uint32_t kFill_Keep = 0x40000000u;       // flags40 bit 30: never completes
    constexpr uint32_t kFill_Release = 0x20000000u;    // flags40 bit 29: completes as "released"
    const auto* moverDef = static_cast<const InputMoverActorDef*>(def);
    const float maxPoints = MaxPoints();
    if (points != shownPoints) {
        const float step = control.field_04 * dt;
        const float gap = shownPoints - points;
        const float move = gap > 0.0f ? std::min(step, gap) : std::max(-step, gap);
        points = std::clamp(points + move, 0.0f, maxPoints);
    }
    if (meter)
        meter->SetFloat(maxPoints > 0.0f ? points / maxPoints : 0.0f);
    if ((control.stick.flags40 & kFill_Keep) || points < maxPoints)
        return;

    // Full: the user lets go.
    Entity* user = InteractionUser(EntityInteraction(this));
    if (!user)
        return;
    if (moverDef->moverFlags & kDefFlag_UserCarriesMover)
        DetachChild(user);
    else
        user->DetachChild(this);
    EntityComponent* userComponent = user->GetComponent0D();
    flags25C = (flags25C & ~0x10000000u) | (userComponent->enabled ? 0x10000000u : 0u);
    userComponent->SetOption(false);
    EnterScriptState(kScript_Done);
    if (control.stick.flags40 & kFill_Release) {
        EntitySetState(this, 0, kState_Released);
        EnterScriptState(kScript_Released);
    } else {
        EntitySetState(this, 0, kState_Filled);
        EnterScriptState(kScript_Filled);
    }
    hud::ShowByName(moverDef->field_1E8, true, false, false);
}

// @func 0x001D9028 InputMoverActor::UpdateStickZones
void InputMoverActor::UpdateStickZones(float dt)
{
    enum : int32_t { kZone_None = 0, kZone_Low = 1, kZone_High = 2, kZone_Centre = 3 };
    // Script states per zone. NOTE: names unknown.
    static const uint32_t kPromptScript[4] = {0, 0xD38A3D16u, 0x98E0FE56u, 0xE5D5E208u};
    static const uint32_t kReachedScript[4] = {0, 0xA1420B94u, 0xE8AB6CD4u, 0xCDF9F986u};

    Entity* user = InteractionUser(EntityInteraction(this));
    if (!user)
        return;
    const int player = int8_t(user->flags >> 24);
    const float axis = g_game->players[player].Pad().GetAnalog(control.stick.stick);
    const float* values = control.stick.values;
    const auto perZone = [](const float* table, int32_t zone) {
        return zone >= kZone_Low && zone <= kZone_Centre ? table[zone - 1] : 0.0f;
    };

    if (zoneCooldown > 0.0f) {
        zoneCooldown -= dt;
        if (zoneCooldown <= 0.0f) {
            zoneCooldown = 0.0f;
            if (targetZone >= kZone_Low && targetZone <= kZone_Centre)
                EnterScriptState(kPromptScript[targetZone]);
        }
    }

    const bool low = axis <= -values[0];
    const bool high = axis >= values[0];
    const bool centre = std::fabs(axis) < values[1];
    const int32_t zone = low ? kZone_Low : high ? kZone_High : centre ? kZone_Centre : kZone_None;
    if (zone != stickZone) {
        stickZone = zone;
        zoneHoldTime = perZone(&values[5], zone);
    } else {
        zoneHoldTime -= dt;
    }

    if (shownPoints < MaxPoints() && zoneCooldown <= 0.0f && zoneHoldTime <= 0.0f) {
        const bool counts = targetZone == kZone_High ? (low || centre) : high;
        if (counts) {
            if (low)
                targetZone = kZone_Low;
            else if (high)
                targetZone = kZone_High;
            else if (centre)
                targetZone = kZone_Centre;
            zoneCooldown = perZone(&values[2], targetZone);
            if (timerMeter)
                timerMeter->SetFloat(zoneCooldown);
            if (targetZone >= kZone_Low && targetZone <= kZone_Centre)
                EnterScriptState(kReachedScript[targetZone]);
            shownPoints = std::clamp(shownPoints + perZone(&values[8], targetZone), 0.0f, MaxPoints());
        }
    }
    StepPoints(dt);
}

} // namespace entity
} // namespace sly

#include "sly/entity/Character.h"

namespace sly {
namespace entity {

// @func 0x001D9908 InputMoverActor::UpdatePress
void InputMoverActor::UpdatePress(float dt)
{
    constexpr uint32_t kPress_Down = ape::NameHash("onBtnSpamEnter");
    constexpr uint32_t kPress_Up = ape::NameHash("onBtnSpamExit");
    constexpr uint32_t kPress_Empty = ape::NameHash("onBtnSpamRest");
    constexpr uint32_t kWasPressed = 0x20000000u;    // flags25C bit 29
    constexpr uint32_t kPress_ReleaseWhenIdle = 0x80000000u;

    Entity* user = InteractionUser(EntityInteraction(this));
    if (!user)
        return;
    const auto* moverDef = static_cast<const InputMoverActorDef*>(def);
    const int player = int8_t(user->flags >> 24);
    const bool pressed = (g_game->players[player].Pad().ButtonsPressed() & control.press.buttons) != 0;

    if (control.press.field_20 > 0.0f) {
        // Presses count at most every field_20 seconds.
        if (pressed) {
            if (pressTimer <= 0.0f)
                EnterScriptState(kPress_Down);
            pressTimer = control.press.field_20;
        } else if (pressTimer > 0.0f) {
            pressTimer -= dt;
            if (pressTimer < 0.0f) {
                EnterScriptState(kPress_Up);
                pressTimer = 0.0f;
            }
        }
    } else if (pressed != ((flags25C & kWasPressed) != 0)) {
        EnterScriptState(pressed ? kPress_Down : kPress_Up);
    }
    flags25C = (flags25C & ~kWasPressed) | (pressed ? kWasPressed : 0u);

    if (pressed)
        shownPoints += control.press.field_14;
    else if (shownPoints > 0.0f)
        shownPoints = std::max(shownPoints - control.press.ptsDecay * dt, 0.0f);

    // The shown points follow the target.
    bool empty = false;
    bool full = false;
    if (points != shownPoints) {
        const float dir = shownPoints < points ? -1.0f : 1.0f;
        points += control.field_04 * dt * dir;
        if (points <= 0.0f) {
            points = 0.0f;
            empty = true;
        } else if (points >= MaxPoints()) {
            points = MaxPoints();
            full = true;
        } else if ((dir < 0.0f && shownPoints > points) || (dir > 0.0f && points > shownPoints)) {
            points = shownPoints;
        }
    }
    if (meter)
        meter->SetFloat(MaxPoints() > 0.0f ? points / MaxPoints() : 0.0f);

    if (empty) {
        EnterScriptState(kPress_Empty);
    } else if (full) {
        if (moverDef->moverFlags & kDefFlag_UserCarriesMover)
            DetachChild(user);
        else
            user->DetachChild(this);
        EntityComponent* userComponent = user->GetComponent0D();
        flags25C = (flags25C & ~0x10000000u) | (userComponent->enabled ? 0x10000000u : 0u);
        userComponent->SetOption(false);
        EntitySetState(this, 0, kState_Filled);
        hud::ShowByName(moverDef->field_1E8, true, false, false);
        EnterScriptState(kScript_Filled);
        return;
    }

    // Left empty for field_1C seconds: the user gives up.
    // NOTE: the idle time shares +0x1A8 with the zone mode's cooldown.
    zoneCooldown = points <= 0.0f ? zoneCooldown + dt : 0.0f;
    if (zoneCooldown < control.press.field_1C)
        return;
    zoneCooldown = control.press.field_1C;
    if (control.press.flags24 & kPress_ReleaseWhenIdle) {
        EntitySetState(this, 0, kState_Released);
        EnterScriptState(kScript_Released);
        hud::ShowByName(moverDef->field_1E8, true, false, false);
    } else {
        StopUsing(true);
    }
}

// @func 0x001DA2A0 InputMoverActor::Update
bool InputMoverActor::Update(float dt)
{
    constexpr uint32_t kVar_InputPercent = ape::NameHash("InputPercent");
    constexpr uint32_t kVar_Timer = ape::NameHash("timeInState");
    constexpr uint32_t kScript_Ready = ape::NameHash("initInput");
    constexpr uint32_t kScript_Controls = ape::NameHash("startInput");
    constexpr uint32_t kDefFlag_NoWaitStart = 0x80000000u;    // bit 31
    constexpr uint32_t kDefFlag_NoWaitFilled = 0x40000000u;   // bit 30
    constexpr uint32_t kDefFlag_NoWaitReleased = 0x20000000u; // bit 29
    constexpr uint32_t kCompleted = 0x08000000u;              // flags25C bit 27
    constexpr uint32_t kUserComponentOn = 0x10000000u;        // flags25C bit 28
    constexpr uint32_t kWasPressed = 0x20000000u;             // flags25C bit 29
    constexpr uint32_t kZones_StartLow = 0x80000000u;         // flags40 bit 31
    constexpr uint32_t kType_Character = 0x8u;
    constexpr float kPi = 3.14159265f;
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};          // 0x01164CA4

    if (!ActorEntity::Update(dt))
        return false;
    const auto* moverDef = static_cast<const InputMoverActorDef*>(def);
    Entity* user = InteractionUser(EntityInteraction(this));
    // The user has to finish its animation (true when there is none to wait for).
    const auto userAnimDone = [user]() { return !user || user->IsAnimDone(0, true); };
    // The user gets its component 0x0D back and leaves.
    const auto letGo = [this, user](bool held) {
        if (user)
            user->GetComponent0D()->SetOption((flags25C & kUserComponentOn) != 0);
        StopUsing(held);
        if (user && (user->typeBits[0] & kType_Character))
            static_cast<Character*>(user)->LeaveInteractState();
    };

    switch (GetState(0)) {
    case 0:
        if (animScript) {
            ape::ApeAnimScriptVar* var = animScript->FindVar(kVar_InputPercent);
            if (var && var->GetType() == ape::AnimScriptVarType::Float) {
                meter = static_cast<ape::ApeAnimScriptFloatVar*>(var);
                static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(MaxPoints() > 0.0f ? points / MaxPoints() : 0.0f);
            }
            var = animScript->FindVar(kVar_Timer);
            if (var && var->GetType() == ape::AnimScriptVarType::Float) {
                timerMeter = static_cast<ape::ApeAnimScriptFloatVar*>(var);
                static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(0.0f);
            }
        }
        EnterScriptState(kScript_Ready);
        SetState(0, 1);
        break;
    case 1:
        UpdateStickFill(dt);
        break;
    case 2: {
        // The attachment blends in (eased) over the definition's time.
        const float duration = moverDef->field_1A0;
        float t = duration > 0.0f ? TimeInState(0) / duration : 1.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        if (user) {
            if (EntityChildLink* link = FindChildLink(user)) {
                const auto* blend = reinterpret_cast<const AttachBlend*>(StateData(0));
                t = (ape::FastCos(kPi - t * kPi) + 1.0f) * 0.5f;
                if (blend) {
                    ape::QuatSlerp(link->rotation, blend->fromRotation, blend->toRotation, t);
                    link->offset = {blend->fromOffset.x + (blend->toOffset.x - blend->fromOffset.x) * t,
                                    blend->fromOffset.y + (blend->toOffset.y - blend->fromOffset.y) * t,
                                    blend->fromOffset.z + (blend->toOffset.z - blend->fromOffset.z) * t, 0.0f};
                }
            }
        }
        if (t >= 1.0f) {
            SetState(0, 3);
            EnterScriptState(ape::NameHash("preInput"));
        }
        break;
    }
    case 3:
        if (!(moverDef->moverFlags & kDefFlag_NoWaitStart) && !userAnimDone())
            break;
        if (hud::HudObject* prompt = hud::Find(moverDef->field_1E8))
            prompt->ShowText(-1.0f, moverDef->hudPrompt, true, false, prompt, kNoTint);
        EnterScriptState(kScript_Controls);
        shownPoints = points;
        if (control.mode == InputMoverControl::kMode_Buttons) {
            zoneCooldown = 0.0f;
        } else if (control.mode == InputMoverControl::kMode_Stick) {
            const int32_t first = (control.stick.flags40 & kZones_StartLow) ? 1 : 2;
            stickZone = first;
            targetZone = first;
            zoneHoldTime = 0.0f;
            zoneCooldown = 0.0f;
        }
        flags25C &= ~kWasPressed;
        SetState(0, 4);
        break;
    case 4:
        switch (control.mode) {
        case InputMoverControl::kMode_Buttons:
            UpdatePress(dt);
            break;
        case InputMoverControl::kMode_Stick:
            UpdateStickZones(dt);
            break;
        case InputMoverControl::kMode_Mode3:
            UpdateCrank(dt);
            break;
        default:
            break;
        }
        break;
    case 5:
        DrainPoints(dt);
        if (!(moverDef->moverFlags & kDefFlag_NoWaitReleased) && !(flags25C & kCompleted) && !userAnimDone())
            break;
        letGo(true);
        break;
    case 6:
        if (!(moverDef->moverFlags & kDefFlag_NoWaitFilled) && !userAnimDone())
            break;
        letGo(false);
        break;
    case 7:
        SetState(0, 1);
        InteractionSetOffer(EntityInteraction(this), 0);
        break;
    default:
        break;
    }
    return true;
}

} // namespace entity
} // namespace sly

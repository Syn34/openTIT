// openTIT - Input mover: the end of an interaction (0x001DB784; see
// ActorVariants.h).
#include "sly/entity/ActorVariants.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/hud/HudManager.h"

namespace sly {
namespace entity {

namespace {
// Script states of the mover. NOTE: names unknown.
constexpr uint32_t kScript_Released = 0xA2334D4Fu;
constexpr uint32_t kScript_Held = 0x04A4252Fu;
constexpr uint32_t kScript_LetGo = 0x7FB3B232u;
constexpr uint32_t kScript_Drained = 0xD473DFE9u;
constexpr uint32_t kScript_Filled = 0x1E05330Au;
constexpr int kState_Filled = 6;
constexpr int kState_Released = 5;
constexpr uint32_t kDefFlag_UserCarriesMover = 1u << 26;
} // namespace

// @func 0x001D85C0 ActorB17990::DrainPoints
void ActorB17990::DrainPoints(float dt)
{
    if (points > 0.0f)
        points -= dt * control.field_08;
    if (points <= 0.0f) {
        if (scriptState == kScript_Held) {
            if (animScript) {
                animScript->SetStateAndUpdate(kScript_LetGo);
                animScript->SetStateAndUpdate(kScript_Drained);
            }
            scriptState = kScript_Drained;
        }
        points = 0.0f;
    }
    ShowFill();
}

void ActorB17990::ShowFill()
{
    const float ratio = MaxPoints() > 0.0f ? points / MaxPoints() : 0.0f;
    if (!meter)
        return;
    meter->ratio = ratio;
    if (animScript)
        animScript->Update(1.0f / 60.0f);
}

// @func 0x001DA010 ActorB17990::UpdateStickFill
void ActorB17990::UpdateStickFill(float dt)
{
    constexpr uint32_t kStick_KeepGoingA = 0x40000000u;   // NOTE: names unknown
    constexpr uint32_t kStick_KeepGoingB = 0x20000000u;
    const uint32_t stickFlags = control.stick.flags40;
    if ((stickFlags & (kStick_KeepGoingA | kStick_KeepGoingB)) || points < MaxPoints()) {
        DrainPoints(dt);
        return;
    }
    const auto* moverDef = static_cast<const ActorB17990Def*>(def);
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
                animScript->SetStateAndUpdate(kScript_LetGo);
            animScript->SetStateAndUpdate(kScript_Filled);
        }
        scriptState = kScript_Filled;
    }
    ShowFill();
}

// @func 0x001DB784 ActorB17990::InteractionEnd
void ActorB17990::InteractionEnd(bool completed)
{
    const auto* moverDef = static_cast<const ActorB17990Def*>(def);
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
                    animScript->SetStateAndUpdate(kScript_LetGo);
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

// @func 0x001D81F0 ActorB17990::StopUsing
void ActorB17990::StopUsing(bool held)
{
    constexpr uint32_t kScript_LetGo2 = 0x960A0FCFu;   // NOTE: name unknown
    constexpr uint32_t kDefFlag_WithdrawOnLetGo = 1u << 25;
    const auto* moverDef = static_cast<const ActorB17990Def*>(def);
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
                animScript->SetStateAndUpdate(kScript_LetGo);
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

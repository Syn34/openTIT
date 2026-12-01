// openTIT - <FX> component (0x0025B3E8, 0x00276558, 0x00291228-0x00291AD0).
#include "sly/components/FxComponent.h"

#include "ape/core/ApeString.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/memory/ApeMem.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimStream.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/FxEffects.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/SlyGame.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace components {

namespace {

// Mode switches named in modeMask wait for the component sync list
// (0x0105BC20). NOTE: its writer is not identified; off until then.
bool s_deferModeSwitches = false;
constexpr uint32_t kCharacterTypeBit = 3;
// NOTE: class bit 0 marks entities driven by a player.
constexpr uint64_t kClass_Player = 0x1;

ape::world::ApeDef* FindEffectDef(uint32_t nameHash)
{
    return ape::world::ApeTDefList<ape::world::ApeGeomDef>::Find(nameHash);
}

// The world object of an effect: a placed geometry instance of that name
// (hidden and referenced), else a new instance of the geometry definition of
// that name, named "<prefix>_<definition>".
ape::world::ApeObj* MakeEffectObject(uint32_t objName, const char* prefix)
{
    if (objName == 0)
        return nullptr;
    if (ape::world::ApeObj* placed = ape::world::FindGeomInstance(objName)) {
        placed->SetVisible(false, false);
        placed->AddRef();
        return placed;
    }
    ape::world::ApeDef* def = FindEffectDef(objName);
    if (def == nullptr)
        return nullptr;
    ape::world::ApeObj* object = ape::world::CreateGeomInstance(def, false);
    if (object != nullptr)
        object->SetName(ape::TempFormat("%s_%s", prefix, def->GetName()), true);
    return object;
}

void MakeOpaque(entity::Entity* owner)
{
    if (owner && owner->HasTypeBit(kCharacterTypeBit))
        static_cast<entity::Character*>(owner)->SetForceOpaque(true);
}

} // namespace

// @func 0x0025B3E8 FxComponent::FxComponent
// Effect definitions that are named but not loaded only print a warning
// ("FX comp %s: def '%s' not found.").
FxComponent::FxComponent(const FxComponentDesc* desc)
    : EntityComponent(desc), cloak(desc->cloak), cloakPowerCost(desc->cloakPowerCost),
      electricity(desc->electricity), fire(desc->fire), poison(desc->poison), ice(desc->ice),
      glowObjName(desc->glowObjName), glow84(desc->glow84), glowScale(desc->glowScale),
      glowB0(desc->glowB0), glowB1(desc->glowB1), slowTimeRadius(desc->slowTimeRadius),
      slowTimeTimeout(desc->slowTimeTimeout), slowTimeScale(desc->slowTimeScale),
      slowTimePowerCost(desc->slowTimePowerCost), slowTimeHashD0(desc->slowTimeHashD0),
      slowTimeD4(desc->slowTimeD4), slowTimeD8(desc->slowTimeD8)
{
    std::copy(desc->colorScale, desc->colorScale + 4, colorScale);

    // Effect definitions of the five powers (modes 1-5).
    const PowerFx* powers[5] = {&cloak, &electricity, &fire, &poison, &ice};
    for (int i = 0; i < 5; ++i) {
        effects[i].def = FindEffectDef(powers[i]->defName);
        if (effects[i].def == nullptr && powers[i]->defName != 0)
            ape::TempFormat("FX comp %s: def '%s' not found.", ape::TempHexString(id),
                            ape::TempHexString(powers[i]->defName));
        if (effects[i].def != nullptr)
            modeMask |= 1u << (kMode_Cloak + i);
    }

    // Their world objects, and the glow's.
    static const char* const kPrefixes[kPowerCount] = {"FXClk", "FXElc", "FXFir", "FXPsn", "FXIce"};
    for (int i = 0; i < kPowerCount; ++i)
        effects[i].object = MakeEffectObject(powers[i]->objName, kPrefixes[i]);
    glow.object = MakeEffectObject(glowObjName, "FXSA");

    // A geometry owner keeps a reference to its definition (mode 8).
    ape::world::ApeObj* ownerObject = owner->object;
    if (ownerObject != nullptr && ownerObject->GetType() == ape::world::kObjType_GeomInstance &&
        ownerObject->m_def != nullptr) {
        ownerDef = ownerObject->m_def;
        ownerDef->AddRef();
    }
}

// @func 0x00291228 FxComponent::~FxComponent
// @func 0x00291480 FxComponent::~FxComponent (deleting)
FxComponent::~FxComponent()
{
    SetMode(kMode_None);
    ApplyMode();
    entity::UnregisterObject(entity::kList_D, this);
    for (Effect& effect : effects) {
        if (effect.object != nullptr)
            effect.object->Release();
    }
    if (glow.object != nullptr)
        glow.object->Release();
    if (ownerDef != nullptr)
        ownerDef->Release();
}

// @func 0x002914D0 FxComponent::Update
void FxComponent::Update(float dt)
{
    if (Phase() != 1)
        return;
    entity::Entity* character = (owner && owner->HasTypeBit(kCharacterTypeBit)) ? owner : nullptr;
    timer += dt;
    // A timed power ends when its time is up - unless the character is dead.
    const bool expired = timeout >= 0.0f && timer >= timeout;
    const bool dead = character != nullptr && static_cast<entity::ScriptedEntity*>(character)->health <= 0.0f;
    if (expired && !dead) {
        SetMode(kMode_None);
        return;
    }
    const uint32_t mode = CurrentMode();
    if (mode == kMode_Cloak)
        PayFromMeter(cloakPowerCost, dt);
    else if (mode == kMode_SlowTime)
        PayFromMeter(slowTimePowerCost, dt);
}

void FxComponent::PayFromMeter(float costPerSecond, float dt)
{
    if ((owner->classBits & kClass_Player) == 0 || g_game == nullptr)
        return;
    // The player slot is the top byte of the owner's flags.
    GamePlayer& player = g_game->Player(static_cast<int8_t>(owner->flags >> 24));
    player.meter = std::max(0.0f, player.meter - costPerSecond * dt);
    player.flags |= GamePlayer::kFlag_MeterHold;
    if (player.meter == 0.0f)
        SetMode(kMode_None);
}

// @func 0x00291694 FxComponent::Slot9
void FxComponent::Slot9()
{
    ApplyMode();
}

ape::world::ApeObj* FxComponent::CurrentObject() const
{
    const uint32_t mode = CurrentMode();
    if (mode == kMode_OwnGeometry)
        return ownObject;
    if (mode >= kMode_Cloak && mode <= kMode_Ice)
        return effects[mode - kMode_Cloak].object;
    if (mode == kMode_Glow)
        return glow.object;
    return nullptr;
}

// @func 0x002916C0 FxComponent::SetVisible
void FxComponent::SetVisible(bool visible, bool immediate)
{
    if (ape::world::ApeObj* object = CurrentObject())
        object->SetVisible(visible, immediate);
}

// @func 0x002918C8 FxComponent::SetAlpha
void FxComponent::SetAlpha(uint8_t alpha, bool children)
{
    if (ape::world::ApeObj* object = CurrentObject())
        object->VirtualSlot13(alpha, children);
}

// @func 0x00276558 FxComponent::SetMode
void FxComponent::SetMode(uint32_t mode)
{
    const uint32_t old = state;
    state = (state & ~(0x1Fu << 20)) | ((mode & 0x1F) << 20);
    if (!(old & kState_Pending)) {
        const uint32_t current = (old >> 25) & 0x1F;
        const bool deferred = s_deferModeSwitches &&
                              ((modeMask & (1u << current)) || (modeMask & (1u << (mode & 0x1F))));
        if (deferred) {
            entity::AddToComponentSyncList(this);
            state |= kState_Pending;
        } else {
            ApplyMode();
        }
    }
    if (CurrentMode() == kMode_Poison)
        MakeOpaque(owner);
    const uint32_t requested = RequestedMode();
    if (requested == kMode_Electricity || requested == kMode_Poison)
        MakeOpaque(owner);
}

namespace {

// Class bit 33: the entity wears an effect geometry (NOTE: meaning from use).
constexpr uint64_t kClass_EffectGeometry = 0x200000000ull;
// Script states of the owner's script when slow time starts and ends.
// NOTE: names unknown.
constexpr uint32_t kScriptState_SlowTimeOn = 0xD45B72ADu;
constexpr uint32_t kScriptState_SlowTimeOff = 0xB712E241u;
// The power scripts go to "End" when the power ends.
constexpr uint32_t kScriptState_End = 0x00010CBBu;
constexpr float kMotionTrailStep = 0.016f;
constexpr float kMotionTrailDistance = 0.007f;
const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4

game::FxManager* Effects()
{
    return game::GetFxManager();
}

// Tells the procedural animation components whether the owner is in its own
// geometry (true) or an effect geometry (false).
void SetProcAnimEnabled(entity::Entity* owner, bool enabled)
{
    for (entity::EntityComponent* c = owner->GetComponent(kCompDesc_ProcAnim); c != nullptr;
         c = owner->GetComponent(kCompDesc_ProcAnim, c))
        c->SetOption(enabled);
}

} // namespace

void FxComponent::RestoreOwnerGeometry(const Effect& effect)
{
    ape::world::ApeObj* ownerObject = owner->object;
    if (effect.def == nullptr || ownerObject == nullptr)
        return;
    ownerObject->SetDef(ownerDef);
    if (boneMap != nullptr) {
        if (auto* controller = static_cast<anim::AnimController*>(owner->animController))
            controller->boneMap = owner->def->boneMap;
        ape::MemFree(boneMap);
        boneMap = nullptr;
    }
    owner->SetClassBits(kClass_EffectGeometry, false, true);
    SetProcAnimEnabled(owner, true);
}

void FxComponent::EndPower(Effect& effect)
{
    if (Effects() != nullptr)
        Effects()->StopEffect(effect.fxHandle);
    if (effect.script != nullptr) {
        effect.script->SetState(kScriptState_End);
        effect.script->SetRemoveWhenFinished(true);
        effect.script = nullptr;
    }
}

void FxComponent::StartPower(Effect& effect, const PowerFx& power)
{
    timeout = power.timeout;

    // The owner wears the power's effect geometry (geometry instances only).
    ape::world::ApeObj* ownerObject = owner->object;
    if (effect.def != nullptr && ownerObject != nullptr &&
        ownerObject->GetType() == ape::world::kObjType_GeomInstance) {
        ownerObject->SetDef(effect.def);
        boneMap = anim::BuildHavokBoneMap(owner->def->havokSkeleton,
                                          static_cast<ape::world::ApeGeomDef*>(effect.def)->m_skeletonDef);
        if (auto* controller = static_cast<anim::AnimController*>(owner->animController))
            controller->boneMap = boneMap;
        owner->SetClassBits(kClass_EffectGeometry, true, true);
        SetProcAnimEnabled(owner, false);
    }

    // NOTE: 0x000DCD20 is called with (0, 0) here.
    effect.script = static_cast<ape::ApeAnimScriptInstance*>(entity::EntityPlayDirectorScriptInstance(owner, power.script));
    if (effect.script != nullptr) {
        effect.script->SetRemoveWhenFinished(false);
        ape::ApeAnimScriptInstance::Register(effect.script);
    }

    // Three fading copies of the power's world object trail the owner.
    if (effect.object != nullptr && Effects() != nullptr) {
        game::FxDelayDesc desc;
        desc.kind = game::kFx_Delay;
        desc.timeScale = owner->cullDistance;   // NOTE: entity +0xD4 is the time scale
        desc.object = owner->object;
        desc.source = effect.object;
        desc.hideOriginal = true;
        desc.historySize = 0x40;
        desc.copyCount = 3;
        for (game::FxDelayDesc::Copy& copy : desc.copies)
            copy = {0.0f, 1.0f};
        desc.copies[0] = {0.0f, 0.4f};
        desc.copies[1] = {0.135f, 0.25f};
        desc.copies[2] = {0.35f, 0.1f};
        desc.ownGeometry = true;
        Effects()->Play(desc, &effect.fxHandle);
    }
}

// @func 0x00275110 FxComponent::ApplyMode
void FxComponent::ApplyMode()
{
    state &= ~kState_Pending;
    const uint32_t current = CurrentMode();
    if (current == RequestedMode())
        return;

    SlyGame* game = g_game;
    ape::world::ApeObj* ownerObject = owner->object;
    const bool playerOwned = (owner->classBits & kClass_Player) != 0;

    // -- end the current mode --------------------------------------------------------
    switch (current) {
    case kMode_OwnGeometry:
        if (Effects() != nullptr)
            Effects()->StopEffect(ownFxHandle);
        break;
    case kMode_SlowTime:
        if (game != nullptr) {
            game->timeScaleA = 1.0f;
            game->timeScaleATarget = -1.0f;
            game->field_128590 = 1;
            if (std::fabs(slowTimeD4 - 1.0f) >= 1e-5f)
                game->audioRamp.Start(slowTimeD4, 1.0f, -1.0f, slowTimeD8);
        }
        owner->SetCullDistance(1.0f, true);
        if (playerOwned && game != nullptr && game->camera != nullptr)
            game->camera->SetCullDistance(1.0f, false);
        if (Effects() != nullptr)
            Effects()->KillEffectsOn(ownerObject);
        if (game != nullptr)
            game->noisePulse.FadeOut(g_fxSlowTimeFadeTime.Get());
        hud::ShowByName(slowTimeHashD0, false, true, false);
        owner->SetTimeScale(kScriptState_SlowTimeOff, true);   // slot 32: script state
        break;
    case kMode_Glow:
        if (Effects() != nullptr)
            Effects()->StopEffect(glow.fxHandle);
        break;
    case kMode_Cloak:
    case kMode_Electricity:
    case kMode_Fire:
    case kMode_Poison:
    case kMode_Ice: {
        Effect& effect = effects[current - kMode_Cloak];
        EndPower(effect);
        if (current == kMode_Electricity && owner->HasTypeBit(kCharacterTypeBit))
            static_cast<entity::Character*>(owner)->SetForceOpaque(false);
        RestoreOwnerGeometry(effect);
        break;
    }
    default:
        break;
    }

    // -- start the requested one -----------------------------------------------------
    const uint32_t requested = RequestedMode();
    timeout = -1.0f;
    state = (state & ~(0x1Fu << 25)) | (requested << 25);
    switch (requested) {
    case kMode_OwnGeometry:
        if (Effects() != nullptr) {
            // The owner is drawn into the motion trail post-process.
            game::FxMotionTrailDesc desc;
            desc.kind = game::kFx_MotionTrail;
            desc.timeScale = owner->cullDistance;
            desc.object = ownerObject;
            desc.timeStep = kMotionTrailStep;
            desc.alpha = 0.8f;
            desc.tint[0] = desc.tint[1] = desc.tint[2] = 1.05f;
            desc.params[0] = desc.params[1] = desc.params[2] = 1.1f;
            desc.params[3] = 1.5f;
            desc.params[4] = 0.55f;
            desc.params[5] = 1.0f;
            desc.distance = kMotionTrailDistance;
            desc.drawHidden = false;
            desc.children = false;
            Effects()->Play(desc, &ownFxHandle);
        }
        break;
    case kMode_SlowTime: {
        timeout = slowTimeTimeout;
        const float ownSpeed = 1.0f / slowTimeScale;
        if (game != nullptr) {
            game->timeScaleA = slowTimeScale;
            game->timeScaleATarget = -1.0f;
            game->field_128590 = 1;
        }
        // The owner (and a player's camera) keeps its own speed.
        owner->SetCullDistance(ownSpeed, true);
        if (playerOwned && game != nullptr && game->camera != nullptr)
            game->camera->SetCullDistance(ownSpeed, false);
        if (game != nullptr && std::fabs(slowTimeD4 - 1.0f) >= 1e-5f)
            game->audioRamp.Start(1.0f, slowTimeD4, -1.0f, slowTimeD8);
        const ape::xml::Color8 trailColor = g_fxSlowTimeTrailColor.Get();
        game::PlaySlowTimeTrails(ownerObject, g_fxSlowTimeTrailLen.Get(), slowTimeTimeout,
                                 g_fxSlowTimeTrailAlphaSpeed.Get(), ownSpeed, trailColor);
        if (game != nullptr)
            game->noisePulse.FadeIn(g_fxSlowTimeFadeTime.Get());
        hud::ShowTextByName(-1.0f, slowTimeHashD0, nullptr, true, false, nullptr, kNoTint);
        owner->SetTimeScale(kScriptState_SlowTimeOn, true);    // slot 32: script state
        break;
    }
    case kMode_Glow:
        if (Effects() != nullptr) {
            game::FxMotionTrailDesc desc;
            desc.kind = game::kFx_MotionTrail;
            desc.timeScale = owner->cullDistance;
            desc.object = ownerObject;
            desc.timeStep = kMotionTrailStep;
            desc.alpha = glow84;
            desc.tint[0] = glowScale.x;
            desc.tint[1] = glowScale.y;
            desc.tint[2] = glowScale.z;
            std::copy(colorScale, colorScale + 4, desc.params);
            desc.params[4] = 0.55f;
            desc.params[5] = 1.0f;
            desc.distance = kMotionTrailDistance;
            desc.drawHidden = glowB0;
            desc.children = glowB1;
            Effects()->Play(desc, &glow.fxHandle);
        }
        break;
    case kMode_Cloak:
        StartPower(effects[0], cloak);
        break;
    case kMode_Electricity:
        StartPower(effects[1], electricity);
        break;
    case kMode_Fire:
        StartPower(effects[2], fire);
        break;
    case kMode_Poison:
        // NOTE: the console clears the forced opacity SetMode just set.
        if (owner->HasTypeBit(kCharacterTypeBit))
            static_cast<entity::Character*>(owner)->SetForceOpaque(false);
        StartPower(effects[3], poison);
        break;
    case kMode_Ice:
        StartPower(effects[4], ice);
        break;
    default:
        break;
    }

    // A mode other than 0 runs the power timer from zero.
    timer = 0.0f;
    state = (state & 0x3FFFFFFFu) | (CurrentMode() != kMode_None ? 0x40000000u : 0u);
}

} // namespace components
} // namespace sly

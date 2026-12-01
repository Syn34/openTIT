// openTIT - <FX> component (0x0025B3E8, 0x00276558, 0x00291228-0x00291AD0).
#include "sly/components/FxComponent.h"

#include "ape/core/ApeString.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/Character.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/SlyGame.h"

#include <algorithm>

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
    static const char* const kPrefixes[kEffectCount] = {"FXClk", "FXElc", "FXFir", "FXPsn", "FXIce", "FXSA"};
    const uint32_t objNames[kEffectCount] = {cloak.objName, electricity.objName, fire.objName,
                                             poison.objName, ice.objName, glowObjName};
    for (int i = 0; i < kEffectCount; ++i)
        effects[i].object = MakeEffectObject(objNames[i], kPrefixes[i]);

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
    if (mode >= kMode_Cloak && mode <= kMode_Glow)
        return effects[mode - kMode_Cloak].object;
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

void FxComponent::ApplyMode() {}

} // namespace components
} // namespace sly

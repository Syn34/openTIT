// openTIT - Death trigger volumes.
#include "sly/objects/TriggerDeath.h"
#include "ape/core/ApeString.h"
#include "sly/objects/EntityPlacements.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/TriggerTuning.h"
#include "sly/objects/TriggerTypes.h"

namespace sly {
namespace objects {

namespace {
constexpr uint32_t kAttr_ScriptLifetimeName = ape::NameHash("ScriptLifetime");
// Splash sounds of the water kind. NOTE: names unknown.
constexpr uint32_t kSplashSound = 0xA7012382;
constexpr uint32_t kSplashSound2 = 0x734A2E83;
// Collision filter words of the volume: the water kind collides with one more layer.
constexpr uint32_t kDeathFilter = 0x14;
constexpr uint32_t kWaterDeathFilter = 0x18;

bool ReadBool(ape::xml::XmlElement* elem, uint32_t attr, bool fallback)
{
    bool value = fallback;
    elem->GetBool(attr, &value, fallback);
    return value;
}
} // namespace

// ---------------------------------------------------------------------------
// Definition

DeathTriggerDef::DeathTriggerDef(const TriggerDefDesc& desc, uint32_t type, uint32_t script,
                                 int state, float amount, bool f0, bool f1)
    : TriggerDef(desc), deathType(type), scriptName(script), physicsState(state), damage(amount),
      flag0(f0), flag1(f1)
{
    this->script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(scriptName, 0, true);
}

// @func 0x0021B898 CreateDeathTriggerDef
EntityDef* CreateDeathTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                 const EntityDefDesc& loader, const EntityDef* parent)
{
    TriggerDefDesc desc(kDefClass_Trigger | kTrigType_Death, loader, "TriggerDeath_");
    desc.Parse(root, elem, loader, parent);

    uint32_t stateHash = 0;
    elem->GetHash(kAttr_PhysicsState, &stateHash, 0);
    const int state = PhysicsStateIndex(stateHash);
    float damage = 0.0f;
    elem->GetFloat(kAttr_DamageAmount, &damage, 0.0f);
    uint32_t deathType = kDefaultDeathType;
    elem->GetHash(kAttr_DeathType, &deathType, 0);
    uint32_t scriptName = 0;
    elem->GetHash(kAttr_ScriptLifetimeName, &scriptName, 0);
    const bool flag0 = ReadBool(elem, kAttr_DeathForceRewind, false);
    const bool flag1 = ReadBool(elem, kAttr_DeathFlag4, false);
    return new DeathTriggerDef(desc, deathType, scriptName, state, damage, flag0, flag1);
}

DeathTriggerInstanceDesc::DeathTriggerInstanceDesc(const char* instanceName, DeathTriggerDef* ownerDef)
    : TriggerInstanceDesc(instanceName, ownerDef)
{
    // NOTE: the console leaves these to the placement; a plain trigger
    // placement would hand over uninitialised values. The definition's are
    // used here instead.
    if (!ownerDef)
        return;
    deathType = ownerDef->deathType;
    physicsState = ownerDef->physicsState;
    damage = ownerDef->damage;
    flags[1] = ownerDef->flag0;
    flags[4] = ownerDef->flag1;
}

// @func 0x0021BD90 DeathTriggerDef::Spawn
Entity* DeathTriggerDef::Spawn(EntityPlacement* placement)
{
    if (TriggerPlacementSkips(placement, (placement->flags & kTrigType_Death) != 0))
        return nullptr;
    DeathTriggerInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= 0x10400000u;
    placement->FillInstanceDesc(desc);
    DeathTrigger* trigger = new DeathTrigger(desc);
    trigger->OnSpawn();
    return trigger;
}

// ---------------------------------------------------------------------------
// Placement

DeathTriggerPlacement::DeathTriggerPlacement(const char* placementName)
    : TriggerPlacement(placementName, nullptr, nullptr, true, false, true, false, false, false)
{
    flags |= kTrigType_Death;
}

// @func 0x0021C074 ReadDeathTriggerPlacement
static void ReadDeathTriggerPlacement(ape::xml::XmlElement* elem, DeathTriggerPlacement& placement)
{
    ParseTriggerPlacementFlags(elem, placement);
    uint32_t stateHash = 0;
    elem->GetHash(kAttr_PhysicsState, &stateHash, 0);
    const int state = PhysicsStateIndex(stateHash);
    if (state >= 0)
        placement.physicsState = state;
    elem->GetHash(kAttr_DeathType, &placement.deathType, placement.deathType);
    elem->GetFloat(kAttr_DamageAmount, &placement.damage, placement.damage);
    static constexpr uint32_t kFlagAttrs[5] = {
        kAttr_DeathFlag0, kAttr_DeathForceRewind, kAttr_DeathFlag2, kAttr_DeathFlag3, kAttr_DeathFlag4,
    };
    for (int i = 0; i < 5; ++i)
        placement.deathFlags[i] = ReadBool(elem, kFlagAttrs[i], placement.deathFlags[i]);
}

// @func 0x0021C380 ParseDeathTriggerPlacement
EntityPlacement* ParseDeathTriggerPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                            const char* name)
{
    (void)root;
    DeathTriggerPlacement* placement = new DeathTriggerPlacement(name);
    ReadDeathTriggerPlacement(elem, *placement);
    return placement;
}

// @func 0x0021C47C DeathTriggerPlacement::FillInstanceDesc
void DeathTriggerPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    TriggerPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<DeathTriggerInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    DeathTriggerInstanceDesc& desc = *typed;
    desc.deathType = deathType;
    desc.physicsState = physicsState;
    desc.damage = damage;
    for (int i = 0; i < 5; ++i)
        desc.flags[i] = deathFlags[i];
}

// ---------------------------------------------------------------------------
// Entity

// @func 0x0021BBE4 DeathTrigger::DeathTrigger
DeathTrigger::DeathTrigger(const DeathTriggerInstanceDesc& desc)
    : TriggerBase(desc, 0x40, true), m_physicsState(desc.physicsState), m_damage(desc.damage)
{
    for (int i = 0; i < 5; ++i)
        m_flags[i] = desc.flags[i];
    for (uint32_t i = 0; i < 6; ++i) {
        if (kDeathTypes[i] == desc.deathType) {
            m_deathKind = i;
            break;
        }
    }
    if (m_deathKind == 0) {
        m_splashSound = FindSoundName(kSplashSound, 0);
        m_splashSound2 = FindSoundName(kSplashSound2, 0);
        VolumeSetCollisionFilter(m_volume, kWaterDeathFilter);
    } else {
        VolumeSetCollisionFilter(m_volume, kDeathFilter);
    }
    // The definition's script runs for as long as the trigger lives.
    if (def) {
        if (void* script = static_cast<DeathTriggerDef*>(def)->script) {
            m_script = EntityStartScript(this, script);
            if (m_script)
                ScriptInstanceSetPaused(m_script, false);
        }
    }
}

// @func 0x0021C5B0 DeathTrigger::~DeathTrigger
// @func 0x0021C72C DeathTrigger::~DeathTrigger (deleting)
DeathTrigger::~DeathTrigger()
{
    audio::SoundNameRelease(m_splashSound);
    audio::SoundNameRelease(m_splashSound2);
    if (m_script)
        ScriptInstanceSetPaused(m_script, true);
}

// @func 0x0021C774 DeathTrigger::Update
// Occupants that left the required physics state stop counting as inside.
bool DeathTrigger::Update(float dt)
{
    if (m_physicsState != -1) {
        size_t i = 0;
        while (i < m_occupants.size()) {
            Entity* occupant = m_occupants[i];
            const int state = CharacterPhysicsState(occupant);
            if (state == -1 || state == m_physicsState)
                ++i;
            else
                OnExit(occupant);
        }
    }
    return TriggerBase::Update(dt);
}

float DeathTrigger::SurfaceHeight(const Entity* character) const
{
    const ape::Aabb box = VolumeGetAabb(m_volume);
    float height = box.max.y;
    const int type = VolumeGetType(m_volume);
    if (type == 1 || type == 2) {   // shape phantoms
        const float range = g_triggerDeathSurfaceRayRange.Get();
        const ape::Vec3& p = character->transform.translation;
        const ape::Vec3 from{p.x, p.y + range, p.z, 0.0f};
        const ape::Vec3 to{p.x, p.y - range, p.z, 0.0f};
        float fraction = 0.0f;
        if (VolumeCastRay(m_volume, from, to, &fraction))
            height = p.y + (0.5f - fraction) * 2.0f * range;
    }
    return height;
}

// @func 0x0021C8B8 DeathTrigger::OnEnter
void DeathTrigger::OnEnter(Entity* entity)
{
    if (m_physicsState != -1) {
        const int state = CharacterPhysicsState(entity);
        if (state != -1 && state != m_physicsState)
            return;   // not in the required physics state
    }
    TriggerBase::OnEnter(entity);
    if (!entity)
        return;

    constexpr uint32_t kTypeBit_Physical = 1;
    constexpr uint32_t kTypeBit_Character = 3;
    constexpr uint32_t kTypeBit_13 = 13;
    constexpr uint32_t kKind_Water = 0;
    constexpr uint32_t kKind_Cliff = 1;
    const ape::Vec3& position = entity->transform.translation;

    if (entity->HasTypeBit(kTypeBit_Character)) {
        if (m_deathKind == kKind_Water || m_deathKind == kKind_Cliff) {
            const float surface = SurfaceHeight(entity);
            entity::EntityListener* listener = entity->listener;
            if (listener && !entity::ListenerIsAlly(listener) && ListenerHasDeathReactions(listener)) {
                // The character plays the reaction itself.
                constexpr uint32_t kReaction_Drown = ape::NameHash("DeathDrown");
                constexpr uint32_t kReaction_Physics = ape::NameHash("DeathFalling");
                if (m_deathKind == kKind_Water) {
                    entity::PlayEntitySound(m_splashSound, &position, nullptr);
                    ListenerPlayReaction(listener, kReaction_Drown, surface);
                } else {
                    ListenerPlayReaction(listener, kReaction_Physics, 0.0f);
                }
                return;
            }

            // Dying state (layer 0 state 2) with the water (3) or cliff (4)
            // death, unless the character is already dying some other way.
            constexpr int kState_Dying = 2;
            if (entity::EntityGetState(entity, 0) == kState_Dying) {
                const int how = entity::EntityGetState(entity, 1);
                if (how == 1 || (how > 2 && how <= 5))
                    return;
            }
            if (m_deathKind == kKind_Water)
                entity::PlayEntitySound(m_splashSound, &position, nullptr);
            entity::EntitySetState(entity, 0, kState_Dying);
            entity::EntitySetState(entity, 1, m_deathKind == kKind_Water ? 3 : 4);
            CharacterSetDeathParams(entity, surface, m_flags, m_damage, m_deathKind == kKind_Water);
            constexpr uint32_t kScriptState_Killed = ape::NameHash("OnEnter");
            if (m_script)
                ScriptInstanceSetStateAndUpdate(m_script, kScriptState_Killed);
            return;
        }
        // Any other death: a fatal hit of the death kind.
        EntityHit hit;
        hit.source = this;
        hit.reactType = kDeathTypes[m_deathKind];
        hit.fromPlayer = (classBits & 1) != 0;
        hit.amount = static_cast<entity::ScriptedEntity*>(entity)->maxHealth;
        EntityTakeHit(entity, hit);
        return;
    }

    // Other physical entities take the hit pointing up.
    if (!entity->HasTypeBit(kTypeBit_Physical) || EntityDefFlagBC100(entity))
        return;
    if (entity->HasTypeBit(kTypeBit_13))
        EntitySetField254(entity, 4);
    EntityHit hit;
    hit.source = this;
    hit.reactType = kDeathTypes[m_deathKind];
    hit.fromPlayer = (classBits & 1) != 0;
    hit.direction = {0.0f, 1.0f, 0.0f, 0.0f};
    hit.amount = static_cast<entity::ScriptedEntity*>(entity)->maxHealth;
    EntityTakeHit(entity, hit);
    if (hit.accepted && m_deathKind == kKind_Water) {
        constexpr uint32_t kScript_FellIn = ape::NameHash("Damage_Water_A");
        entity::PlayEntitySound(m_splashSound2, &position, nullptr);
        entity->StartScript(kScript_FellIn, 0, true);
    }
}

// @func 0x0021D300 DeathTrigger::SetEnabled
void DeathTrigger::SetEnabled(bool enabled)
{
    ChangeEnabled(enabled);
}

// @func 0x0021D2C8 DeathTrigger::IsDebugDisplayed
bool DeathTrigger::IsDebugDisplayed() const
{
    return TriggerDebugSwitch(g_debugDisplayTriggerDeath.Get());
}

} // namespace objects
} // namespace sly

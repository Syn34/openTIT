// openTIT - El Jefe boss behaviour (vtable 0x00B0E9C0), partial.
#include "sly/levels/ai/AIBehaviours.h"

#include "sly/entity/Entity.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/WorldInterface.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/levels/ai/AITuning.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityHooks.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/hud/HudManager.h"
#include "ape/world/ApeObj.h"
#include "sly/components/AnimComponent.h"

#include <cstring>

#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {
// Entity type bit of the trigger volumes.
constexpr uint32_t kTypeBit_Trigger = 22;
// Entity type bit of the scripted entities the arena boxes clear.
constexpr uint32_t kTypeBit_Scripted = 5;

// Arena objects of the level, by name. NOTE: the names are not in the binary.
constexpr uint32_t kTrigger_F6CB1B5C = 0xF6CB1B5Cu;
constexpr uint32_t kTrigger_Arena1A  = 0x09E8933Bu;
constexpr uint32_t kTrigger_Arena1B  = 0xA8F58862u;
constexpr uint32_t kTrigger_Arena1C  = 0x3211271Cu;
constexpr uint32_t kTrigger_Arena2A  = 0x5A9A051Bu;
constexpr uint32_t kTrigger_Arena2B  = 0x7C90A6D8u;
constexpr uint32_t kProp_19F541C3    = 0x19F541C3u;
constexpr uint32_t kProp_19F541C4    = 0x19F541C4u;
constexpr uint32_t kProp_8BD1C3E8    = 0x8BD1C3E8u;
constexpr uint32_t kClip_8BD1C3E8    = 0xF6531EE1u;   // played by that prop when stage 1 starts

// Script states sent to the cleared entities (through entity slot 32).
constexpr uint32_t kState_Destroy = 0x879F2BDAu;      // "Destroy"
constexpr uint32_t kState_806E6EA2 = 0x806E6EA2u;     // NOTE: sent to immortal entities instead

void SetTriggerEnabled(entity::Entity* trigger, bool enabled)
{
    if (trigger)
        entity::TriggerSetEnabled(trigger, enabled);
}

// The named trigger volume, if it exists and is a trigger.
void SetNamedTriggerEnabled(uint32_t name, bool enabled)
{
    entity::Entity* trigger = entity::FindEntity(name);
    if (trigger && trigger->HasTypeBit(kTypeBit_Trigger))
        entity::TriggerSetEnabled(trigger, enabled);
}

void SetNamedVisible(uint32_t name, bool visible)
{
    if (entity::Entity* prop = entity::FindEntity(name))
        prop->SetVisible(visible, true, true, true);
}

// The prop 0x8BD1C3E8 gets a bounding radius of 40 and is shown.
void ShowLargeProp()
{
    if (entity::Entity* prop = entity::FindEntity(kProp_8BD1C3E8)) {
        prop->object->SetBoundingRadius(40.0f);
        prop->SetVisible(true, true, true, true);
    }
}
} // namespace

// @func 0x00049060 ElJefeAI::ClearArenaBox
void ElJefeAI::ClearArenaBox(const ape::Vec3& min, const ape::Vec3& max, bool keep)
{
    entity::Entity* found[0x100];
    const int count = physics::QueryAabbEntities(min, max, found, 0x100);
    for (int i = 0; i < count; ++i) {
        entity::Entity* candidate = found[i];
        if (!candidate || !candidate->HasTypeBit(kTypeBit_Scripted))
            continue;
        auto* scripted = static_cast<entity::ScriptedEntity*>(candidate);
        scripted->script = nullptr;
        if (!keep) {
            // NOTE: entity slot 32 (named SetTimeScale in the port) hands a
            // script state to the entity, its children and components.
            if (scripted->stateFlags & entity::ScriptedEntity::kState_Immortal) {
                scripted->SetTimeScale(kState_806E6EA2, true);
            } else {
                scripted->SetTimeScale(kState_Destroy, true);
                scripted->flags2 |= entity::kEnt2_NoUpdate;   // removed at the end of the frame
            }
            continue;
        }
        if (scripted->IsInvulnerable() || (scripted->stateFlags & 0x00010000u) || spawnedCount + 1 >= kMaxSpawned)
            continue;
        spawned[spawnedCount] = scripted;
        scripted->AddRef();
        scripted->stateFlags |= 0x00010000u;   // collected
        ++spawnedCount;
    }
}

// @func 0x0004979C ElJefeAI::EnterStage1Arena
void ElJefeAI::EnterStage1Arena()
{
    SetNamedTriggerEnabled(kTrigger_Arena1A, false);
    SetNamedTriggerEnabled(kTrigger_Arena1B, false);
    SetNamedTriggerEnabled(kTrigger_Arena1C, false);
    stage1Arena = true;
    SetNamedVisible(kProp_19F541C3, false);
    SetNamedVisible(kProp_8BD1C3E8, false);
    SetTriggerEnabled(stageTriggers[0], true);
    ClearArenaBox({ -65.0f, 250.0f, -80.0f, 0.0f }, { 65.0f, 326.0f, -20.0f, 0.0f }, false);
}

// @func 0x000499F8 ElJefeAI::EnterStage1
void ElJefeAI::EnterStage1()
{
    EnterStage1Arena();
    auto* body = static_cast<entity::ScriptedEntity*>(character);
    const float cap = body->maxHealth * g_elJefeTower1Threshold;
    body->health = std::fmax(0.0f, std::fmin(body->maxHealth, cap));
    ClearArenaBox({ -65.0f, 326.0f, -80.0f, 0.0f }, { 65.0f, 340.0f, -20.0f, 0.0f }, false);
    SetTriggerEnabled(stageTriggers[0], false);
    ShowLargeProp();
    SetNamedVisible(kProp_19F541C3, true);
    if (entity::Entity* prop = entity::FindEntity(kProp_8BD1C3E8))
        prop->PlayClipByHash(1.0f, 0.25f, 0.0f, kClip_8BD1C3E8, 0, true);
}

// @func 0x00049C58 ElJefeAI::EnterStage2
void ElJefeAI::EnterStage2()
{
    EnterStage1();
    const ape::Vec3 boxAMin = { -85.0f, 250.0f, -16.0f, 0.0f }, boxAMax = { -30.0f, 340.0f, 50.0f, 0.0f };
    const ape::Vec3 boxBMin = { -90.0f, 250.0f, 50.0f, 0.0f }, boxBMax = { -30.0f, 318.0f, 90.0f, 0.0f };
    ClearArenaBox(boxAMin, boxAMax, false);
    ClearArenaBox(boxBMin, boxBMax, false);
    stage2Cleared = true;
    SetNamedTriggerEnabled(kTrigger_Arena2A, false);
    SetNamedTriggerEnabled(kTrigger_Arena2B, false);
    stage2Reached = true;
    SetTriggerEnabled(stageTriggers[1], true);
    SetNamedVisible(kProp_19F541C4, false);
}

// @func 0x0004941C ElJefeAI::EnterStage3
void ElJefeAI::EnterStage3()
{
    SetNamedTriggerEnabled(kTrigger_F6CB1B5C, true);
    SetTriggerEnabled(stageTriggers[1], false);
    SetNamedVisible(kProp_19F541C4, true);
    ClearArenaBox({ 22.0f, 250.0f, 50.0f, 0.0f }, { 60.0f, 330.0f, 90.0f, 0.0f }, false);
    stage3Reached = true;
}

// @func 0x0004B200 ElJefeAI::TowerReady
bool ElJefeAI::TowerReady() const
{
    entity::Entity* player = entity::PlayerEntity(0);
    if (!player || !player->HasTypeBit(1))
        return false;
    if (static_cast<entity::ScriptedEntity*>(player)->IsDead() || state == 0x10)
        return false;
    if (stages[stageIndex].field_0C != field_6DC)
        return false;
    switch (towerName) {
    case 0x93D8EE68u: return stage1Arena;
    case 0x93D8EE69u: return stage2Reached;
    case 0x93D8EE6Au: return stage3Arena;
    default:          return false;
    }
}

// @func 0x0004E9E8 ElJefeAI::RunPatternStep
void ElJefeAI::RunPatternStep(float speed, const char* pattern)
{
    if (!TowerReady()) {
        SetState(0);
        return;
    }
    auto* anim = static_cast<components::AnimComponent*>(characterComp);
    // Letters with a clip of their own play it (and remember it) before the state starts.
    auto playClip = [this, anim](uint32_t clip) {
        if (anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0)) {
            currentClip = clip;
            return true;
        }
        return false;
    };
    const int length = int(std::strlen(pattern));
    // NOTE: the states' names are not known; the letters are those of the patterns.
    switch (pattern[patternPos]) {
    case 'C':
    case 'I': {
        playClip(pattern[patternPos] == 'C' ? 0xB9266263u : 0xFF7A8BB6u);
        static_cast<components::AnimComponent*>(character->GetCharacterComponent())->SetLayerSpeed(speed, 0);
        SetState(2);
        break;
    }
    case 'E': SetState(8); break;
    case 'F': SetState(5); break;
    case 'G': SetState(13); break;
    case 'K': SetState(10); break;
    case 'L': SetState(6); break;
    case 'M': SetState(12); break;
    case 'Q':
        SetState(11);
        playClip(0x01D0C221u);
        break;
    case 'S': SetState(7); break;
    case 'T': SetState(3); break;
    case 'W':
        SetState(11);
        playClip(0x389DE322u);
        break;
    default:
        break;
    }
    patternPos = (patternPos + 1) % length;
}

// @func 0x0004B33C ElJefeAI::KnockOutSpawned
void ElJefeAI::KnockOutSpawned()
{
    if (spawnedCount <= 0)
        return;
    entity::EntityHitRecord hit;
    hit.source = entity;
    hit.reaction = 0x0020EE36u;
    hit.damageBits = 0;
    hit.flags = uint16_t(3u << 13);
    if (entity && (entity->classBits & 1))
        hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
    hit.vec10 = { 0.0f, 1.0f, 0.0f, 0.0f };   // console global 0x01164B60
    hit.data.knock.amount = 100.0f;
    hit.data.knock.knockback = 0.0f;
    --spawnedCount;
    static_cast<entity::ScriptedEntity*>(spawned[0])->OnHitCategory3(hit);
    spawned[0]->Release(false);
    spawned[0] = spawned[spawnedCount];
    spawned[spawnedCount] = nullptr;
}

// @func 0x0004B4A8 ElJefeAI::UpdateLightning
void ElJefeAI::UpdateLightning(float dt)
{
    lightningTimer -= dt;
    if (lightningTimer >= 0.0f)
        return;
    lightningTimer = ape::RandomRange(g_elJefeLightningMinTime, g_elJefeLightningMaxTime, ape::g_gameRandom);
    const uint32_t scriptName = 0x1149F2C6u + uint32_t(ape::RandomInt(ape::g_gameRandom, 0, 9));
    if (ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(scriptName, 0, true)) {
        auto* instance = new ape::ApeAnimScriptInstance(script);
        instance->SetRemoveWhenFinished(true);
        ape::ApeAnimScriptInstance::Register(instance);
    }
}

namespace {
constexpr uint32_t kTower1 = 0x93D8EE68u;
constexpr uint32_t kTower3 = 0x93D8EE6Au;
bool IsTowerName(uint32_t name) { return name >= kTower1 && name <= kTower3; }
constexpr int kState_TowerDown = 0x10;
constexpr int kState_Dizzy = 0x12;
constexpr int kState_Finale = 0x14;
} // namespace

// @func 0x0004E728 ElJefeAI::OnDamaged
void ElJefeAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    if (state != kState_TowerDown && IsTowerName(towerName) && info->source == character &&
        (info->flags >> 13) == 4) {
        ++reflectedHits;
        flags1 |= kF1_Hit;
        return;
    }
    if (state != kState_Dizzy || amount <= 0.0f)
        return;
    EntityDamage(character, amount, info->source, 0);
    hud::SnapMeterA();
    // The hit clip follows the move the player hit him with.
    uint32_t clip = 0x27C431A4u;
    entity::Entity* player = entity::PlayerEntity(0);
    switch (EntityMoveName(player && player->HasTypeBit(1) ? player : nullptr)) {
    case 0xC78FB623u: clip = 0x27C431B3u; break;
    case 0x2A2FA0CEu: clip = 0x27C431ADu; break;
    default: break;
    }
    if (CharacterPlayClip(characterComp, clip))
        currentClip = clip;
    flags1 |= kF1_Hit;
}

// @func 0x00051B5C ElJefeAI::Slot50
void ElJefeAI::Slot50()
{
    Stage& stage = stages[stageIndex];
    AIProxyPointTable* table = GetAIProxyPointTable();
    switch (towerName) {
    case 0x8FA5D8C3u: {   // a random point of the chain
        const int steps = ape::RandomInt(ape::g_gameRandom, 0, stage.head->childCount);
        stage.point = stage.head;
        for (int i = 0; i < steps; ++i)
            stage.point = table->AtIndex(stage.point->prev);
        break;
    }
    case 0x13234CFFu:
    case 0x0A211E20u:
    case 0x75742F32u:
    case 0x75742F33u:
    case 0x75742F34u:
    case 0x75742F35u:
    case 0x75742F36u:
    case 0x75DCAF1Fu:     // the next point (the chain wraps)
        if (field_713) {
            field_713 = 0;
            break;
        }
        stage.point = table->AtIndex(stage.point->prev);
        break;
    case 0xDD291809u:
    case 0x194665B8u:     // the next point, none past the end
        if (stage.point)
            stage.point = stage.point->prev == stage.point->head ? nullptr : table->AtIndex(stage.point->prev);
        break;
    case 0x78348FE9u:
        stage.point = nullptr;
        break;
    case 0x5E71DA39u: {   // the point nearest the target
        const ape::Vec3 goal = AIController::GetTargetPosition();
        auto distanceTo = [&goal](const AIProxyPoint* point) {
            const ape::Vec3 at = InstancePosition(point->object);
            const float dx = at.x - goal.x;
            const float dy = at.y - goal.y;
            const float dz = at.z - goal.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        };
        AIProxyPoint* point = stage.head;
        stage.point = point;
        float best = distanceTo(point);
        while (point->prev != point->head) {
            point = table->AtIndex(point->prev);
            const float distance = distanceTo(point);
            if (best > distance) {
                best = distance;
                stage.point = point;
            }
        }
        break;
    }
    default:
        break;
    }
}

// @func 0x0004F530 ElJefeAI::Think
bool ElJefeAI::Think(float dt)
{
    (void)dt;
    if (state == 0x15 || state == kState_Finale)
        return false;
    // NOTE: the console indexes the tunings with any tower name; only the
    // three towers are looked at here.
    const bool hit = (flags1 & kF1_Hit) != 0;
    flags1 &= ~kF1_Hit;
    if (hit && IsTowerName(towerName)) {
        auto* body = static_cast<entity::ScriptedEntity*>(character);
        // Tower1Threshold..Tower3Threshold follow the tower names.
        static const ape::TuningFloat* const kThresholds[3] = { &g_elJefeTower1Threshold, &g_elJefeTower2Threshold,
                                                                &g_elJefeTower3Threshold };
        const float threshold = *kThresholds[towerName - kTower1];
        if (body->health / body->maxHealth <= threshold) {
            const float cap = body->maxHealth * threshold;
            body->health = std::fmax(0.0f, std::fmin(body->maxHealth, cap));
            if (state == kState_Dizzy) {
                PostTowerDownEvent(character, character->def ? character->def->nameHash : 0, towerName);
                SetState(towerName == kTower3 ? kState_Finale : kState_TowerDown);
                return true;
            }
        }
    }
    if (reflectedHits < g_elJefeHitsToDizzy)
        return false;
    reflectedHits = 0;
    dizzyStarted = true;
    SetState(kState_Dizzy);
    return true;
}

// @func 0x000495A0 ElJefeAI::ShowStage1Props
void ElJefeAI::ShowStage1Props()
{
    SetTriggerEnabled(stageTriggers[0], false);
    ShowLargeProp();
    SetNamedVisible(kProp_19F541C3, true);
}

// @func 0x000496CC ElJefeDisableArenaTriggers
// Switches off the two trigger volumes 0x09E8933B and 0xA8F58862 of the
// fight's level. NOTE: name from use (El Jefe's slot 56 calls it).
void ElJefeDisableArenaTriggers()
{
    static constexpr uint32_t kTriggers[2] = {0x09E8933Bu, 0xA8F58862u};
    for (uint32_t name : kTriggers) {
        entity::Entity* trigger = entity::FindEntity(name);
        if (trigger && trigger->HasTypeBit(kTypeBit_Trigger))
            entity::TriggerSetEnabled(trigger, false);
    }
}

// @func 0x0004B0D0 ElJefeAI::Detach
void ElJefeAI::Detach()
{
    AIController::Detach();
    while (spawnedCount > 0) {
        --spawnedCount;
        spawned[spawnedCount]->Release(false);
    }
    GameWorldSetBossFlag(false);
    if (camera) {
        ReleaseCameraMode(camera);
        camera = nullptr;
    }
}

// @func 0x0004E660 ElJefeAI::GetTargetPosition
ape::Vec3 ElJefeAI::GetTargetPosition()
{
    // Outside the special phase El Jefe aims at his stage's point.
    if (!field_713 || field_41C == 0) {
        const Stage& stage = stages[stageIndex];
        if (stage.point)
            return InstancePosition(stage.point->object);
    }
    return AIController::GetTargetPosition();
}

// @func 0x0004E9D4 ElJefeAI::OnTauntChance
void ElJefeAI::OnTauntChance() {}

} // namespace ai
} // namespace levels
} // namespace sly

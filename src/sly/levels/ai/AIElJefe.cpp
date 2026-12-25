// openTIT - El Jefe boss behaviour (vtable 0x00B0E9C0), partial.
#include "sly/levels/ai/AIBehaviours.h"

#include "sly/entity/Entity.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/WorldInterface.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/game/SlyGame.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/CombatComponent.h"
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
#include "ape/core/ApeString.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/WorldInterface.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeBase.h"
#include "sly/game/Wind.h"
#include "sly/game/AudioSystem.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/levels/GameServices.h"
#include "sly/components/PhysicsComponent.h"
#include <algorithm>
#include <vector>
#include <cstdlib>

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
constexpr uint32_t kProp_8BD1C3E8    = ape::NameHash("INST_FallingWalkwayA1000");
constexpr uint32_t kClip_8BD1C3E8    = 0xF6531EE1u;   // played by that prop when stage 1 starts

// Script states sent to the cleared entities (through entity slot 32).
constexpr uint32_t kState_Destroy = ape::NameHash("Destroy");
constexpr uint32_t kState_806E6EA2 = ape::NameHash("damage1");  // NOTE: sent to immortal entities instead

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
    for (entity::Entity* candidate : physics::QueryAabbEntities(min, max)) {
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
    case ape::NameHash("Tower1"): return stage1Arena;
    case ape::NameHash("Tower2"): return stage2Reached;
    case ape::NameHash("Tower3"): return stage3Arena;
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
        playClip(ape::NameHash("SwipeLeft"));
        break;
    case 'S': SetState(7); break;
    case 'T': SetState(3); break;
    case 'W':
        SetState(11);
        playClip(ape::NameHash("SwipeRight"));
        break;
    default:
        break;
    }
    patternPos = length ? (patternPos + 1) % length : 0;
}

// @func 0x0004B33C ElJefeAI::KnockOutSpawned
void ElJefeAI::KnockOutSpawned()
{
    if (spawnedCount <= 0)
        return;
    entity::EntityHitRecord hit;
    hit.source = entity;
    hit.reaction = ape::NameHash("Fire");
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

namespace {
constexpr uint32_t kGridScript_Land = ape::NameHash("Impact");  // NOTE: script state names unknown
constexpr uint32_t kGridScript_Burn = ape::NameHash("StartDamage");
constexpr uint32_t kGridScript_BurnOut = ape::NameHash("StartDamageDisabled");
constexpr uint32_t kReaction_Knockdown = ape::NameHash("Electric");
} // namespace

// @func 0x0004B640 ElJefeAI::UpdateGridAttack
void ElJefeAI::UpdateGridAttack(float dt)
{
    Entity* player = PlayerCharacter();
    if (!player)
        return;
    const ape::Vec3 playerPos = player->transform.translation;
    const ape::Vec3 origin = transform.translation;
    const float damageTime = g_elJefeGridAttackDamageDuration;
    const float landTime = damageTime + float(g_elJefeGridAttackArcDuration);

    for (GridCell& cell : gridCells) {
        const float t = cell.timer;
        if (!(t > 0.0f))
            continue;

        if (t < damageTime) {
            // Burning: the flames die down half a second before the end.
            if (t >= 0.5f && t - dt < 0.5f)
                cell.effect->SetTimeScale(kGridScript_BurnOut, true);
            ape::Vec3 offset;
            ape::Vec3Sub(offset, playerPos, cell.position);
            if (ape::Vec3LengthSq(offset) < 1.5f * 1.5f) {
                entity::EntityHitRecord hit;
                hit.source = character;
                hit.reaction = kReaction_Knockdown;
                hit.damageBits = 0;
                hit.flags = uint16_t(3u << 13);
                if (character && (character->classBits & 1))
                    hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
                hit.vec10 = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
                hit.data.knock.amount = g_elJefeGridAttackDamage;
                hit.data.knock.knockback = 0.0f;
                static_cast<entity::ScriptedEntity*>(player)->OnHitCategory3(hit);
            }
        } else if (t < landTime) {
            // Landing: the cell catches fire.
            if (t - dt < damageTime)
                cell.effect->SetTimeScale(kGridScript_Burn, true);
        } else {
            // In flight: from El Jefe to the cell on an arc as high as half
            // the distance, facing along its path.
            const float u = (t - landTime) / float(g_elJefeGridAttackTellDuration);
            ape::Vec3 toCell;
            ape::Vec3Sub(toCell, cell.position, origin);
            const float distance = ape::Vec3Length(toCell);
            ape::Vec3 point = {cell.position.x * (1.0f - u) + origin.x * u,
                               cell.position.y * (1.0f - u) + origin.y * u,
                               cell.position.z * (1.0f - u) + origin.z * u, 0.0f};
            const ape::Vec3 previous = cell.effect->transform.translation;
            point.y += distance * ape::FastSin(u * 3.14159f) * 0.5f;

            ape::Matrix34 frame;
            ape::Matrix34FromRotationTranslation(frame, transform, point);
            if (std::fabs(previous.x - point.x) >= 1e-05f || std::fabs(previous.y - point.y) >= 1e-05f ||
                std::fabs(previous.z - point.z) >= 1e-05f) {
                ape::Vec3 ahead;
                ape::Vec3Sub(ahead, point, previous);
                ape::Vec3Normalize(ahead);
                ape::Vec3 up;
                ape::Vec3Cross(up, ahead, frame.xAxis);
                ape::Vec3Normalize(up);
                frame.zAxis = ahead;
                frame.yAxis = up;
                ape::Vec3Cross(frame.xAxis, up, ahead);
            }
            if (cell.timer - dt < landTime) {
                cell.effect->SetTimeScale(kGridScript_Land, true);
                frame.translation = cell.position;
            }
            cell.effect->SetTransform(frame);
        }

        cell.timer -= dt;
        if (cell.timer < 0.0f) {
            cell.effect->Release(true);
            cell.effect = nullptr;
        }
    }
}

// @func 0x0004B4A8 ElJefeAI::UpdateLightning
void ElJefeAI::UpdateLightning(float dt)
{
    lightningTimer -= dt;
    if (lightningTimer >= 0.0f)
        return;
    lightningTimer = ape::RandomRange(g_elJefeLightningMinTime, g_elJefeLightningMaxTime, ape::g_gameRandom);
    const uint32_t scriptName = ape::NameHash("Lightning0") + uint32_t(ape::RandomInt(ape::g_gameRandom, 0, 9));
    if (ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(scriptName, 0, true)) {
        auto* instance = new ape::ApeAnimScriptInstance(script);
        instance->SetRemoveWhenFinished(true);
        ape::ApeAnimScriptInstance::Register(instance);
    }
}

namespace {
constexpr uint32_t kTower1 = ape::NameHash("Tower1");
constexpr uint32_t kTower3 = ape::NameHash("Tower3");
bool IsTowerName(uint32_t name) { return name >= kTower1 && name <= kTower3; }
constexpr int kState_TowerDown = 0x10;
constexpr int kState_Dizzy = 0x12;
constexpr int kState_Finale = 0x14;
} // namespace

namespace {
constexpr uint32_t kDef_ElectricOrb = ape::NameHash("ElJefe_ElectricOrb");
constexpr float kGridSpacing = 4.1f;
// The grid's corner cell "A0" relative to El Jefe.
constexpr float kGridOriginX = 12.3f;
constexpr float kGridOriginZ = 8.2f;
} // namespace

namespace {
constexpr int kState_BeamWide = 9;
constexpr uint32_t kTypeBit_BeamTarget = 5;   // scripted entities (as for the arena boxes)
} // namespace

// @func 0x0004BCF0 ElJefeAI::AddBeamHitVolume
void ElJefeAI::AddBeamHitVolume(uint32_t bone)
{
    auto* combat = static_cast<components::CombatComponent*>(entity::EntityComponent03(entity));
    components::CombatAttack::VolumeShape box;
    box.shape = components::CombatAttack::kShape_Box;
    box.extent[0] = 0.5f;
    box.extent[1] = 13.0f;
    box.extent[2] = state == kState_BeamWide ? 3.0f : 1.0f;
    if (!combat)
        return;
    components::HitVolumeDamage damage;
    damage.reaction = kReaction_Knockdown;
    damage.damage = g_elJefeElectricBeamDamage;
    // Hanging from the bone. NOTE: the rotation is the console identity
    // matrix 0x01164C50 (assumed).
    ape::Matrix34 offset = ape::world::kWorldIdentity;
    offset.translation = {0.0f, -13.0f, 0.0f, 0.0f};
    combat->AddHitVolume(box, damage, offset, bone);
}

// NOTE: the console passes a second argument that is not used.
// @func 0x0004BE50 ElJefeAI::UpdateElectricBeam
void ElJefeAI::UpdateElectricBeam(float dt, uint32_t bone, bool restartVolume)
{
    if (auto* combat = static_cast<components::CombatComponent*>(entity::EntityComponent03(entity))) {
        combat->UpdateHitVolumes(dt);
        if (restartVolume) {
            combat->RemoveHitVolume(bone);
            AddBeamHitVolume(bone);
        }
    }

    entity::EntityHitRecord hit;
    hit.source = character;
    hit.reaction = kReaction_Knockdown;
    hit.damageBits = 0;
    hit.flags = uint16_t(3u << 13);
    if (character && (character->classBits & 1))
        hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
    hit.vec10 = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    hit.data.knock.amount = g_elJefeElectricBeamDamage;
    hit.data.knock.knockback = 0.0f;

    const ape::world::ApeSkeletonBone* skeletonBone = character ? character->GetBoneByName(bone) : nullptr;
    physics::World* world = physics::CurrentWorld();
    if (!skeletonBone || !world)
        return;
    ape::Matrix34 frame = *skeletonBone->model;
    ape::Matrix34PostMultiply(frame, character->transform);

    const float range = g_elJefeElectricBeamRange;
    const float radiusSq = float(g_elJefeElectricBeamRadius) * float(g_elJefeElectricBeamRadius);
    const ape::Vec3 start = frame.translation;
    const ape::Vec3 end = {start.x - frame.yAxis.x * range, start.y - frame.yAxis.y * range,
                           start.z - frame.yAxis.z * range, 0.0f};
    const ape::Aabb box{{start.x - range, start.y - range, start.z - range, 0.0f},
                        {start.x + range, start.y + range, start.z + range, 0.0f}};
    std::vector<physics::WorldObject*> objects;
    world->QueryAabb(box, false, objects);
    for (physics::WorldObject* object : objects) {
        physics::Body* body = object->AsBody();
        if (!body)
            continue;
        Entity* target = physics::OwnerEntity(body);
        if (!target || !target->HasTypeBit(kTypeBit_BeamTarget))
            continue;
        const ape::Vec3 closest = ClosestPointOnSegment(start, end, body->Position());
        const float dx = closest.x - body->Position().x;
        const float dz = closest.z - body->Position().z;
        if (dx * dx + dz * dz < radiusSq)
            static_cast<entity::ScriptedEntity*>(target)->OnHitCategory3(hit);
    }
}

namespace {
constexpr uint32_t kReaction_FireRing = ape::NameHash("Fire");
constexpr uint32_t kTypeBit_HitPlayer = 1;   // the player must be a scripted entity
constexpr float kFireRingPush = 10.0f;
} // namespace

// NOTE: large rings also stop at FireRingRange (LargeFireRingRange is not
// read).
// @func 0x0004C478 ElJefeAI::UpdateFireRings
void ElJefeAI::UpdateFireRings(float dt)
{
    Entity* player = PlayerCharacter();
    if (!player || !player->HasTypeBit(kTypeBit_HitPlayer))
        return;
    for (FireRing& ring : fireRings) {
        if (!ring.active)
            continue;
        ring.radius += dt * (ring.large ? g_elJefeLargeFireRingSpeed : g_elJefeFireRingSpeed);
        if (ring.radius > g_elJefeFireRingRange) {
            ring.active = false;
            continue;
        }
        const float height = ring.large ? g_elJefeLargeFireRingHeight : g_elJefeFireRingHeight;
        const float band = ring.large ? g_elJefeLargeFireRingRadius : g_elJefeFireRingRadius;
        const float damage = ring.large ? g_elJefeLargeFireRingDamage : g_elJefeFireRingDamage;
        const float impulse = ring.large ? g_elJefeLargeFireRingImpulse : g_elJefeFireRingImpulse;
        const ape::Vec3 centre = InstancePosition(proxyPoint->object);

        // The point of the ring nearest the player (flat).
        const ape::Vec3 playerPos = player->transform.translation;
        float dx = playerPos.x - centre.x, dz = playerPos.z - centre.z;
        const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
        const ape::Vec3 onRing = {centre.x + dx * inv * ring.radius, centre.y, centre.z + dz * inv * ring.radius, 0.0f};

        entity::EntityHitRecord hit;
        hit.source = character;
        hit.reaction = kReaction_FireRing;
        hit.damageBits = 0;
        hit.flags = uint16_t(3u << 13);
        if (character && (character->classBits & 1))
            hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.vec10 = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
        hit.data.knock.amount = damage;
        hit.data.knock.knockback = impulse;
        const float rise = playerPos.y - onRing.y;
        dx = playerPos.x - onRing.x;
        dz = playerPos.z - onRing.z;
        if (rise > -0.5f && rise < height && dx * dx + dz * dz < band * band)
            static_cast<entity::ScriptedEntity*>(player)->OnHitCategory3(hit);

        // Bodies on the ring's band.
        physics::World* world = physics::CurrentWorld();
        if (!world)
            continue;
        const ape::Aabb box{{centre.x - ring.radius, centre.y - ring.radius, centre.z - ring.radius, 0.0f},
                            {centre.x + ring.radius, centre.y + ring.radius, centre.z + ring.radius, 0.0f}};
        std::vector<physics::WorldObject*> objects;
        world->QueryAabb(box, false, objects);
        for (physics::WorldObject* object : objects) {
            physics::Body* body = object->AsBody();
            if (!body)
                continue;
            Entity* owner = physics::OwnerEntity(body);
            auto* scripted = owner && owner->HasTypeBit(kTypeBit_Scripted) ? static_cast<entity::ScriptedEntity*>(owner)
                                                                          : nullptr;
            if (!scripted && !body->IsDynamic())
                continue;
            const ape::Vec3 offset = {body->Position().x - centre.x, body->Position().y - centre.y,
                                      body->Position().z - centre.z, 0.0f};
            const float flatSq = offset.x * offset.x + offset.z * offset.z;
            const float inner = ring.radius - band, outer = ring.radius + band;
            if (!(flatSq > inner * inner && flatSq < outer * outer && offset.y > -1.0f && offset.y < height))
                continue;
            if (scripted && !scripted->IsInvulnerable() && !(scripted->stateFlags & 0x00010000u) &&
                spawnedCount + 1 < kMaxSpawned) {
                spawned[spawnedCount] = scripted;
                scripted->AddRef();
                scripted->stateFlags |= 0x00010000u;   // collected
                ++spawnedCount;
            }
            // NOTE: the console scales the whole offset by its flat length.
            ape::Vec3 push = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
            if (flatSq > 0.0f) {
                const float scale = 1.0f / std::sqrt(flatSq);
                push = {offset.x * scale, offset.y * scale, offset.z * scale, 0.0f};
            }
            body->ApplyLinearImpulse({push.x * kFireRingPush, push.y * kFireRingPush, push.z * kFireRingPush, 0.0f});
        }
    }
}

// @func 0x00050EB8 ElJefeAI::UpdateState
void ElJefeAI::UpdateState(float dt)
{
    stateTime += dt;
    switch (state) {
    case 0:   // standing or throwing on his point: the player reaching the next trigger drives him on
    case 3:
    case 4:
    case 5: {
        transform.translation = InstancePosition(proxyPoint->object);
        if (IsTowerName(towerName) || field_6DC == 1)
            return;
        Entity* trigger = proxyTriggers[field_6DC];
        if (trigger && entity::TriggerOccupantCount(trigger) != 0)
            SetState(kState_TowerDown);
        return;
    }
    case 0x0E: {
        // The grid attack: every wave puts electric orbs on the pattern's
        // cells ("A0".."Z9": column letter along z, row digit along x;
        // "P" the player's cell, "." ends the wave).
        entity::EntityDef* orbDef = entity::FindEntityDef(kDef_ElectricOrb);
        const ape::Vec3 origin = {transform.translation.x - kGridOriginX, transform.translation.y,
                                  transform.translation.z - kGridOriginZ, 0.0f};
        const char* gridPattern = stage3Arena ? g_elJefeGridPatternTower3.Get() : g_elJefeGridPatternTower2.Get();
        gridTimer -= dt;
        if (gridTimer > 0.0f)
            return;
        field_6F0 = int32_t(std::strlen(gridPattern)) / 2;
        for (; field_6EC < field_6F0; ++field_6EC) {
            const char letter = gridPattern[field_6EC * 2];
            if (letter == '.') {
                ++field_6EC;
                break;
            }
            ape::Vec3 position;
            if (letter == 'P') {
                Entity* player = PlayerCharacter();
                if (!player)
                    break;
                position = {player->transform.translation.x, transform.translation.y,
                            player->transform.translation.z, 0.0f};
            } else {
                const int row = gridPattern[field_6EC * 2 + 1] - '0';
                const int column = letter - 'A';
                position = {origin.x + float(row) * kGridSpacing, origin.y, origin.z + float(column) * kGridSpacing,
                            0.0f};
            }
            for (int i = 0; i < kGridCells; ++i) {
                GridCell& cell = gridCells[i];
                if (cell.timer > 0.0f)
                    continue;
                cell.timer = float(g_elJefeGridAttackArcDuration) + float(g_elJefeGridAttackTellDuration) +
                             float(g_elJefeGridAttackDamageDuration);
                cell.position = position;
                // The orb starts at El Jefe (UpdateGridAttack throws it).
                const char* name = ape::TempFormat("INST_ElectricOrb_%d", i);
                entity::EntityPlacement placement(name, orbDef, nullptr, transform, ape::world::kWorldUnitScale,
                                                  true, false, 0);
                cell.effect = orbDef ? orbDef->Spawn(&placement) : nullptr;
                break;
            }
        }
        gridTimer = g_elJefeGridAttackRate;
        return;
    }
    case kState_Dizzy: {
        float stunned = g_elJefeStunnedTimeTower1;
        if (towerName == kTower1 + 1)
            stunned = g_elJefeStunnedTimeTower2;
        else if (towerName == kTower3)
            stunned = g_elJefeStunnedTimeTower3;
        if (stateTime >= stunned)
            SetState(0x13);
        return;
    }
    default:
        return;
    }
}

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
    case ape::NameHash("Sly_Attack_Forehand"): clip = 0x27C431B3u; break;
    case ape::NameHash("Sly_Attack_Backhand"): clip = 0x27C431ADu; break;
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
    case ape::NameHash("Random"): {  // a random point of the chain
        const int steps = ape::RandomInt(ape::g_gameRandom, 0, stage.head->childCount);
        stage.point = stage.head;
        for (int i = 0; i < steps; ++i)
            stage.point = table->AtIndex(stage.point->prev);
        break;
    }
    case ape::NameHash("Sequential"):
    case ape::NameHash("Burst6NoDirect"):
    case ape::NameHash("burst2"):
    case ape::NameHash("burst3"):
    case ape::NameHash("burst4"):
    case ape::NameHash("burst5"):
    case ape::NameHash("burst6"):
    case 0x75DCAF1Fu:     // the next point (the chain wraps)
        if (field_713) {
            field_713 = 0;
            break;
        }
        stage.point = table->AtIndex(stage.point->prev);
        break;
    case ape::NameHash("SingleSequence"):
    case ape::NameHash("SingleBurst"):     // the next point, none past the end
        if (stage.point)
            stage.point = stage.point->prev == stage.point->head ? nullptr : table->AtIndex(stage.point->prev);
        break;
    case ape::NameHash("Direct"):
        stage.point = nullptr;
        break;
    case ape::NameHash("Closest"): {  // the point nearest the target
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

// @func 0x0004EF38 ElJefeAI::ChooseState
void ElJefeAI::ChooseState()
{
    constexpr uint32_t kClip_Dizzy = 0x9E2FFF07u;   // NOTE: clip name unknown
    if (CrittersMayNotCharge() || state == 0x14 || state == 0x15)
        return;
    Entity* player = PlayerCharacter();
    if (!player || CharacterIsDead(player)) {
        SetState(0x15);
        return;
    }
    switch (state) {
    case 0x12:   // dizzy: the loop starts over
        if (CharacterPlayClip(characterComp, kClip_Dizzy))
            currentClip = kClip_Dizzy;
        CharacterResetClipLoops(characterComp);
        return;
    case 0x0E:
        if (field_6EC >= field_6F0)
            SetState(0x0F);
        else
            CharacterResetClipLoops(characterComp);
        return;
    case 0x0D:
        SetState(0x0E);
        return;
    case 8:
        SetState(9);
        return;
    default:
        break;
    }

    auto runTower = [this](int tower) {
        switch (tower) {
        case 1: RunPatternStep(g_elJefeTower1IdleSpeedMul, g_elJefeTower1Pattern.Get()); break;
        case 2: RunPatternStep(g_elJefeTower2IdleSpeedMul, g_elJefeTower2Pattern.Get()); break;
        default: RunPatternStep(g_elJefeTower3IdleSpeedMul, g_elJefeTower3Pattern.Get()); break;
        }
    };
    if (!field_41C) {
        if (stage1Arena)
            runTower(1);
        else if (stage2Reached)
            runTower(2);
        else if (stage3Arena)
            runTower(3);
        else
            SetState(field_6DC == 2 || field_6DC == 5 || field_6DC == 7 ? 0 : 4);
        return;
    }
    switch (towerName) {
    case ape::NameHash("Tower1"): runTower(1); return;
    case ape::NameHash("Tower2"): runTower(2); return;
    case ape::NameHash("Tower3"): runTower(3); return;
    case ape::NameHash("idle"):
        SetState(4);
        return;
    case ape::NameHash("Burst6NoDirect"):
    case ape::NameHash("SingleSequence"):
    case ape::NameHash("Random"):
    case ape::NameHash("Closest"):
    case ape::NameHash("SingleBurst"):
    case ape::NameHash("Sequential"):
    case ape::NameHash("burst2"):
    case ape::NameHash("burst3"):
    case ape::NameHash("burst4"):
    case ape::NameHash("burst5"):
    case ape::NameHash("burst6"):
    case 0x75DCAF1Fu:
    case ape::NameHash("Direct"):  // stage point moves (see Slot50)
        if (field_6DC == 1 && field_715)
            SetState(0x10);
        else if (!field_41C->point && towerName == ape::NameHash("SingleBurst"))
            SetState(4);
        else
            SetState(5);
        return;
    default:
        return;
    }
}

// @func 0x000515A4 ElJefeAI::ExitState
void ElJefeAI::ExitState()
{
    switch (state) {
    case 5:
        if (!stage2Cleared && field_6DC == 4) {
            stage2Cleared = true;
            ClearArenaBox({-90.0f, 250.0f, 50.0f, 0.0f}, {-30.0f, 318.0f, 90.0f, 0.0f}, true);
        }
        break;
    case 6:
        if (Entity* player = PlayerCharacter()) {
            (void)player;
            entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
            camera::CameraMode* top = gameCamera ? gameCamera->TopMode() : nullptr;
            if (top && top->GetType() == camera::kCamMode_Default)
                static_cast<camera::DefaultCameraMode*>(top)->LoadTargetSettings();
        }
        break;
    case 9:
    case 10:
    case 11:
    case 12:
        character->SetTimeScale(ape::NameHash("LightningOff"), true);   // NOTE: slot 32 given a hash here
        break;
    case 0x10: {   // on to the next point of the patrol
        proxyPoint = GetAIProxyPointTable()->AtIndex(proxyPoint->prev);
        transform = InstanceTransform(proxyPoint->object);
        entity->SetTransform(transform);
        BodySetEnabled(body, true);
        if (field_6DC == 2) {
            SetNamedTriggerEnabled(0x3211271Cu, false);
        } else if (field_6DC == 5) {
            SetNamedTriggerEnabled(0x5A9A051Bu, false);
            SetNamedTriggerEnabled(0x7C90A6D8u, false);
        } else if (field_6DC == 7) {
            SetNamedTriggerEnabled(0xABCF39F0u, false);
            SetNamedTriggerEnabled(0xABCF39F1u, false);
        }
        break;
    }
    case 0x11:
        character->SetTimeScale(ape::NameHash("flameSwordsOn"), true);
        GameWorldSetBossFlag(false);
        break;
    case 0x12:
        if (stateScript) {
            stateScript->SetRemoveWhenFinished(true);   // NOTE: flag 0x200 of +0x88
            stateScript = nullptr;
        }
        break;
    default:
        break;
    }
    if (EntityComponent* combat = entity::EntityComponent03(entity))
        static_cast<components::CombatComponent*>(combat)->RemoveAllHitVolumes();
    field_6F9 = 0;
    field_6FA = 0;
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

namespace sly {
namespace levels {
namespace ai {

namespace {
constexpr uint32_t kTypeBit_TriggerVolume = 22;
constexpr uint32_t kTower2 = ape::NameHash("Tower2");
constexpr uint32_t kProp_19F541C5 = 0x19F541C5u;
constexpr uint32_t kTrigger_ABCF39F0 = 0xABCF39F0u;
constexpr uint32_t kTrigger_ABCF39F1 = 0xABCF39F1u;
// Checkpoints of the tracked job the fight can be resumed at.
constexpr uint32_t kCheckpoint_Tower3 = ape::NameHash("Defeat El Jefe");
constexpr uint32_t kCheckpoint_Tower2 = 0x984BCF72u;
constexpr uint32_t kCheckpoint_Tower1 = 0x984BCF53u;
constexpr uint32_t kCheckpoint_AfterTower2 = 0x8302C745u;
constexpr uint32_t kCheckpoint_AfterTower1 = 0x8302C744u;
// Game world flags1C bit 4. NOTE: set while the arena of a checkpoint is
// restored; meaning unknown.
constexpr uint8_t kGameFlag_RestoringArena = 0x10;

const ape::TuningHash* const kStageCommands[20] = {
    &g_elJefeStage1,  &g_elJefeStage2,  &g_elJefeStage3,  &g_elJefeStage4,  &g_elJefeStage5,
    &g_elJefeStage6,  &g_elJefeStage7,  &g_elJefeStage8,  &g_elJefeStage9,  &g_elJefeStage10,
    &g_elJefeStage11, &g_elJefeStage12, &g_elJefeStage13, &g_elJefeStage14, &g_elJefeStage15,
    &g_elJefeStage16, &g_elJefeStage17, &g_elJefeStage18, &g_elJefeStage19, &g_elJefeStage20,
};

bool StartsWith(const char* name, const char* prefix)
{
    return std::strncmp(name, prefix, std::strlen(prefix)) == 0;
}
uint32_t NumberAt(const char* text) { return uint32_t(std::strtoul(text, nullptr, 10)); }
} // namespace

// @func 0x00049E78 ElJefeAI::EnterStage2Done
// The second tower is down: its health threshold, the lift platform at its
// top position, the pieces of the tower removed, the damaged platform
// spawned (its "broken" clip at the end), the passage trigger on, the cliff
// of tower 2 off and the boxes of the way up cleared.
void ElJefeAI::EnterStage2Done()
{
    EnterStage2();
    auto* body = static_cast<entity::ScriptedEntity*>(character);
    const float cap = body->maxHealth * g_elJefeTower2Threshold;
    body->health = std::fmax(0.0f, std::fmin(body->maxHealth, cap));

    if (Entity* lift = entity::FindEntity(ape::NameHash("INST_CraneA110"))) {
        if (ape::world::ApeObj* top = ape::world::FindObject(0xF48AAA07u, ape::world::kObjType_PointInstance))
            lift->SetTransform(top->GetLocal());
        lift->PlayClipByHash(1.0f, 0.0f, 0.0f, ape::NameHash("CraneA_Idle_Down"), 0, true);
    }
    static constexpr uint32_t kTowerPieces[9] = {ape::NameHash("INST_DamagedPlatformB100"), ape::NameHash("INST_PlatformAA66"), ape::NameHash("INST_PlatformAA67"), 0x0FD55B47u, 0x0FD55B48u,
                                                 0x0FD55B4Bu, 0x0FD55B66u, 0x0FD55B6Au, 0x579024CDu};
    for (uint32_t name : kTowerPieces) {
        if (Entity* piece = entity::FindEntity(name)) {
            piece->SetVisible(false, true, true, true);
            piece->Release(true);
        }
    }
    entity::EntityDef* platformDef = entity::FindEntityDef(ape::NameHash("DamagedPlatformA"));
    ape::world::ApeObj* platformPoint = ape::world::FindObject(ape::NameHash("Spawn_SmashRoof"), ape::world::kObjType_PointInstance);
    if (platformDef && platformPoint) {
        entity::EntityPlacement placement("INST_DamagedPlatformA", platformDef, nullptr, platformPoint->GetLocal(),
                                          {1.0f, 1.0f, 1.0f, 0.0f}, true, false, 0);
        if (Entity* platform = entity::SpawnFromDef(platformDef, placement)) {
            platform->PlayClipByHash(1.0f, 0.0f, 0.0f, 0x5F01C1BFu, 0, false);
            platform->SetAnimElapsed(1.0f, true, 0);
        }
    }
    ClearArenaBox({-90.0f, 318.0f, 50.0f, 0.0f}, {-30.0f, 340.0f, 90.0f, 0.0f}, false);
    EnterStage3();
}

// @func 0x0004A5A8 ElJefeAI::Attach
void ElJefeAI::Attach(Entity* attached)
{
    AIController::Attach(attached);
    std::fill(std::begin(proxyTriggers), std::end(proxyTriggers), nullptr);
    std::fill(std::begin(towerTriggers), std::end(towerTriggers), nullptr);
    std::fill(std::begin(stageTriggers), std::end(stageTriggers), nullptr);
    std::fill(std::begin(towerStages), std::end(towerStages), 0);
    for (Stage& stage : stages)
        stage = Stage{};

    // The arena's trigger volumes, by name.
    ape::ApeTArray<Entity*> triggers(4);
    entity::CollectEntitiesOfType(kTypeBit_TriggerVolume, triggers);
    AIProxyPointTable* table = GetAIProxyPointTable();
    for (uint16_t i = 0; i < triggers.Count(); ++i) {
        Entity* trigger = triggers[i];
        const char* name = trigger->GetDebugName();
        if (StartsWith(name, "Trigger_ProxyPt_ElJefe")) {
            const uint32_t number = NumberAt(name + 22);
            if (number >= 2 && number < 22)
                proxyTriggers[number - 2] = trigger;
        } else if (StartsWith(name, "Trigger_EJA_S")) {
            // "Trigger_EJA_Sgg_nn": stage nn of group gg, standing on the
            // proxy point "SAIProxyPt_EJA_nn_A".
            const uint32_t number = NumberAt(name + 16);
            if (number < 1 || number > uint32_t(kMaxStages))
                continue;
            const int index = int(number) - 1;
            Stage& stage = stages[index];
            stage.trigger = trigger;
            AIProxyPoint* point =
                table ? table->Find(ape::HashNameNoCase(ape::TempFormat("SAIProxyPt_EJA_%02d_A", number))) : nullptr;
            stage.point = point;
            stage.head = point;
            stage.field_0C = uint32_t((name[13] - '0') * 10 + (name[14] - '0') - 1);
            stage.field_10 = uint32_t(index);
            if (index < 20) {
                const uint32_t command = kStageCommands[index]->Get();
                if (command >= kTower1 && command <= kTower3) {
                    towerTriggers[command - kTower1] = trigger;
                    towerStages[command - kTower1] = index;
                }
            }
        } else if (StartsWith(name, "TriggerCliff_Tower")) {
            const uint32_t number = NumberAt(name + 19);
            if (number >= 1 && number <= 3)
                stageTriggers[number - 1] = trigger;
            SetTriggerEnabled(trigger, false);
        } else if (trigger->nameHash == kTrigger_F6CB1B5C) {
            SetTriggerEnabled(trigger, false);
        }
    }

    field_6DC = 0;
    stageIndex = 0;
    field_41C = nullptr;
    camera = nullptr;
    reflectedHits = 0;
    tintTimer = 0.0f;
    towerName = 0;
    patternPos = 0;
    field_715 = false;
    field_716 = 0;
    stage1Arena = stage2Reached = stage3Arena = stage2Cleared = stage3Reached = false;
    field_711 = field_713 = 0;
    towerScriptOn = false;
    field_6F9 = field_6FA = 0;
    lightningTimer = ape::RandomRange(g_elJefeLightningMinTime, g_elJefeLightningMaxTime, ape::g_gameRandom);
    auto* body = static_cast<entity::ScriptedEntity*>(character);
    body->maxHealth = g_elJefeHealth;
    body->health = std::fmax(float(g_elJefeHealth), 0.0f);
    for (GridCell& cell : gridCells) {
        cell.timer = 0.0f;
        cell.effect = nullptr;
    }
    std::fill(std::begin(spawned), std::end(spawned), nullptr);
    spawnedCount = 0;

    // Resuming at a checkpoint: the arena as it was when it was reached.
    g_game->flags1C |= kGameFlag_RestoringArena;
    const goals::Goal* job = game::GetJobManager() ? game::GetJobManager()->trackedGoal : nullptr;
    switch (job ? job->nameHash : 0u) {
    case kCheckpoint_Tower3:
        EnterStage2Done();
        SetNamedTriggerEnabled(kTrigger_ABCF39F0, false);
        SetNamedTriggerEnabled(kTrigger_ABCF39F1, false);
        stage3Arena = true;
        SetTriggerEnabled(stageTriggers[2], true);
        SetNamedVisible(kProp_19F541C5, false);
        stageIndex = towerStages[2];
        field_6DC = 7;
        towerName = kTower3;
        field_41C = &stages[towerStages[2]];
        break;
    case kCheckpoint_Tower2:
        EnterStage2();
        stageIndex = towerStages[1];
        field_6DC = 5;
        towerName = kTower2;
        field_41C = &stages[towerStages[1]];
        break;
    case kCheckpoint_Tower1:
        EnterStage1Arena();
        stageIndex = towerStages[0];
        towerName = kTower1;
        field_6DC = 2;
        field_41C = &stages[towerStages[0]];
        break;
    case kCheckpoint_AfterTower2:
        EnterStage2Done();
        field_6DC = 6;
        stageIndex = towerStages[1] + 1;
        break;
    case kCheckpoint_AfterTower1:
        EnterStage1();
        field_6DC = 3;
        stageIndex = towerStages[0] + 1;
        break;
    default:
        break;
    }
    g_game->flags1C &= uint8_t(~kGameFlag_RestoringArena);
    hud::SetContextByString(character, "ElJefe");

    // He starts field_6DC points along his patrol chain.
    for (uint32_t i = 0; i < field_6DC && proxyPoint; ++i)
        proxyPoint = table->AtIndex(proxyPoint->prev);
    if (proxyPoint) {
        const ape::Matrix34 at = InstanceTransform(proxyPoint->object);
        transform.xAxis = {at.xAxis.x, at.xAxis.y, at.xAxis.z, transform.xAxis.pad};
        transform.yAxis = {at.yAxis.x, at.yAxis.y, at.yAxis.z, transform.yAxis.pad};
        transform.zAxis = {at.zAxis.x, at.zAxis.y, at.zAxis.z, transform.zAxis.pad};
        transform.translation = {at.translation.x, at.translation.y, at.translation.z, transform.translation.pad};
    }
    EntitySetTransform(entity, transform);
    SetState(4);
}

namespace {
constexpr uint32_t kBone_BeamLeft = ape::NameHash("SwordA");  // NOTE: bone names not in the binary
constexpr uint32_t kBone_BeamRight = ape::NameHash("SwordB");
constexpr uint32_t kEnt_OutOfPlayA = 0x40u;          // Entity::flags bits 6 and 5
constexpr uint32_t kEnt_OutOfPlayB = 0x20u;
constexpr uint32_t kTypeBit_PlayerScripted = 1;
constexpr uint32_t kTypeBit_PlayerCharacter = 3;
constexpr uint32_t kTrigger_Stage1Arena = ape::NameHash("Trigger_EJA_S03_06");
constexpr uint32_t kTrigger_Stage2Arena = 0x2C2FD77Du;
constexpr uint32_t kTrigger_Stage3Arena = 0x2C2FD77Eu;
constexpr uint32_t kScriptState_Tower = ape::NameHash("ShowThrowRadius");  // NOTE: script state names unknown
constexpr uint32_t kScriptState_TowerOff = 0xC19E1056u;
constexpr int kSkin_ElJefeFight = 2;                     // NOTE: Character::skinMode value given to the player

// Whether `name` is a trigger volume holding someone.
Entity* OccupiedTrigger(uint32_t name)
{
    Entity* trigger = entity::FindEntity(name);
    if (trigger && trigger->HasTypeBit(kTypeBit_Trigger) && entity::TriggerOccupantCount(trigger) != 0)
        return trigger;
    return nullptr;
}

void HideNamed(uint32_t name)
{
    if (Entity* prop = entity::FindEntity(name))
        prop->SetVisible(false, true, true, true);
}

// The command word of fight stage `index` (Entity.ElJefe.Stage<index + 1>).
uint32_t StageCommand(int index)
{
    return index >= 0 && index < 20 ? kStageCommands[index]->Get() : 0u;
}

// Target settings of the fight's strafe camera.
void SetStrafeTarget(camera::StrafeSettings& target, float interp, float gimbalRadius, float angle, float yOffset)
{
    target.interp = interp;
    target.gimbalRadius = std::max(gimbalRadius, 0.1f);
    target.angleHome = std::clamp(angle, -89.9f, 89.9f);
    target.posAdjust = {0.0f, yOffset, 0.45f, target.posAdjust.pad};
}
} // namespace

// @func 0x0004CCF8 ElJefeAI::Update
void ElJefeAI::Update(float dt)
{
    UpdateFireRings(dt);
    beamTimer += dt;
    bool newBeamVolume = false;
    if (beamTimer > 0.5f) {
        newBeamVolume = true;
        beamTimer = 0.0f;
    }
    if (field_6F9)
        UpdateElectricBeam(dt, kBone_BeamLeft, newBeamVolume);
    if (field_6FA)
        UpdateElectricBeam(dt, kBone_BeamRight, newBeamVolume);
    UpdateGridAttack(dt);
    if ((character->flags & (kEnt_OutOfPlayA | kEnt_OutOfPlayB)) && state != kState_TowerDown)
        return;
    UpdateLightning(dt);
    KnockOutSpawned();
    AIController::Update(dt);

    Entity* player = PlayerCharacter();
    if (!player || !player->HasTypeBit(kTypeBit_PlayerScripted) || !player->HasTypeBit(kTypeBit_PlayerCharacter))
        return;
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    if (!gameCamera)
        return;
    SetTarget(player);
    auto* playerCharacter = static_cast<entity::Character*>(player);

    // The strafe camera while a tower is ready.
    if (TowerReady()) {
        playerCharacter->skinMode = kSkin_ElJefeFight;
        if (!camera) {
            camera = new camera::StrafeCameraMode(InstancePosition(proxyPoint->object).y, gameCamera, player, entity);
            gameCamera->PushMode(1.0f, camera, false);
        }
        if (playerCharacter->reference1AC != entity)
            playerCharacter->SetReference1AC(entity);
        camera::StrafeSettings& target = static_cast<camera::StrafeCameraMode*>(camera)->target;
        switch (state) {
        case 6:
            SetStrafeTarget(target, g_elJefeFireRingCamInterp, g_elJefeFireRingCamGimbalRadius, g_elJefeFireRingCamAngle,
                            g_elJefeFireRingCamTargetYOffset);
            break;
        case 5:
            SetStrafeTarget(target, g_elJefeFireBallCamInterp, g_elJefeFireBallCamGimbalRadius, g_elJefeFireBallCamAngle,
                            g_elJefeFireBallCamTargetYOffset);
            break;
        case 8: case 9: case 12: case 13: case 14:
            SetStrafeTarget(target, g_elJefeElectricCamInterp, g_elJefeElectricCamGimbalRadius, g_elJefeElectricCamAngle,
                            g_elJefeElectricCamTargetYOffset);
            break;
        case kState_Dizzy: {
            // From the stunned settings up close to the tower settings 10 m away.
            ape::Vec3 offset;
            ape::Vec3Sub(offset, player->transform.translation, transform.translation);
            const float t = std::clamp((ape::Vec3LengthSq(offset) - 2.0f) / 100.0f, 0.0f, 1.0f);
            auto lerp = [t](float from, float to) { return (to - from) * t + from; };
            SetStrafeTarget(target, g_elJefeStunnedCamInterp, lerp(g_elJefeStunnedCamGimbalRadius, g_elJefeTowerCamGimbalRadius),
                            lerp(g_elJefeStunnedCamAngle, g_elJefeTowerCamAngle),
                            lerp(g_elJefeStunnedCamTargetYOffset, g_elJefeTowerCamTargetYOffset));
            break;
        }
        default:
            SetStrafeTarget(target, g_elJefeTowerCamInterp, g_elJefeTowerCamGimbalRadius, g_elJefeTowerCamAngle,
                            g_elJefeTowerCamTargetYOffset);
            break;
        }
    } else {
        playerCharacter->SetReference1AC(nullptr);
        if (camera) {
            gameCamera->RemoveMode(1.0f, camera);
            delete camera;
            camera = nullptr;
        }
    }

    // A spline camera on top looks at him in the first stage and before
    // the first tower (unless DisableDualTargetCam).
    if (camera::CameraMode* top = gameCamera->TopMode(); top && top->GetType() == camera::kCamMode_Spline) {
        auto* spline = static_cast<camera::SplineCameraMode*>(top);
        const bool dualTarget = field_6DC == 1 || (StageCommand(stageIndex + 1) == kTower1 && field_6DC == 2 &&
                                                   !stage1Arena && !g_elJefeDisableDualTargetCam);
        spline->SetLookAt(dualTarget ? character : nullptr);
    }

    if (tintTimer > 0.0f) {
        tintTimer -= dt;
        if (tintTimer <= 0.0f)
            character->SetTint(7.25f, static_cast<entity::Character*>(character)->opacityColor, false);
    }

    if (state != kState_TowerDown &&
        !(StageCommand(stageIndex + 1) == kTower1 && field_6DC == 2 && !stage1Arena)) {
        // Face the target (flat).
        const ape::Vec3 at = GetTargetPosition();
        const float dx = at.x - transform.translation.x, dz = at.z - transform.translation.z;
        const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
        facing = {dx * inv, 0.0f, dz * inv, facing.pad};
    }

    // The player entering the arenas brings up their props and triggers.
    if (!stage1Arena && OccupiedTrigger(kTrigger_Stage1Arena)) {
        stage1Arena = true;
        HideNamed(kProp_19F541C3);
        HideNamed(kProp_8BD1C3E8);
        SetTriggerEnabled(stageTriggers[0], true);
    }
    if (!stage2Reached && OccupiedTrigger(kTrigger_Stage2Arena)) {
        stage2Reached = true;
        SetTriggerEnabled(stageTriggers[1], true);
        HideNamed(kProp_19F541C4);
    }
    if (!stage3Arena && OccupiedTrigger(kTrigger_Stage3Arena)) {
        stage3Arena = true;
        SetTriggerEnabled(stageTriggers[2], true);
        HideNamed(kProp_19F541C5);
    }

    // The stage of the trigger holding the player (or whose tower is
    // ready) and of the current step becomes current.
    if (state != kState_TowerDown) {
        if (field_41C && entity::TriggerOccupantCount(field_41C->trigger) == 0)
            field_41C = nullptr;
        for (Stage& stage : stages) {
            if (!stage.trigger)
                continue;
            if (entity::TriggerOccupantCount(stage.trigger) == 0 && !TowerReady())
                continue;
            if (stage.field_0C == field_6DC)
                field_41C = &stage;
        }
        if (field_41C) {
            stageIndex = int32_t(field_41C->field_10);
            towerName = StageCommand(stageIndex);
        }
    }

    if (state == 0 && field_41C)
        ChooseState();
    const bool onTower = state != kState_TowerDown && IsTowerName(towerName);
    flags0 = uint8_t((flags0 & ~kF0_Bit0) | (onTower ? kF0_Bit0 : 0));
    if (!onTower) {
        if (towerScriptOn) {
            character->SetTimeScale(kScriptState_TowerOff, false);
            towerScriptOn = false;
        }
        return;
    }
    if (state == 0 && TowerReady())
        SetState(1);
    switch (state) {
    case 1: case 6: case kState_TowerDown: case 17: case kState_Dizzy: case 19: case kState_Finale:
        if (towerScriptOn) {
            character->SetTimeScale(kScriptState_TowerOff, false);
            towerScriptOn = false;
        }
        return;
    default:
        break;
    }
    if (!towerScriptOn) {
        character->SetTimeScale(kScriptState_Tower, false);
        towerScriptOn = true;
    }
    ape::Vec3 offset;
    ape::Vec3Sub(offset, player->transform.translation, character->transform.translation);
    const float reach = g_elJefePairedActionDist;
    if (ape::Vec3LengthSq(offset) < reach * reach)
        SetState(17);
}

namespace {
constexpr uint32_t kMsg_LargeFireRing = 0xC9BB4E06u;   // NOTE: message names not in the binary
constexpr uint32_t kMsg_FireRing = 0xC8F8B5C1u;
constexpr uint32_t kMsg_Roar = ape::NameHash("RoarKnockback");
constexpr uint32_t kMsg_BeamLeftOn = 0x5B418AE5u;
constexpr uint32_t kMsg_BeamRightOn = 0x0D4632DEu;
constexpr uint32_t kMsg_BeamsOn = 0xD06C2A35u;
constexpr uint32_t kMsg_BeamsOff = 0x4E14CDF5u;
constexpr uint32_t kMsg_DirectFireball = ape::NameHash("DirectFireball");
constexpr uint32_t kMsg_PairedActionHit = 0x2D8C39A0u;
constexpr uint32_t kMsg_DizzyRecover = 0x2CEDC177u;
constexpr uint32_t kMsg_ClearArenaA = 0xCD260EF9u;
constexpr uint32_t kMsg_ClearArenaB = 0xCD260EF7u;
// One-shot taunt scripts of the three arenas.
constexpr uint32_t kScript_TauntStage1 = 0x2E985EA8u;
constexpr uint32_t kScript_TauntStage2 = 0x2E985EA9u;
constexpr uint32_t kScript_TauntStage3 = 0x2E985EAAu;
constexpr uint32_t kSound_Spark = 0x6BF02F96u;
constexpr uint32_t kSoundKind_AsGiven = ape::NameHash("Ambient");
constexpr uint32_t kBone_SparkHand = ape::NameHash("EyeBone_R");
} // namespace

// @func 0x0004DC28 ElJefeAI::OnMessage
void ElJefeAI::OnMessage(const entity::EntityMessage& msg)
{
    switch (msg.id) {
    case kMsg_LargeFireRing:
    case kMsg_FireRing: {
        if (!field_711) {
            StartOneShotScript(stage3Arena ? kScript_TauntStage3
                                           : stage2Reached ? kScript_TauntStage2 : kScript_TauntStage1);
            field_711 = 1;
        }
        for (FireRing& ring : fireRings) {
            if (ring.active)
                continue;
            ring.radius = 0.0f;
            ring.active = true;
            ring.large = msg.id == kMsg_LargeFireRing;
            break;
        }
        break;
    }
    case kMsg_Roar: {
        // A player near him is thrown back (less hard from above).
        Entity* player = PlayerCharacter();
        if (!player || !player->HasTypeBit(kTypeBit_PlayerScripted) || !player->HasTypeBit(kTypeBit_PlayerCharacter))
            break;
        const ape::Vec3 centre = player->GetCenter();
        const float dx = centre.x - transform.translation.x, dz = centre.z - transform.translation.z;
        const float rise = centre.y - transform.translation.y;
        const float reach = g_elJefePairedActionDist;
        if (!(dx * dx + dz * dz < reach * reach))
            break;
        float strength = g_elJefeRoarKnockback;
        if (rise > 1.5f)
            strength *= 0.5f;
        // NOTE: the console lifts by half the sum of the flat offsets.
        const float up = (dx + dz) * 0.5f;
        const float inv = strength / std::sqrt(dx * dx + up * up + dz * dz);
        static_cast<entity::Character*>(player)->Launch({dx * inv, up * inv, dz * inv, 0.0f});
        break;
    }
    case kMsg_BeamLeftOn:
        AddBeamHitVolume(kBone_BeamLeft);
        field_6F9 = 1;
        break;
    case kMsg_BeamRightOn:
        AddBeamHitVolume(kBone_BeamRight);
        field_6FA = 1;
        break;
    case kMsg_BeamsOn:
        AddBeamHitVolume(kBone_BeamLeft);
        field_6F9 = 1;
        AddBeamHitVolume(kBone_BeamRight);
        field_6FA = 1;
        break;
    case kMsg_BeamsOff:
        if (auto* combat = static_cast<components::CombatComponent*>(entity::EntityComponent03(entity)))
            combat->RemoveAllHitVolumes();
        field_6F9 = 0;
        field_6FA = 0;
        break;
    case kMsg_DirectFireball:
        field_713 = 1;
        break;
    case kMsg_PairedActionHit: {
        Entity* player = PlayerCharacter();
        if (!player || !player->HasTypeBit(kTypeBit_PlayerScripted))
            break;
        if (!static_cast<entity::ScriptedEntity*>(player)->Damage(g_elJefePairedActionDamage, nullptr, 0)) {
            player->SetState(0, 2);
            player->SetState(1, 1);
        }
        break;
    }
    case kMsg_DizzyRecover: {
        // A spark flies off his hand (with a sound in the third arena, once).
        if (!dizzyStarted)
            break;
        if (stage3Arena && !field_716) {
            audio::SoundName* sound = audio::CreateSoundName(kSound_Spark, 0);
            entity->PlaySound(sound, kSoundKind_AsGiven, 0, false, false, 0, 0);
            audio::SoundNameRelease(sound);
        }
        const ape::Matrix34 hand = character->BoneTransformByName(kBone_SparkHand, true, true);
        const ape::Vec3 velocity = {hand.yAxis.x * 2.0f + hand.zAxis.x * 10.0f, hand.yAxis.y * 2.0f + hand.zAxis.y * 10.0f,
                                    hand.yAxis.z * 2.0f + hand.zAxis.z * 10.0f, 0.0f};
        entity::EntityDef* sparkDef = CacheWindResourceB();
        entity::EntityPlacement placement("", sparkDef, nullptr, hand, ape::world::kWorldUnitScale, true, false, 0);
        Entity* spark = sparkDef ? sparkDef->Spawn(&placement) : nullptr;
        if (spark)
            spark->SetVelocity(velocity);
        dizzyStarted = false;
        break;
    }
    case kMsg_ClearArenaA:
        ClearArenaBox({-85.0f, 315.0f, -16.0f, 0.0f}, {-40.0f, 330.0f, 40.0f, 0.0f}, true);
        break;
    case kMsg_ClearArenaB:
        ClearArenaBox({-65.0f, 310.0f, -75.0f, 0.0f}, {-35.0f, 325.0f, -47.0f, 0.0f}, true);
        ClearArenaBox({-70.0f, 310.0f, -45.0f, 0.0f}, {-53.0f, 325.0f, -26.0f, 0.0f}, false);
        field_715 = true;
        break;
    default:
        break;
    }
    AIController::OnMessage(msg);
}

namespace {
constexpr uint64_t kClass_InFight = 0x4000;               // NOTE: class bit 14, set on every state entry
constexpr uint32_t kScriptState_68D061C6 = ape::NameHash("flameSwordsOff");  // NOTE: script states sent to his character
constexpr uint32_t kScriptState_LightningOff = ape::NameHash("LightningOff");
constexpr uint32_t kScriptState_083FFBAD = ape::NameHash("StartDamageDisabled");
constexpr uint32_t kStateScript_Dizzy = ape::NameHash("Daze_HeadRoot");
constexpr uint32_t kCutsceneLibrary = 0x7719A548u;
constexpr uint32_t kSound_Recover = 0xA182BCA2u;
constexpr uint32_t kProp_Finale = 0x1CD5794Fu;
constexpr uint32_t kPoint_Stage4Start = 0xF7BA6309u;
constexpr float kPairedActionDistance = 3.52f;   // the player stands this far in front of him
} // namespace

// @func 0x0004F7A8 ElJefeAI::EnterState
void ElJefeAI::EnterState()
{
    AIController::EnterState();
    character->classBits |= kClass_InFight;
    auto* anim = static_cast<components::AnimComponent*>(characterComp);
    auto playAnim = [this, anim](uint32_t clip) {
        if (anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0))
            currentClip = clip;
    };
    auto queueCutscene = [](uint32_t script) {
        g_game->QueueCutscene(script, kCutsceneLibrary, true, nullptr, 0, 0, nullptr, false, false, false);
    };

    switch (state) {
    case 0:
        if (field_6DC == 2) {
            SetFacing(transform.zAxis);
            PlayClip(0xFE3DFF87u);
        } else {
            PlayClip(ape::NameHash("Idle"));
        }
        break;
    case 1:
        PlayClip(0x1A681903u);
        break;
    case 3:
        PlayClip(ape::NameHash("Fireball_Startup"));
        break;
    case 4:
        PlayClip(ape::NameHash("Fireball_Idle"));
        break;
    case 5:
        // The stage move of the current command.
        switch (towerName) {
        case 0x75DCAF1Fu: playAnim(0xC4228DBDu); break;
        case ape::NameHash("burst6"):
        case ape::NameHash("SingleBurst"): playAnim(0x75F95999u); break;
        case ape::NameHash("burst5"): playAnim(0x75F95998u); break;
        case ape::NameHash("burst4"): playAnim(0x75F95997u); break;
        case ape::NameHash("burst3"): PlayClip(0x75F95996u); break;
        case ape::NameHash("burst2"): PlayClip(0x75F95995u); break;
        case ape::NameHash("Burst6NoDirect"): playAnim(field_6DC == 1 ? 0x47674742u : 0xC423021Cu); break;
        default: playAnim(ape::NameHash("Fireball_Throw")); break;
        }
        break;
    case 6:
        playAnim(ape::NameHash("LargeFireRing"));
        break;
    case 7:
        playAnim(0x0A330B4Du);
        break;
    case 8:
        playAnim(0x50CB99D3u);
        break;
    case 9: {
        // The beam sweeps towards the side the target is on.
        (void)GetTargetPosition();
        const float length = std::sqrt(transform.zAxis.x * transform.zAxis.x + transform.zAxis.z * transform.zAxis.z);
        const ape::Vec3 forward = {transform.zAxis.x / length, 0.0f, transform.zAxis.z / length, 0.0f};
        const float degrees = SignedAngle(forward, facing) * 57.2958f;
        playAnim(degrees < 0.0f ? 0x44A85456u : 0x50B8978Du);
        AddBeamHitVolume(kBone_BeamLeft);
        field_6F9 = 1;
        break;
    }
    case 10:
        playAnim(0x8084BC8Eu);
        break;
    case 12:
        playAnim(0xE837C6D6u);
        break;
    case 13:
        playAnim(0x1C1F303Fu);
        break;
    case 14:
        playAnim(0xB6926707u);
        field_6EC = 0;
        gridTimer = 0.0f;
        break;
    case 15:
        playAnim(0x60BA4BF8u);
        break;
    case kState_TowerDown: {
        Entity* player = PlayerCharacter();
        entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
        if (!player || !gameCamera)
            break;
        character->SetTimeScale(kScriptState_68D061C6, true);
        character->SetTimeScale(kScriptState_LightningOff, true);
        if (camera::CameraMode* top = gameCamera->TopMode(); top && top->GetType() == camera::kCamMode_Default)
            static_cast<camera::DefaultCameraMode*>(top)->LoadTargetSettings();
        if (camera) {
            gameCamera->RemoveMode(1.0f, camera);
            delete camera;
            camera = nullptr;
        }
        // Back on his proxy point with his body off.
        transform = InstanceTransform(proxyPoint->object);
        entity->SetTransform(transform);
        static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(false);
        switch (field_6DC) {
        case 0:
            queueCutscene(ape::NameHash("AltitudeOp_IGC_Traverse1"));
            ElJefeDisableArenaTriggers();
            break;
        case 2:
            queueCutscene(ape::NameHash("AltitudeOp_IGC_Traverse3"));
            ShowStage1Props();
            break;
        case 5:
            queueCutscene(ape::NameHash("AltitudeOp_IGC_Traverse6"));
            EnterStage3();
            break;
        case 4:
            // NOTE: the console copies the point's matrix at +0x10.
            if (WorldObject* start = FindPointInstance(kPoint_Stage4Start))
                transform = InstanceTransform(start);
            [[fallthrough]];
        default: {
            // The traverse clip of the stage ("Traverse_<n>").
            const uint32_t clip = ape::HashNameNoCase(ape::TempFormat("Traverse_%d", int(field_6DC + 1)));
            playAnim(clip);
            break;
        }
        }
        field_711 = 0;
        for (FireRing& ring : fireRings)
            ring.active = false;
        towerName = 0;
        field_41C = nullptr;
        ++field_6DC;
        patternPos = 0;
        break;
    }
    case 17: {
        // The paired action: he turns a quarter to the right on his point,
        // the player faces him 3.52 m in front, the grid and the rings go
        // and the camera cuts to his view before the tower's cut scene.
        ape::Matrix34 frame = InstanceTransform(proxyPoint->object);
        ape::Matrix34 turn;
        ape::MatrixAxisAngle(-1.5708f, turn, {0.0f, 1.0f, 0.0f, 0.0f});   // console global 0x01164B60
        turn.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PreMultiply(frame, turn);
        transform = frame;
        entity->SetTransform(transform);
        character->SetTimeScale(kScriptState_68D061C6, true);
        character->SetTimeScale(kScriptState_LightningOff, true);
        character->SetTimeScale(kScriptState_083FFBAD, true);
        if (Entity* player = PlayerCharacter()) {
            const ape::Matrix34& his = character->transform;
            ape::Matrix34 facingHim;
            facingHim.xAxis = {-his.xAxis.x, -his.xAxis.y, -his.xAxis.z, 0.0f};
            facingHim.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
            facingHim.zAxis = {-his.zAxis.x, -his.zAxis.y, -his.zAxis.z, 0.0f};
            facingHim.translation = {his.translation.x + his.zAxis.x * kPairedActionDistance,
                                     his.translation.y + his.zAxis.y * kPairedActionDistance,
                                     his.translation.z + his.zAxis.z * kPairedActionDistance, 0.0f};
            player->SetTransform(facingHim);
        }
        playAnim(ape::NameHash("GrabSlyNoArmor"));
        for (GridCell& cell : gridCells) {
            cell.timer = 0.0f;
            if (cell.effect) {
                cell.effect->Release(true);
                cell.effect = nullptr;
            }
        }
        for (FireRing& ring : fireRings)
            ring.active = false;
        if (entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr) {
            gameCamera->SetView(camera::CameraViewState(frame, gameCamera->fov, 7.5f), false);
        }
        g_game->cutsceneHudLocked = true;
        switch (towerName) {
        case kTower1: queueCutscene(ape::NameHash("AltitudeOp_IGC_PairedAction")); break;
        case kTower1 + 1: queueCutscene(ape::NameHash("AltitudeOp_IGC_PairedAction2")); break;
        case kTower3: queueCutscene(ape::NameHash("AltitudeOp_IGC_PairedAction3")); break;
        default: break;
        }
        break;
    }
    case kState_Dizzy:
        playAnim(0x91AA4D2Cu);
        character->SetTimeScale(kScriptState_68D061C6, true);
        character->SetTimeScale(kScriptState_LightningOff, true);
        StartStateScript(kStateScript_Dizzy);
        break;
    case 19:
        // Back on his feet; the first time in the third arena silently.
        if (stage3Arena && !field_716) {
            field_716 = 1;
        } else {
            audio::SoundName* sound = audio::CreateSoundName(kSound_Recover, 0);
            entity->PlaySound(sound, kSoundKind_AsGiven, 0, false, false, 0, 0);
            audio::SoundNameRelease(sound);
        }
        playAnim(0x50B2C131u);
        break;
    case kState_Finale:
        if (Entity* prop = entity::FindEntity(kProp_Finale))
            prop->SetVisible(false, true, true, true);
        PostEntityKilledEvent(character, nullptr, 0);
        ++field_6DC;
        playAnim(0xBC03F3C8u);
        break;
    case 21:
        PlayClip(ape::NameHash("Victory"));
        break;
    default:
        break;
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

// openTIT - Pattern boss behaviour (vtable 0x00B0E2F0).
#include "sly/levels/ai/AIBehaviours.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/SplineFollower.h"
#include "sly/entity/EntityDef.h"
#include "sly/gameplay/MinigameClasses.h"
#include "ape/core/ApeString.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "ape/anim/ApeAnimScriptObjectCommands.h"
#include "sly/levels/ai/AIHooks.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/EntityHits.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/levels/ai/AIComponent.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/physics/PhysicsQuery.h"

#include <cfloat>
#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {

constexpr uint32_t kMsg_Kill = ape::NameHash("Death");
constexpr uint32_t kBone_Effect = 0x001F0BAFu;          // NOTE: bone name unknown
constexpr uint32_t kScript_Loop = ape::NameHash("CPUBoss_ShieldLifetime");  // NOTE: script name unknown
constexpr uint32_t kScriptState_Stop = ape::NameHash("Destroy");  // NOTE: state name unknown
constexpr uint32_t kScriptVar_This = ape::NameHash("this");
constexpr int kState_Intro = 0;
constexpr int kState_Dead = 0x0C;

} // namespace

namespace {
constexpr uint32_t kInstance_Arena = ape::NameHash("STATIC_CPUBossLaserA");  // NOTE: instance name unknown
constexpr uint32_t kCollisionLayer_Boss = 9;
// The entity the pattern boss drives (0x00F55830). NOTE: only ever
// written, on the console too.
Entity* g_patternBossEntity = nullptr;
} // namespace

// @func 0x00027A00 PatternBossAI::Attach
// NOTE: the console also clears the byte at +0x133, which the port does not model.
void PatternBossAI::Attach(Entity* newEntity)
{
    AIController::Attach(newEntity);
    field_174 = 0;
    EntitySetEngaged(entity, true);
    AnimControllerSetEngaged(entity, true);
    leashRadius = 3.0f;
    state = kState_Intro;
    field_1C = kState_Intro;
    flags1 |= kF1_Hit;
    hitCount = 0;
    g_patternBossEntity = newEntity;
    bossHome = entity->transform.translation;
    invArenaHeight = 1.0f;
    if (ape::world::ApeObj* arena = ape::world::FindInstance(kInstance_Arena, 0)) {
        ape::Aabb box{{FLT_MAX, FLT_MAX, FLT_MAX, 0.0f}, {-FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f}};
        ape::world::GetObjectWorldBounds(*arena, box);
        invArenaHeight = 1.0f / box.max.y;
    }
    field_15C = 40.0f;
    field_154 = 1.0f;
    field_158 = 0.2f;
    if (entity && entity->HasTypeBit(2)) {
        auto* actor = static_cast<entity::ActorEntity*>(entity);
        actor->SetCollisionFilterLow(kCollisionLayer_Boss);
        actor->projectileFilter = &PatternBossAI::HitFromFront;
        actor->field_18C |= int32_t(0x80000000u);   // its keyframed bodies are left alone (word +0x18C)
        actor->health = std::max(actor->maxHealth, 0.0f);
        if (auto* meter = static_cast<hud::HudMeter*>(hud::Hud().meterA))
            meter->SetFill(1.0f);
    }
    loopScript = nullptr;
    field_178 = false;
    EnterState();
}

// @func 0x0002B430 PatternBossAI::HitFromFront
bool PatternBossAI::HitFromFront(entity::ActorEntity* actor, entity::EntityHitRecord& hit)
{
    ape::Vec3 forward{0.0f, 0.0f, 1.0f, 0.0f};
    ape::Vec3 origin{0.0f, 0.0f, 0.0f, 0.0f};
    const int bone = actor->FindBone(kBone_Effect);
    if (bone >= 0) {
        const ape::world::ApeSkeletonBone* boneData = actor->GetBone(bone);
        ape::Matrix34 frame;
        ape::world::Matrix34Mul(frame, *boneData->model, actor->transform);
        forward = frame.zAxis;
        origin = frame.translation;
    }
    const float dx = hit.vec10.x - origin.x;
    const float dy = hit.vec10.y - origin.y;
    const float dz = hit.vec10.z - origin.z;
    if (dx * forward.x + dy * forward.y + dz * forward.z <= 0.0f)
        return false;
    return std::fabs(dy) < 1.2f;
}

// @func 0x00027C4C PatternBossAI::Update
void PatternBossAI::Update(float dt)
{
    if (entity->flags & (0x40u | 0x20u))
        return;
    AIController::Update(dt);
    PreUpdate(dt);
    UpdateState(dt);
}

// @func 0x00027CFC PatternBossAI::PreUpdate
void PatternBossAI::PreUpdate(float dt)
{
    (void)dt;
    // NOTE: the console looks the bone up but does nothing with it.
    const int bone = entity->FindBone(kBone_Effect);
    if (bone >= 0)
        (void)entity->GetBone(bone);
}

// @func 0x00027D50 PatternBossAI::OnMessage
void PatternBossAI::OnMessage(const entity::EntityMessage& msg)
{
    if (msg.id == kMsg_Kill && state != kState_Dead)
        SetState(kState_Dead);
    AIController::OnMessage(msg);
}

// @func 0x00027DF0 PatternBossAI::OnDamaged
void PatternBossAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    if (amount <= 0.0f)
        return;
    // The damage goes to the entity itself when it is a player type entity.
    // NOTE: the console does not check for the null case.
    Entity* victim = (entity->typeBits[0] & 0x2u) ? entity : nullptr;
    if (victim)
        EntityDamage(victim, amount, info->source, 0);
}

// @func 0x00027E80 PatternBossAI::ChooseState
void PatternBossAI::ChooseState() {}

// @func 0x00027E88 PatternBossAI::Think
bool PatternBossAI::Think(float dt)
{
    (void)dt;
    return false;
}

// @func 0x00027E98 PatternBossAI::SetLoopScript
void PatternBossAI::SetLoopScript(bool on)
{
    if (!on) {
        if (loopScript) {
            loopScript->SetRemoveWhenFinished(true);
            loopScript->SetKeepAlive(false);
            loopScript->SetStateAndUpdate(kScriptState_Stop);
            loopScript = nullptr;
        }
        return;
    }
    if (loopScript)
        return;
    loopScript = ape::ApeAnimScriptInstance::Create(kScript_Loop);
    if (!loopScript)
        return;
    ape::ApeAnimScriptVar* var = loopScript->FindVar(kScriptVar_This);
    if (var && var->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetObject(
            EntityScriptObject(entity));
    loopScript->SetRemoveWhenFinished(false);
    loopScript->SetKeepAlive(true);
    loopScript->Update(1.0f / 60.0f);
}

// @func 0x0002B3BC PatternBossAI::ExitState
void PatternBossAI::ExitState()
{
    if (state == kState_Intro)
        HudSetContext(entity, "CPU");
}

// @func 0x000296BC PatternBossAI::RunPatternStep
void PatternBossAI::RunPatternStep(uint32_t step)
{
    if (++patternCursor >= patternCount)
        patternCursor = 0;
    switch (step) {
    case ape::NameHash("Shoot"):
        SetState(4);
        break;
    case ape::NameHash("Ghost"):
        SetState(3);
        break;
    case ape::NameHash("PanSlow"):
        SetState(7);
        break;
    case 0xFB497E59u:
        SetState(10);
        break;
    case ape::NameHash("Idle"):
    default:
        SetState(2);
        break;
    }
}

namespace {
constexpr uint32_t kBone_Shove = ape::NameHash("body");  // NOTE: bone name unknown
constexpr float kShoveRadius = 7.0f;
constexpr float kShoveDepth = 4.0f;                    // half extent of the query box on z
constexpr int kMaxShoveBodies = 64;                    // NOTE: the console's result array grows
} // namespace

// @func 0x00029118 PatternBossAI::ShoveNearbyEntities
// Physical entities (type bit 0x2000) that are not hidden (0x40) or excluded
// (0x800) and stand within the radius are pushed away from the bone, harder
// the closer they are, with a random push along z.
void PatternBossAI::ShoveNearbyEntities()
{
    if (!entity)
        return;
    // NOTE: without the bone the console measures from the world origin.
    ape::Vec3 origin{0.0f, 0.0f, 0.0f, 0.0f};
    const int bone = entity->FindBone(kBone_Shove);
    if (bone >= 0) {
        ape::Matrix34 frame;
        ape::world::Matrix34Mul(frame, *entity->GetBone(bone)->model, entity->transform);
        origin = frame.translation;
    }

    const ape::Vec3 boxMin{origin.x - kShoveRadius, origin.y - kShoveRadius, origin.z - kShoveDepth, 0.0f};
    const ape::Vec3 boxMax{origin.x + kShoveRadius, origin.y + kShoveRadius, origin.z + kShoveDepth, 0.0f};
    physics::WorldObject* bodies[kMaxShoveBodies];
    const int count = physics::QueryAabbObjects(boxMin, boxMax, bodies, kMaxShoveBodies, false);
    for (int i = 0; i < count; ++i) {
        Entity* other = physics::OwnerEntity(bodies[i]);
        if (!other)
            continue;
        const uint32_t types = other->typeBits[0];
        if ((types & 0x40u) || (types & 0x800u) || !(types & 0x2000u))
            continue;
        const float dx = other->transform.translation.x - origin.x;
        const float dy = other->transform.translation.y - origin.y;
        const float dz = other->transform.translation.z - origin.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!(distance < kShoveRadius))
            continue;
        const float strength = (kShoveRadius - distance) + 0.2f;
        const float inv = 1.0f / distance;
        ape::Vec3 force{};
        force.x = dx * inv * strength * 100.0f;
        force.y = dy * inv * 1.4f * strength * 100.0f;
        force.z = ape::RandomUnit(ape::g_gameRandom) * 10.0f;
        static_cast<entity::PhysicalEntity*>(other)->Shove(force);
    }
}

namespace {
constexpr float kBeamMaxLength = 40.0f;
constexpr float kBeamDepth = 4.0f;                     // extra reach of the query box on z
constexpr int kMaxBeamBodies = 64;                     // NOTE: the console's result array grows
constexpr uint32_t kReaction_Fire = ape::NameHash("Fire");
constexpr uint32_t kScriptVar_BeamMesh = ape::NameHash("LaserABeam");  // NOTE: var names unknown
constexpr uint32_t kScriptVar_BeamEnd = ape::NameHash("localEyeMatrix");
} // namespace

// @func 0x00029868 PatternBossAI::UpdateBeam
// The boss's beam runs from its effect bone along the bone's z axis, at most
// 40 units. The first non-hidden entity (type bit 0x2) in its path stops it
// and takes a "Fire" hit of strength field_158; physical entities (type bit
// 0x2000) standing closer than the beam's end (measured on the ground plane)
// are killed outright. The beam length is kept in field_15C and fed to the
// effect script: the beam mesh is scaled to it and the end point var is set.
void PatternBossAI::UpdateBeam()
{
    ape::Vec3 origin{0.0f, 0.0f, 0.0f, 0.0f};
    ape::Vec3 end{0.0f, 0.0f, kBeamMaxLength, 0.0f};
    const int bone = entity->FindBone(kBone_Effect);
    if (bone >= 0) {
        ape::Matrix34 frame;
        ape::world::Matrix34Mul(frame, *entity->GetBone(bone)->model, entity->transform);
        origin = frame.translation;
        end = {origin.x + frame.zAxis.x * kBeamMaxLength, origin.y + frame.zAxis.y * kBeamMaxLength,
               origin.z + frame.zAxis.z * kBeamMaxLength, 0.0f};
    }
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());

    const float halfWidth = field_154 * 0.5f;
    const ape::Vec3 boxMin{std::min(origin.x, end.x), std::min(origin.y - halfWidth, end.y + halfWidth),
                           std::min(origin.z - kBeamDepth, end.z + kBeamDepth), 0.0f};
    const ape::Vec3 boxMax{std::max(origin.x, end.x), std::max(origin.y - halfWidth, end.y + halfWidth),
                           std::max(origin.z - kBeamDepth, end.z + kBeamDepth), 0.0f};
    ape::Vec3 dir{end.x - origin.x, end.y - origin.y, end.z - origin.z, 0.0f};
    const float invLen = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    dir.x *= invLen;
    dir.y *= invLen;
    dir.z *= invLen;

    physics::WorldObject* bodies[kMaxBeamBodies];
    const int count = physics::QueryAabbObjects(boxMin, boxMax, bodies, kMaxBeamBodies, false);
    Entity* victims[kMaxBeamBodies];
    int victimCount = 0;
    Entity* blocker = nullptr;
    float length = kBeamMaxLength;
    for (int i = 0; i < count; ++i) {
        Entity* other = physics::OwnerEntity(bodies[i]);
        if (other) {
            const uint32_t types = other->typeBits[0];
            if ((types & 0x40u) || (types & 0x800u))
                continue;
            if (types & 0x2000u) {
                victims[victimCount++] = other;
                continue;
            }
        }
        if (other == entity)
            continue;
        // NOTE: the console measures to the body's own position; the owner's
        // translation stands in for it (bodies without an owner are skipped).
        if (!other)
            continue;
        const ape::Vec3& p = other->transform.translation;
        const float dx = p.x - origin.x, dy = p.y - origin.y, dz = p.z - origin.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz) + 1.0f;
        if (distance < length) {
            length = distance;
            blocker = (other->typeBits[0] & 0x2u) ? other : nullptr;
        }
    }

    if (blocker) {
        entity::EntityHitRecord hit;
        hit.source = entity;
        hit.reaction = kReaction_Fire;
        hit.damageBits = 0;
        hit.flags = uint16_t(3u << 13);
        if (entity->classBits & 1)
            hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.vec10 = dir;
        hit.data.knock.amount = field_158;
        hit.data.knock.knockback = 0.0f;
        static_cast<entity::ScriptedEntity*>(blocker)->OnHitCategory3(hit);
    }
    for (int i = 0; i < victimCount; ++i) {
        auto* victim = static_cast<entity::ScriptedEntity*>(victims[i]);
        const float dx = victim->transform.translation.x - origin.x;
        const float dz = victim->transform.translation.z - origin.z;
        if (std::sqrt(dx * dx + dz * dz) < length)
            victim->Damage(victim->maxHealth, entity, 0);
    }

    field_15C = length;
    if (!script)
        return;
    ape::ApeAnimScriptVar* mesh = script->FindVar(kScriptVar_BeamMesh);
    if (mesh) {
        if (ape::ApeRefCounted* object = static_cast<ape::ApeAnimScriptObjectVar*>(mesh)->GetObject()) {
            const ape::Vec3 scale{field_154, length * invArenaHeight, field_154, 0.0f};
            if (auto setScale = ape::GetAnimScriptObjectHooks().setObjectScale)
                setScale(object, scale, false);
        }
    }
    if (ape::ApeAnimScriptVar* endVar = script->FindVar(kScriptVar_BeamEnd))
        static_cast<ape::ApeAnimScriptVec3Var*>(endVar)->SetVec3({0.0f, 0.0f, field_15C, 0.0f});
}

namespace {
constexpr uint32_t kScriptVar_Hit = 0x00011773u;       // int var the effect script sets to 1 on a hit
constexpr uint32_t kClip_Idle = ape::NameHash("Idle");
constexpr uint32_t kClip_Hit = ape::NameHash("DamageLight");  // NOTE: clip names unknown
constexpr uint32_t kClip_Stagger = ape::NameHash("DamageHeavy");
constexpr int kHitsToStagger = 7;
constexpr float kVulnerableTime = 5.0f;
constexpr float kWakeTime = 1.0f;
} // namespace

// Moves on to the next attack: the next step of the pattern when there is
// one, else the state `fallback`.
void PatternBossAI::NextStep(int fallback)
{
    if (pattern)
        RunPatternStep(pattern[patternCursor]);
    else
        SetState(fallback);
}

// The boss stands open to hits (states 2, 6 and 9). Each hit flagged by the
// effect script plays the hit reaction; the seventh staggers it and starts
// the count again. When a reaction ends it goes back to idling; while one
// plays the loop effect may start. After five seconds it moves on.
void PatternBossAI::UpdateVulnerable(ape::ApeAnimScriptIntVar* hitVar, int next)
{
    auto* anim = static_cast<components::AnimComponent*>(characterComp);
    if (hitVar && hitVar->GetInt() == 1) {
        if (anim && !hitReacting) {
            if (++hitCount >= kHitsToStagger) {
                hitReacting = true;
                hitCount = 0;
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Stagger, 0, false, 0);
            } else {
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Hit, 0, false, 0);
            }
        }
        hitVar->SetInt(0);
    }
    if (anim->IsDone(0, false)) {
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Idle, 0, false, 0);
        hitReacting = false;
    } else if (hitReacting) {
        if (field_178 || ape::RandomUnit(ape::g_gameRandom) > 0.6f)
            SetLoopScript(true);
    }
    if (stateTime > kVulnerableTime)
        NextStep(next);
}

// @func 0x0002A1B0 PatternBossAI::UpdateState
// States: 0 waits until its effect bone is on screen, 1 wakes up, 2/6/9 stand
// open to hits, 4/7/10 wind up an attack (until the clip ends), 5/8/11 fire
// the beam for the length of the clip, 12 is the death clip. Every frame ends
// by shoving the entities next to it.
void PatternBossAI::UpdateState(float dt)
{
    stateTime += dt;
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());
    auto* hitVar = static_cast<ape::ApeAnimScriptIntVar*>(script ? script->FindVar(kScriptVar_Hit) : nullptr);
    auto* anim = static_cast<components::AnimComponent*>(characterComp);
    auto clearHit = [&] {
        if (hitVar)
            hitVar->SetInt(0);
        hitReacting = false;
    };

    switch (state) {
    case kState_Intro: {
        if (!sly::g_game->Player(0).character)
            break;
        ape::Vec3 point = entity->transform.translation;
        const int bone = entity->FindBone(kBone_Effect);
        if (bone >= 0) {
            ape::Matrix34 frame;
            ape::world::Matrix34Mul(frame, *entity->GetBone(bone)->model, entity->transform);
            point = frame.translation;
        }
        const ape::Vec3 screen = sly::WorldToScreenPoint(point);
        if (screen.x > 0.0f && screen.x < 1.0f && screen.y > 0.0f && screen.y < 1.0f)
            SetState(1);
        break;
    }
    case 1:
        if (stateTime > kWakeTime) {
            if (pattern) {
                RunPatternStep(pattern[patternCursor]);
            } else {
                SetState(2);
            }
            SetLoopScript(false);
        }
        break;
    case 3:
        // NOTE: the console carries on into the vulnerable update after
        // choosing the next state.
        NextStep(2);
        UpdateVulnerable(hitVar, 4);
        break;
    case 2: UpdateVulnerable(hitVar, 4); break;
    case 6: UpdateVulnerable(hitVar, 7); break;
    case 9: UpdateVulnerable(hitVar, 10); break;
    case 4:
    case 7:
    case 10:
        if (anim->IsDone(0, false)) {
            SetState(state + 1);
            clearHit();
        }
        break;
    case 5:
    case 8:
    case 11:
        UpdateBeam();
        if (anim->IsDone(0, false)) {
            NextStep(state == 11 ? 2 : state + 1);
            clearHit();
        }
        break;
    case kState_Dead:
        // While the death clip plays the actor is flagged (actor flag bit 31).
        if (!anim->IsDone(0, false) && entity->HasTypeBit(2))
            static_cast<entity::ActorEntity*>(entity)->actorFlags |= 0x80000000u;
        break;
    default:
        break;
    }
    ShoveNearbyEntities();
    field_178 = false;
}

namespace {
constexpr uint32_t kScriptVar_Firing = ape::NameHash("drawLaser");  // int var: 1 while a beam attack runs
constexpr uint32_t kClip_WindUp = 0x843F444Fu;         // NOTE: clip/script names unknown
constexpr uint32_t kScript_WindUp = ape::NameHash("CPUBoss_Charge");
constexpr uint32_t kClip_Shoot = ape::NameHash("Shoot");
constexpr uint32_t kClip_Beam2 = ape::NameHash("PanSlow");
constexpr uint32_t kClip_Beam3 = 0xFB497E59u;
constexpr uint32_t kClip_Death = ape::NameHash("Death");
constexpr uint32_t kEntity_Ghost1 = ape::NameHash("Ghost1");
constexpr uint32_t kEntity_Ghost2 = ape::NameHash("Ghost2");
constexpr uint64_t kClass_BossExposed = 1ull << 17;    // NOTE: name from use
constexpr uint32_t kDef_Ghost = ape::NameHash("NanoBot_Ghost");  // NOTE: definition name unknown

// The ghosts of state 3: one per player at the boss's effect bone, unless
// one is already in the level. A ghost has no active physics body; it
// follows a spline (which the level's scripts attach) and is drawn towards
// its player near the end. The second one mirrors the first one's path.
void SpawnGhosts(Entity* boss)
{
    using components::SplineFollowerComponent;
    if (entity::FindNearestEntityOfDef(kDef_Ghost, boss->Position()))
        return;
    entity::EntityDef* def = entity::FindEntityDef(kDef_Ghost);
    if (!def)
        return;

    // NOTE: without the bone the console uses an uninitialised matrix.
    ape::Matrix34 frame = boss->transform;
    const int bone = boss->FindBone(kBone_Effect);
    if (bone >= 0)
        ape::world::Matrix34Mul(frame, *boss->GetBone(bone)->model, boss->transform);

    static const char* const kNames[2] = { "Ghost1", "Ghost2" };
    const int count = g_game->PlayerCharacter(1) ? 2 : 1;
    SplineFollowerComponent* first = nullptr;
    for (int i = 0; i < count; ++i) {
        entity::EntityPlacement fresh(kNames[i], def);
        fresh.transform = frame;
        entity::EntityPlacement* placement = &fresh;
        if (entity::EntityPlacement* named = entity::FindEntityPlacement(kDef_Ghost)) {
            named->sourceObject = nullptr;
            named->transform = fresh.transform;
            named->field_60 = fresh.field_60;
            named->def = def;
            placement = named;
        }
        Entity* ghost = def->Spawn(placement);
        if (auto* physics = static_cast<components::PhysicsComponent*>(ghost->GetComponent00()))
            physics->SetBodyEnabled(false);

        components::AeSplineComponentDesc desc(ape::HashNameNoCase("GhostSpawn"));
        auto* follower = static_cast<SplineFollowerComponent*>(ghost->AddComponent(&desc, true));
        follower->vecE0 = frame.translation;
        follower->attractor = g_game->PlayerCharacter(i);
        follower->flags |= SplineFollowerComponent::kFlag_29;
        if (i == 1) {
            follower->spline = first->spline;
            follower->segment = 0;
            follower->flags |= SplineFollowerComponent::kFlag_MirrorY;
        }
        if (frame.xAxis.z < 0.0f)
            follower->flags |= SplineFollowerComponent::kFlag_MirrorX;
        if (!first)
            first = follower;

        ghost->SetActive(true);
        ghost->object->SetScale({ 2.5f, 2.5f, 2.5f, 0.0f }, false);
        ghost->SetRenderId(gameplay::MinigameB20748::SharedId());
    }
}
} // namespace

// @func 0x00028048 PatternBossAI::EnterState
void PatternBossAI::EnterState()
{
    stateTime = 0.0f;
    stateRandom = ape::RandomUnit(ape::g_gameRandom);
    flags1 &= ~kF1_ForceRethink;
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());
    auto* firingVar = static_cast<ape::ApeAnimScriptIntVar*>(script ? script->FindVar(kScriptVar_Firing) : nullptr);
    auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent());
    auto play = [anim](uint32_t clip) {
        if (anim)
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0);
    };
    auto setFiring = [firingVar](int value) {
        if (firingVar)
            firingVar->SetInt(value);
    };
    // A beam attack: width and burn strength, its clip, firing flagged.
    auto startBeam = [&](float width, float strength, uint32_t clip) {
        field_158 = strength;
        field_154 = width;
        play(clip);
        hitCount = 0;
        setFiring(1);
    };

    switch (state) {
    case kState_Intro: {
        entity->classBits |= kClass_BossExposed;
        HudSetContext(nullptr, "");   // NOTE: the console passes an empty name and no entity
        hud::UpdateMeterA();
        play(kClip_Idle);
        // The attack pattern of the current level, if the patterns list one.
        patternCount = 0;
        pattern = nullptr;
        patternCursor = 0;
        const AIStatePatterns& patterns = PatternBossPatterns();
        const uint32_t level = sly::g_game->pendingLevelHash;
        for (uint32_t i = 0; i < patterns.levels.Count(); ++i) {
            if (patterns.levels[i] == level) {
                patternCount = patterns.count[i];
                pattern = &patterns.states[patterns.first[i]];
            }
        }
        break;
    }
    case 1:
        SetLoopScript(true);
        break;
    case 2:
    case 6:
    case 9:
        SetLoopScript(false);
        entity->classBits &= ~kClass_BossExposed;
        play(kClip_Idle);
        hitCount = 0;
        setFiring(0);
        break;
    case 3:
        SpawnGhosts(entity);
        break;
    case 4:
    case 7:
    case 10:
        SetLoopScript(true);
        entity->classBits |= kClass_BossExposed;
        play(kClip_WindUp);
        hitCount = 0;
        setFiring(0);
        if (ape::ApeAnimScriptInstance* windUp = ape::ApeAnimScriptInstance::Create(kScript_WindUp)) {
            ape::ApeAnimScriptVar* self = windUp->FindVar(kScriptVar_This);
            if (self)
                static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetObject(EntityScriptObject(entity));
            windUp->Update(1.0f / 60.0f);
            windUp->SetRemoveWhenFinished(true);
        }
        break;
    case 5: startBeam(0.5f, 0.2f, kClip_Shoot); break;
    case 8: startBeam(1.0f, 0.4f, kClip_Beam2); break;
    case 11: startBeam(2.0f, 1.0f, kClip_Beam3); break;
    case kState_Dead:
        play(kClip_Death);
        for (uint32_t name : {kEntity_Ghost1, kEntity_Ghost2}) {
            if (Entity* ghost = entity::FindEntity(name))
                ghost->flags2 |= entity::kEnt2_NoUpdate;
        }
        setFiring(0);
        g_patternBossEntity = nullptr;
        break;
    default:
        break;
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

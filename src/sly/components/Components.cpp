// openTIT - Entity components built from component descriptions.
#include "sly/components/Components.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/EntityDef.h"
#include "ape/world/ApeBase.h"
#include "sly/entity/Awards.h"
#include "sly/game/goals/JobManager.h"
#include "ape/core/ApeString.h"

#include "sly/components/ComponentHooks.h"
#include "sly/components/IKSolverDefs.h"
#include "sly/components/TargetingComponent.h"
#include "sly/anim/AnimController.h"
#include "sly/components/InventoryDescs.h"
#include "sly/game/GameMath.h"
#include "sly/components/ComponentTuning.h"

#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/LevelParams.h"
#include "agl/AglRenderTarget.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/game/Wind.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/entity/Character.h"
#include "sly/entity/EntityTuning.h"
#include "sly/entity/SpawnDefs.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/EntityHits.h"
#include "sly/physics/PhysicsQuery.h"
#include "ape/anim/ApeAnimScript.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace components {

std::vector<std::pair<uint32_t, EntityComponent*>>& LiveComponents()
{
    static std::vector<std::pair<uint32_t, EntityComponent*>> s_components = [] {
        std::vector<std::pair<uint32_t, EntityComponent*>> v;
        v.reserve(0x100);
        return v;
    }();
    return s_components;
}

ape::ApeTSortedMap<void*>& AnimMaps()
{
    static ape::ApeTSortedMap<void*> s_maps(0x20);
    return s_maps;
}

} // namespace components

namespace entity {

// @func 0x00250298 EntityComponent::EntityComponent
EntityComponent::EntityComponent(const ComponentDesc* desc)
    : id(desc->name), owner(desc->owner), type(desc->type), enabled(true), field_14(0)
{
    components::LiveComponents().emplace_back(id, this);
}

// @func 0x00264D6C EntityComponent::RenderInstance
void EntityComponent::RenderInstance() {}

// @func 0x00250384 EntityComponent::~EntityComponent
// @func 0x002505A0 EntityComponent::~EntityComponent (base object copy, called by derived destructors)
// @func 0x00250480 EntityComponent::~EntityComponent (deleting)
EntityComponent::~EntityComponent()
{
    // Order-preserving removal of the first entry for this component.
    auto& live = components::LiveComponents();
    for (auto it = live.begin(); it != live.end(); ++it) {
        if (it->second == this) {
            live.erase(it);
            break;
        }
    }
    UnregisterObject(kList_C, this);
}

} // namespace entity

namespace components {

// ===========================================================================
// ControlAI
// ===========================================================================

// NOTE: built inline by the component factory (0x002635E8).
ControlAIComponent::ControlAIComponent(const ControlAIComponentDesc* desc)
    : ControlComponent(desc), behavior(desc->behavior)
{
}

// @func 0x0027CBB8 ControlAIComponent::~ControlAIComponent
// @func 0x0027CCB4 ControlAIComponent::~ControlAIComponent (deleting)
ControlAIComponent::~ControlAIComponent() = default;

// @func 0x0027CDE0 ControlAIComponent::OnOwnerSpawned
void ControlAIComponent::OnOwnerSpawned(entity::Entity* newOwner)
{
    // The owner's message listener is its AI object.
    brain = newOwner->listener;
}

// @func 0x0027CDEC ControlAIComponent::Update
void ControlAIComponent::Update(float dt)
{
    (void)dt;
    if (brain)
        AIBrainFillInput(brain, &input);
}

// ===========================================================================
// ControlExt (type 0x23)
// ===========================================================================

// @func 0x00255AD8 ControlExtComponent::ControlExtComponent
ControlExtComponent::ControlExtComponent(const ComponentDesc* desc) : ControlComponent(desc) {}

// @func 0x00283644 ControlExtComponent::~ControlExtComponent
// @func 0x00283740 ControlExtComponent::~ControlExtComponent (deleting)
ControlExtComponent::~ControlExtComponent() = default;

// @func 0x0028386C ControlExtComponent::OnOwnerSpawned
// Nothing to bind: the controller is fed from outside.
void ControlExtComponent::OnOwnerSpawned(entity::Entity* newOwner) { (void)newOwner; }

// @func 0x00283888 ControlExtComponent::Update
void ControlExtComponent::Update(float dt)
{
    constexpr uint32_t kComp_ControlExt = 0x23;
    constexpr float kPathBlend = 0.1f;          // share of the neighbours' mean path time per update
    constexpr float kNeighbourMinOffset = 0.01f;
    // NOTE: the owner is taken to be a scripted entity (slot 80, IsDead).
    if (!owner || static_cast<entity::ScriptedEntity*>(owner)->IsDead())
        return;
    const ape::Vec3 position = owner->transform.translation;
    const auto scaled = [](const ape::Vec3& v, float s) { return ape::Vec3{v.x * s, v.y * s, v.z * s, 0.0f}; };

    // The player pulls within field_90, harder the closer.
    ape::Vec3 playerPull{};
    float playerWeight = 0.0f;
    if (entity::Entity* player = g_game ? g_game->players[0].character : nullptr) {
        const ape::Vec3& p = player->transform.translation;
        const float dx = p.x - position.x, dy = p.y - position.y, dz = p.z - position.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (distance < field_90) {
            playerWeight = field_94 * ((field_90 - distance) / field_90);
            playerPull = scaled(p, playerWeight);
        }
    }

    // The path time: without neighbours it runs forward (to 1), with only
    // the first one it runs back (to 0); with both it eases towards their mean.
    if (!neighbourB && neighbourA) {
        pathTime = std::max(pathTime - dt, 0.0f);
    } else if (!neighbourA && !neighbourB) {
        pathTime = std::min(pathTime + dt, 1.0f);
    } else if (neighbourA && neighbourB) {
        auto* a = static_cast<ControlExtComponent*>(neighbourA->GetComponent(kComp_ControlExt));
        auto* b = static_cast<ControlExtComponent*>(neighbourB->GetComponent(kComp_ControlExt));
        pathTime = pathTime * (1.0f - kPathBlend) + (a->pathTime + b->pathTime) * 0.5f * kPathBlend;
    }

    ape::Vec3 pathPull{};
    float pathWeight = 0.0f;
    if (path) {
        pathWeight = field_A0;
        ape::Vec3 point{};
        path->EvaluatePosition(pathTime, point, false);
        pathPull = scaled(point, pathWeight);
    }

    // The neighbours' midpoint (its weight does not count in the mean).
    ape::Vec3 neighbourPull{};
    if (neighbourA && neighbourB) {
        const ape::Vec3& a = neighbourA->transform.translation;
        const ape::Vec3& b = neighbourB->transform.translation;
        const ape::Vec3 mid{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f, 0.0f};
        const float dx = mid.x - position.x, dy = mid.y - position.y, dz = mid.z - position.z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) > kNeighbourMinOffset)
            neighbourPull = scaled(mid, field_98);
    }

    const float inv = 1.0f / (playerWeight + pathWeight);
    const ape::Vec3 goal{(playerPull.x + pathPull.x + neighbourPull.x) * inv,
                         (playerPull.y + pathPull.y + neighbourPull.y) * inv,
                         (playerPull.z + pathPull.z + neighbourPull.z) * inv, 0.0f};
    // Damped spring towards the goal, integrated over the frame.
    const float invMass = 1.0f / field_B0;
    const ape::Vec3 accel{((goal.x - position.x) * field_AC - field_A8 * velocity.x) * invMass,
                          ((goal.y - position.y) * field_AC - field_A8 * velocity.y) * invMass,
                          ((goal.z - position.z) * field_AC - field_A8 * velocity.z) * invMass, 0.0f};
    const float halfDtSq = 0.5f * dt * dt;
    const ape::Vec3 newPosition{accel.x * halfDtSq + (dt * velocity.x + position.x),
                                accel.y * halfDtSq + (dt * velocity.y + position.y),
                                accel.z * halfDtSq + (dt * velocity.z + position.z), 0.0f};
    velocity = {accel.x * dt + velocity.x, accel.y * dt + velocity.y, accel.z * dt + velocity.z, 0.0f};
    ape::Matrix34 frame = owner->transform;
    frame.translation = newPosition;
    owner->SetTransform(frame);
}

// ===========================================================================
// AnimMap
// ===========================================================================

// NOTE: built inline by the component factory (0x002635E8).
AnimMapComponent::AnimMapComponent(const AnimMapComponentDesc* desc)
    : EntityComponent(desc),
      map(*AnimMaps().Find(desc->map)),
      animSet(desc->animSet),
      tree(FindAnimTree(desc->tree)),
      blendMap(FindAnimBlendMap(desc->blendMap))
{
}

// @func 0x00287BB8 AnimMapComponent::~AnimMapComponent
// @func 0x00287CB4 AnimMapComponent::~AnimMapComponent (deleting)
AnimMapComponent::~AnimMapComponent() = default;

// @func 0x00288974 AnimMapComponent::FindClip
void* AnimMapComponent::FindClip(uint32_t name) const
{
    const auto* animMap = static_cast<const anim::AnimMap*>(map);
    if (!animMap)
        return nullptr;
    // One clip of a motion: the first, or a random one for random motions.
    auto pickClip = [](const anim::AnimMapMotion* motion, uint32_t count) -> void* {
        uint32_t index = 0;
        if (motion->find == anim::AnimMapMotion::kFind_Random && count > 1)
            index = uint32_t(ape::RandomInt(ape::g_gameRandom, 0, int(count) - 1));
        return motion->clips[index];
    };
    // The first motion of that name with clips in `set`; null when none.
    auto findMotion = [name](const anim::AnimMapSet* set) -> const anim::AnimMapMotion* {
        for (uint32_t i = 0; i < set->motionCount; ++i) {
            if (set->motionNames[i] == name && (set->motions[i]->fileCount >> 4) > 0)
                return set->motions[i];
        }
        return nullptr;
    };
    for (uint32_t i = 0; i < animMap->setCount; ++i) {
        if (animMap->setNames[i] != animSet)
            continue;
        if (const anim::AnimMapMotion* motion = findMotion(animMap->sets[i])) {
            if (void* clip = pickClip(motion, motion->fileCount >> 4))
                return clip;
        }
    }
    // Fall back to the map's first set.
    if (animMap->setCount == 0 || animMap->setNames[0] == animSet)
        return nullptr;
    const anim::AnimMapMotion* motion = findMotion(animMap->sets[0]);
    return motion ? pickClip(motion, motion->fileCount >> 4) : nullptr;
}

// ===========================================================================
// IK
// ===========================================================================

// @func 0x0025E960 IKComponent::IKComponent
IKComponent::IKComponent(const IKComponentDesc* desc) : EntityComponent(desc)
{
    for (int i = 0; i < 8; ++i)
        jointTwo[i] = *JointTwoSolverDefs().Find(desc->jointTwoSolvers[i]);
    for (int i = 0; i < 8; ++i)
        jointThree[i] = *JointThreeSolverDefs().Find(desc->jointThreeSolvers[i]);
    lookAt = *LookAtSolverDefs().Find(desc->lookAtSolver);
    for (int i = 0; i < 2; ++i)
        foot[i] = *FootSolverDefs().Find(desc->footSolvers[i]);
}

// @func 0x00292CD8 IKComponent::~IKComponent
// @func 0x00292DD4 IKComponent::~IKComponent (deleting)
IKComponent::~IKComponent() = default;

// @func 0x002934E0 IKComponent::Update
// Picks what a player character's head looks at: the first target of the
// targeting component (characters among the kind 0 targets, anything among
// kinds 2-4) whose height above the aim point lies within the look-at
// solver's range and which is within Animation.IK.LookAt.AngleMax of the
// aim direction. The animation controller's look-at blends toward it.
void IKComponent::Update(float dt)
{
    (void)dt;
    constexpr float kDegToRad = 0.017453292f;
    auto* controller = owner ? static_cast<anim::AnimController*>(owner->animController) : nullptr;
    if (!controller || !lookAt || !(owner->classBits & 1))
        return;
    if (g_animationIKLookAtDisable.Get() || (owner->classBits & 0x80)) {
        if (controller->lookAt) {
            controller->lookAt->blendTarget = 0.0f;
            controller->lookAt->blend = 0.0f;
        }
        lookAtTarget = nullptr;
        return;
    }

    entity::Entity* chosen = nullptr;
    auto* targeting = static_cast<TargetingComponent*>(entity::EntityComponent01(owner));
    if (targeting) {
        const ape::Matrix34 frame = targeting->AimFrame();
        const float maxAngle = g_animationIKLookAtAngleMax.Get() * kDegToRad;
        for (uint32_t kind = 0; kind < TargetingComponent::kKindCount && !chosen; ++kind) {
            for (entity::Entity* candidate = targeting->NextTarget(kind, nullptr); candidate;
                 candidate = targeting->NextTarget(kind, candidate)) {
                const bool kindOk = kind == 0 ? (candidate->typeBits[0] & 0x8u) != 0 : (kind >= 2 && kind <= 4);
                if (!kindOk)
                    continue;
                const ape::Vec3 point = candidate->GetAimPoint();
                float dx = point.x - frame.translation.x;
                float dy = point.y - frame.translation.y;
                float dz = point.z - frame.translation.z;
                if (!(dy >= lookAt->range94[0] && dy <= lookAt->range94[1]))
                    continue;
                const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (length >= 1e-05f) {
                    dx /= length;
                    dy /= length;
                    dz /= length;
                }
                const float cosine = std::clamp(dx * frame.zAxis.x + dy * frame.zAxis.y + dz * frame.zAxis.z, -1.0f, 1.0f);
                if (std::acos(cosine) <= maxAngle) {
                    chosen = candidate;
                    break;
                }
            }
        }
    }

    AnimLookAtSet(controller, chosen);
}

void IKComponent::AnimLookAtSet(anim::AnimController* controller, entity::Entity* target)
{
    if (target) {
        controller->SetLookAtTarget(target->GetAimPoint());
        // A new target restarts the blend.
        if (lookAtTarget && lookAtTarget != target && controller->lookAt) {
            controller->lookAt->blendTarget = 0.0f;
            controller->lookAt->blend = 0.0f;
        }
        if (controller->lookAt)
            controller->lookAt->blendTarget = 1.0f;
    } else if (controller->lookAt) {
        controller->lookAt->blendTarget = 0.0f;
    }
    lookAtTarget = target;
}

// @func 0x00293264 IKComponent::RefreshSolvers
// Hands every solver of the description to the owner's animation
// controller: the look-at, the two foot chains (grounded through the
// physics component's ground phantom), then the joint chains.
void IKComponent::RefreshSolvers()
{
    auto* controller = static_cast<anim::AnimController*>(owner->animController);
    if (!controller)
        return;
    if (lookAt) {
        controller->AddLookAtSolver(lookAt->headJoint, lookAt->vec50, lookAt->vec60, lookAt->vec70, lookAt->limitAngle,
                                    lookAt->limitAngleLeft, lookAt->limitAngleRight, lookAt->limitAngleUp,
                                    lookAt->limitAngleDown);
    }
    auto* body = static_cast<PhysicsComponent*>(owner->GetComponent00());
    void* ground = body ? body->groundPhantom : nullptr;
    for (FootSolverDef* def : foot) {
        if (!def)
            continue;
        controller->AddFootSolver(def->name, def->hipJoint, def->kneeJoint, def->ankleJoint, def->axis, def->toeOffset,
                                  def->valueA0, def->valueA4, def->minAnkle, def->maxAnkle, def->downDist,
                                  def->upDist, ground);  // minAngle/maxAngle are passed but unused
    }
    for (int i = 0; i < 8; ++i) {
        if (const JointTwoSolverDef* def = jointTwo[i]) {
            controller->AddJointTwoSolver(def->name, def->targetType, def->firstJoint, def->secondJoint, def->endJoint,
                                          def->effectorJoint, def->axis, def->gain, def->minAngle, def->maxAngle,
                                          def->layer);
        }
        if (const JointThreeSolverDef* def = jointThree[i])
            controller->AddJointThreeSolver(def->firstJoint, def->secondJoint, def->thirdJoint, def->endJoint, def->axis);
    }
}

// ===========================================================================

// @func 0x0029394C IKComponent::CanSolve
bool IKComponent::CanSolve() const
{
    const auto* controller = static_cast<const anim::AnimController*>(owner->animController);
    if (!controller)
        return true;
    constexpr uint16_t kBoth = anim::AnimController::kFlag_20 | anim::AnimController::kFlag_40;
    return (controller->flags & kBoth) == kBoth;
}
// RadarBlip
// ===========================================================================

// NOTE: built inline by the component factory (0x002635E8).
RadarBlipComponent::RadarBlipComponent(const RadarBlipComponentDesc* desc)
    : EntityComponent(desc), blipType(desc->blipType)
{
}

// @func 0x0029FC30 RadarBlipComponent::~RadarBlipComponent
// @func 0x0029FD2C RadarBlipComponent::~RadarBlipComponent (deleting)
RadarBlipComponent::~RadarBlipComponent() = default;

// @func 0x0029FE58 RadarBlipComponent::Update
// The radar reads the blip type; nothing to do per frame.
void RadarBlipComponent::Update(float dt) { (void)dt; }

// ===========================================================================
// Vortex
// ===========================================================================

// NOTE: built inline by the component factory (0x002635E8).
VortexComponent::VortexComponent(const VortexComponentDesc* desc)
    : EntityComponent(desc), radius(desc->radius), strength(desc->strength)
{
}

// @func 0x002B0890 VortexComponent::~VortexComponent
// @func 0x002B098C VortexComponent::~VortexComponent (deleting)
VortexComponent::~VortexComponent() = default;

namespace {
constexpr uint32_t kTargetState_InVortex = 200;          // TargetableA state while held in the eye
constexpr uint32_t kVortexHitReaction = ape::NameHash("Fire");
constexpr uint32_t kVortexOwnerState_Caught = ape::NameHash("OnSpitOut");
constexpr float kVortexEyeKnockback = 5.0f;
constexpr float kVortexHeight = 4.0f;                    // the box reaches this far above the owner
constexpr float kVortexMinDistance = 0.01f;
constexpr float kVortexEyeRadius = 1.0f;
constexpr float kVortexSwirl = 0.2f;
constexpr int kVortexMaxEntities = 64;

// Entity type bits the vortex looks at.
constexpr uint32_t kType_Scripted = 1u << 1;
constexpr uint32_t kType_Immune = 1u << 6;
constexpr uint32_t kType_TargetableA = 1u << 8;
constexpr uint32_t kType_Team9 = 1u << 9;
constexpr uint32_t kType_NoDamage = 1u << 10;
constexpr uint32_t kType_Physical = 1u << 13;

bool VortexIgnores(const entity::Entity* owner, const entity::Entity* e)
{
    const uint32_t bits = e->typeBits[0];
    if (bits & kType_Immune)
        return true;
    // Team 9 does not pull team 9, nor projectiles that pass through team 9.
    if ((bits & kType_Team9) && owner && (owner->typeBits[0] & kType_Team9))
        return true;
    if ((bits & kType_Physical) && static_cast<const entity::PhysicalEntity*>(e)->ignoredTypeBit == 9)
        return true;
    return !(bits & kType_Scripted);
}
} // namespace

// @func 0x002B0B10 VortexComponent::Update
// Scripted entities inside the vortex (a box `radius` around the owner,
// reaching 4 units up) are pulled in: the closer they are (t = 1 - distance
// / radius) the harder, t^2 * strength towards the owner plus a swirl of
// 0.2 * strength * t * (1 - t) about it in the outer half (t^2 * strength^2
// inward in the inner half). A TargetableA already caught (state 200)
// only swirls. In the eye (within one unit) a TargetableA is caught (state
// 200, stopped, a knockback from the owner, whose script enters
// 0x1B0EEB27); other entities not of type bit 10 are destroyed.
void VortexComponent::Update(float dt)
{
    (void)dt;
    if (radius <= 0.0f)
        return;
    const ape::Vec3 center = owner->transform.translation;
    const ape::Vec3 boxMin = {center.x - radius, center.y, center.z - radius, 0.0f};
    const ape::Vec3 boxMax = {center.x + radius, center.y + kVortexHeight, center.z + radius, 0.0f};
    entity::Entity* found[kVortexMaxEntities];
    const int count = physics::QueryAabbEntities(boxMin, boxMax, found, kVortexMaxEntities, false);

    for (int i = 0; i < count; ++i) {
        entity::Entity* e = found[i];
        if (!e || VortexIgnores(owner, e))
            continue;
        auto* scripted = static_cast<entity::ScriptedEntity*>(e);
        const float dx = center.x - e->transform.translation.x;
        const float dz = center.z - e->transform.translation.z;
        const float distance = std::sqrt(dx * dx + dz * dz);
        const bool targetable = (e->typeBits[0] & kType_TargetableA) != 0;

        if (distance < radius && distance > kVortexMinDistance) {
            const float t = (radius - distance) / radius;
            const ape::Vec3 inward = {dx / distance, 0.0f, dz / distance, 0.0f};
            const ape::Vec3 around = {-inward.z, 0.0f, inward.x, 0.0f};
            ape::Vec3 pull;
            if (t < 0.5f) {
                const float in = t * t * strength;
                const float swirl = kVortexSwirl * strength * t * (1.0f - t);
                pull = {inward.x * in + around.x * swirl, 0.0f, inward.z * in + around.z * swirl, 0.0f};
            } else {
                const float in = t * t * strength * strength;
                pull = {inward.x * in, 0.0f, inward.z * in, 0.0f};
            }
            void* body = e->GetRigidBody();   // slot 36 hands out the rigid body
            if (targetable && static_cast<entity::TargetableA*>(e)->GetTargetState() == int(kTargetState_InVortex)) {
                const float swirl = kVortexSwirl * t * t * strength * strength;
                pull = {around.x * swirl, 0.0f, around.z * swirl, 0.0f};
            }
            if (body)
                entity::RigidBodyApplyImpulse(body, pull);
        }

        if (distance >= kVortexEyeRadius || scripted->IsDead())
            continue;
        if (targetable) {
            auto* target = static_cast<entity::TargetableA*>(e);
            if (target->GetTargetState() == int(kTargetState_InVortex))
                continue;
            target->SetTargetState(kTargetState_InVortex);
            if (void* body = e->GetRigidBody())
                entity::RigidBodySetLinearVelocity(body, {0.0f, 0.0f, 0.0f, 0.0f});
            if (!owner->GetAnimScript())
                continue;
            entity::EntityHitRecord hit;
            hit.SetKnockback(owner, kVortexHitReaction, 0, false, {0.0f, 0.0f, 0.0f, 0.0f}, kVortexEyeKnockback, 0.0f);
            scripted->OnHitCategory3(hit);
            if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript()))
                script->SetStateAndUpdate(kVortexOwnerState_Caught);
        } else if (!(e->typeBits[0] & kType_NoDamage)) {
            scripted->Damage(scripted->maxHealth, nullptr, 0);
        }
    }
}

// ===========================================================================
// Scoring
// ===========================================================================

// NOTE: built inline by the component factory (0x002635E8).
ScoringComponent::ScoringComponent(const ScoringComponentDesc* desc)
    : EntityComponent(desc),
      score(desc->score),
      endPos(desc->endPos),
      startVel(desc->startVel),
      damp(desc->damp),
      speed(desc->speed),
      triggered(false)
{
}

// @func 0x002B1F5C ScoringComponent::~ScoringComponent
// @func 0x002B2058 ScoringComponent::~ScoringComponent (deleting)
ScoringComponent::~ScoringComponent() = default;

// @func 0x002B2184 ScoringComponent::Update
// Scoring is event driven; nothing to do per frame.
void ScoringComponent::Update(float dt) { (void)dt; }

namespace {
constexpr uint32_t kScorePopupTemplate = ape::NameHash("PointPickup");  // HUD element copied for each popup
constexpr uint32_t kLevelFlag_ScorePopups = 1u << 20;   // level attribute 0x258F3428. NOTE: name unknown
uint32_t g_scorePopupSerial = 0;                         // 0x00F64C1C
} // namespace

// @func 0x002B21D8 ScoringComponent::ShowScore
void ScoringComponent::ShowScore(int points, uint32_t multiplier)
{
    SlyGame* game = g_game;
    if (!game || !game->levelParams || !(game->levelParams->flags & kLevelFlag_ScorePopups) || !owner)
        return;

    ++g_scorePopupSerial;
    const uint32_t name = ape::HashNameNoCase(ape::TempFormat("Scoring%u", g_scorePopupSerial));
    hud::HudObject* popup = hud::CloneElementByName(kScorePopupTemplate, name);

    // Random kick (only x/y of a random unit direction are used).
    float kickX = 0.0f, kickY = 0.0f;
    if (startVel > 0.0f) {
        const float x = ape::RandomRange(-startVel, startVel, ape::g_gameRandom);
        const float y = ape::RandomRange(-startVel, startVel, ape::g_gameRandom);
        const float z = ape::RandomRange(-startVel, startVel, ape::g_gameRandom);
        const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
        kickX = x * inv;
        kickY = y * inv;
    }
    if (!popup)
        return;

    // The owner as seen by the game camera, placed in front of the HUD
    // camera at the same camera-relative spot, 30% of the way out.
    ape::Vec3 inCamera;
    ape::Matrix34TransformPoint(inCamera, owner->Position(), game->mainView->view);
    const ape::Matrix34& hudCamera = game->hud3dView->camera;
    ape::Vec3 inHud;
    ape::Matrix34TransformPoint(inHud, inCamera, hudCamera);
    const ape::Vec3& eye = hudCamera.translation;
    ape::Vec3 start = { eye.x + (inHud.x - eye.x) * 0.3f, eye.y + (inHud.y - eye.y) * 0.3f,
                        eye.z + (inHud.z - eye.z) * 0.3f, 0.0f };
    ape::Matrix34 placement{};
    placement.xAxis.x = placement.yAxis.y = placement.zAxis.z = 1.0f;
    placement.translation = start;
    popup->object->SetLocal(placement);
    popup->object->MarkDirty();
    popup->stateFlags |= hud::HudObject::kState_Bit21;

    // Sideways kick across the path to the end position.
    const float dx = endPos.x - start.x;
    const float dy = endPos.y - start.y;
    const float distance = std::sqrt(dx * dx + dy * dy);
    if (distance > 0.1f) {
        kickY += dx / distance * startVel;
        kickX -= dy / distance * startVel;
    }
    popup->springTarget = endPos;
    popup->springVelocity = { kickX, kickY, 0.0f, 0.0f };
    popup->springStiffness = speed;
    popup->springDamping = damp;
    popup->stateFlags |= hud::HudObject::kState_Bit20 | hud::HudObject::kState_Bit21;

    static const uint8_t kNoTint[4] = { 0, 0, 0, 0 };   // 0x01164CA4
    const char* text = multiplier > 1 ? ape::TempFormat("%d", points * int(multiplier)) : ape::TempFormat("%d", points);
    popup->ShowText(-1.0f, text, true, true, nullptr, kNoTint);
}

// ===========================================================================
// Mover
// ===========================================================================

namespace {
constexpr uint32_t kMoverPoint_Entity = ape::NameHash("Entity");  // "Entity": a named entity
constexpr uint32_t kMoverPoint_Nearest = 0x70E8DC96u;   // nearest entity of a definition. NOTE: name unknown
constexpr uint32_t kMoverPoint_Owner = 0xA9CDB8F9u;     // relative to the owner. NOTE: name unknown
constexpr uint32_t kMoverPath_Default = 0xE2E902C9u;    // NOTE: name unknown
constexpr uint32_t kMoverPath_Forward = ape::NameHash("Forward");
} // namespace

// @func 0x00258008 MoverComponent::MoverComponent
MoverComponent::MoverComponent(const MoverComponentDesc* desc)
    : EntityComponent(desc),
      pathType(desc->pathType),
      motionType(desc->motionType),
      speed(desc->speed),
      pauseDelayMin(desc->pauseDelayMin),
      pauseDelayMax(desc->pauseDelayMax),
      flag30(desc->flag28),
      flag31(desc->flag29)
{
    // Point positions are fixed now: the anchor's position plus the offset.
    for (int i = 0; i < desc->pointCount; ++i) {
        const MoverPoint& point = desc->points[i];
        const ape::Vec3* anchor = nullptr;
        if (point.tag == kMoverPoint_Entity) {
            if (entity::Entity* found = entity::FindEntity(point.name))
                anchor = &found->Position();
        } else if (point.tag == kMoverPoint_Nearest) {
            if (entity::Entity* found = entity::FindNearestEntityOfDef(point.name, owner->Position()))
                anchor = &found->Position();
        } else if (point.tag == kMoverPoint_Owner) {
            anchor = &owner->Position();
        }
        if (anchor && pointCount < kMaxPoints) {
            points[pointCount++] = {anchor->x + point.offset.x, anchor->y + point.offset.y,
                                    anchor->z + point.offset.z, 0.0f};
        }
    }
    // Both path kinds start at the first point; the default kind does so
    // even without points.
    current = -1;
    if (pathType == kMoverPath_Default || (pathType == kMoverPath_Forward && pointCount > 0))
        current = 0;
    pauseTimer = ape::RandomRange(pauseDelayMin, pauseDelayMax, ape::g_gameRandom);
}

// @func 0x00257F10 MoverComponent::Advance
void MoverComponent::Advance()
{
    if (pathType == kMoverPath_Default) {
        // A path without points stays at slot 0 (the console's division by
        // zero does not trap).
        current = pointCount > 0 ? (current + 1) % pointCount : 0;
    } else if (pathType == kMoverPath_Forward && current + 1 < pointCount) {
        ++current;
    }
    pauseTimer = ape::RandomRange(pauseDelayMin, pauseDelayMax, ape::g_gameRandom);
}

// @func 0x002BA230 MoverComponent::Update
void MoverComponent::Update(float dt)
{
    if (current == -1)
        return;
    if (pauseTimer > 0.0f) {
        pauseTimer -= dt;
        return;
    }
    const ape::Vec3& goal = points[current];
    const ape::Vec3& at = owner->Position();
    const ape::Vec3 delta = {goal.x - at.x, goal.y - at.y, goal.z - at.z, 0.0f};
    const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    const float step = speed * dt;
    ape::Matrix34 frame = owner->transform;
    if (distance > 0.0f && distance > step) {
        const float scale = step / distance;
        frame.translation = {at.x + delta.x * scale, at.y + delta.y * scale, at.z + delta.z * scale, 0.0f};
        owner->SetTransform(frame);
        return;
    }
    frame.translation = {goal.x, goal.y, goal.z, 0.0f};
    owner->SetTransform(frame);
    if (flag30)
        Advance();
}

// @func 0x002B9FF8 MoverComponent::~MoverComponent
// @func 0x002BA0F4 MoverComponent::~MoverComponent (deleting)
MoverComponent::~MoverComponent() = default;

// ===========================================================================
// Inventory
// ===========================================================================

// @func 0x0026621C SpawnInventoryItemEntity
void SpawnInventoryItemEntity(InventoryEntry& entry, entity::Entity* owner, uint32_t defName)
{
    if (!owner || defName == 0)
        return;
    ape::Matrix34 identity{};
    identity.xAxis.x = identity.yAxis.y = identity.zAxis.z = 1.0f;
    entity::EntityPlacement placement(nullptr, nullptr, nullptr, identity, ape::world::kWorldUnitScale, true,
                                      false, 0);
    entry.entity = entity::SpawnEntity(defName, placement);
    if (!entry.entity)
        return;
    entity::EntityChildLink link;
    link.offset = entry.item->attachedOffset;
    link.rotation = entry.item->attachedRot;
    link.partName = entry.item->hash20;
    link.flags = 0;
    link.child = entry.entity;
    link.parentBone = -1;
    link.childBone = -1;
    owner->AttachChild(link);
    entry.entity->SetVisible(true, true, true, true);
}

// @func 0x0025E7E4 InventoryComponent::InventoryComponent
InventoryComponent::InventoryComponent(const InventoryComponentDesc* inventoryDesc)
    : EntityComponent(inventoryDesc), desc(inventoryDesc), entries(4)
{
    // The owner's world object gets its world transform now, before items
    // are attached to it.
    if (owner->object)
        owner->object->UpdateWorld(false, false);
}

// @func 0x0026694C InventoryComponent::~InventoryComponent
// @func 0x00266BF4 InventoryComponent::~InventoryComponent (deleting)
InventoryComponent::~InventoryComponent()
{
    // Live item entities go with the inventory.
    for (InventoryEntry* entry : entries) {
        for (InventoryHeldItem& item : entry->held) {
            if (item.entity && item.entity->IsAlive())
                item.entity->Release(true);
        }
        entry->held.Clear();
        if (entry->entity && entry->entity->IsAlive())
            entry->entity->Release(true);
        delete entry;
    }
    entries.Clear();
}

// @func 0x00267058 InventoryComponent::Update
void InventoryComponent::Update(float)
{
    if (flag34_31)
        return;
    flag34_31 = true;
    entity::Entity* holder = owner;
    static const ape::Vec3 kUnitScale = {1.0f, 1.0f, 1.0f, 0.0f};   // 0x01164B30

    for (uint16_t i = 0; i < desc->items.Count(); ++i) {
        const InventoryItemDesc* item = desc->items[i];
        auto* entry = new InventoryEntry();
        entry->attachBone = 0;
        entry->noCurrent = false;
        entries.Add(entry);
        entry->item = item;
        if (item->hash20 != 0) {
            entry->attachBone = holder->FindBone(item->hash20);
            if (entry->attachBone == -1)
                entry->attachObject = entity::EntityFindObject(holder, item->hash20);
        }

        bool lootDropped = false;
        const InventoryGroupDesc* group = item->group;
        for (uint16_t slotIndex = 0; slotIndex < group->slots.Count(); ++slotIndex) {
            const InventorySlotDesc* slot = group->slots[slotIndex];
            int lootEntry = -1;
            if (slot->IsLootTable()) {
                lootEntry = static_cast<const InventoryLootSlotDesc*>(slot)->PickEntry();
                if (lootEntry == -1)
                    continue;
                lootDropped = true;
            }

            entity::Entity* spawned = nullptr;
            float scale = 1.0f;
            if (const uint32_t defName = slot->GetPocketDefName(lootEntry)) {
                ape::Matrix34 identity{};
                identity.xAxis.x = identity.yAxis.y = identity.zAxis.z = 1.0f;
                entity::EntityPlacement placement(nullptr, nullptr, nullptr, identity, kUnitScale, true, false, 0);
                if (const char* pocketName = slot->GetInPocketNameOverride()) {
                    ape::StrNCopy(placement.name, pocketName, sizeof(placement.name));
                    placement.name[sizeof(placement.name) - 1] = '\0';
                }
                spawned = entity::SpawnEntity(defName, placement);
                if (spawned) {
                    entity::EntityChildLink link;
                    link.offset = slot->GetOffset(lootEntry);
                    link.rotation = slot->GetRotation(lootEntry);
                    link.partName = item->hash20;
                    link.flags = entity::kChild_KeepScale;
                    link.child = spawned;
                    link.parentBone = -1;
                    link.childBone = -1;
                    holder->AttachChild(link);
                    // Only the first held entity is on show.
                    spawned->SetVisible(slotIndex == 0, true, true, true);
                    if (slotIndex != 0) {
                        scale = g_inventoryStartScale.Get();
                        const ape::Vec3& base = holder->object ? holder->object->GetScale() : kUnitScale;
                        spawned->SetScale({base.x * scale, base.y * scale, base.z * scale, 0.0f}, false);
                    }
                }
            }
            entry->held.Add(InventoryHeldItem{spawned, scale});
            entry->slots.Add(InventoryHeldSlot{slot, static_cast<uint32_t>(lootEntry)});
        }

        uint32_t itemDef = item->hash28;
        if ((lootDropped || item->flag38) && item->hash2C != 0)
            itemDef = item->hash2C;
        if (itemDef != 0)
            SpawnInventoryItemEntity(*entry, holder, itemDef);
    }

    entity::EntityComponent* interaction = entity::EntityInteraction(holder);
    if (interaction && desc->enableInteract)
        static_cast<entity::InteractionComponent*>(interaction)->SetState(selectedEntry < entries.Count() ? 0 : 4);
}

void InventoryComponent::ForgetItem(const entity::Entity* item)
{
    for (InventoryEntry* entry : entries) {
        for (InventoryHeldItem& held : entry->held)
            if (held.entity == item)
                held.entity = nullptr;
        if (entry->entity == item)
            entry->entity = nullptr;
    }
}

// @func 0x00267CCC InventoryComponent::SetVisible
void InventoryComponent::SetVisible(bool visible, bool immediate)
{
    for (InventoryEntry* entry : entries) {
        const int current = entry->CurrentIndex();
        for (uint16_t i = 0; i < entry->held.Count(); ++i) {
            if (entity::Entity* held = entry->held[i].entity)
                held->SetVisible(current == i, immediate, true, true);
        }
        if (entry->entity == nullptr)
            continue;
        // The slot on show (or the last one) can hide the item itself.
        const int shown = entry->noCurrent ? entry->held.Count() - 1 : current;
        bool show = false;
        if (visible) {
            if (shown < 0) {
                show = true;
            } else {
                const InventorySlotDesc* slot = entry->slots[shown].slot;
                show = slot != nullptr && !slot->flag3C;
            }
        }
        entry->entity->SetVisible(show, immediate, true, true);
    }
}

// @func 0x00267968 InventoryComponent::PostUpdate
void InventoryComponent::PostUpdate(float dt)
{
    static const ape::Vec3 kUnitScale = {1.0f, 1.0f, 1.0f, 0.0f};   // 0x01164B30
    const uint8_t ownerByte = entity::EntityGeomByteA8(owner);
    // NOTE: the console scales the byte by 255 again before passing it on.
    const uint8_t alpha = static_cast<uint8_t>(static_cast<int>(float(ownerByte) * 255.0f));
    const float endScale = g_inventoryEndScale.Get();
    const float rate = g_inventoryScaleInterpRate.Get();

    for (uint16_t i = 0; i < entries.Count(); ++i) {
        InventoryEntry* entry = entries[i];
        if (entry->entity && entity::EntityGeomByteA8(entry->entity) != ownerByte)
            entry->entity->SetAlpha(alpha, true, true, false);
        if (entry->noCurrent)
            continue;
        const uint32_t slotIndex = (i == selectedEntry) ? entry->current : 0;
        InventoryHeldItem& held = entry->held[entry->current];
        if (held.entity == nullptr)
            continue;
        if (entity::EntityGeomByteA8(held.entity) != ownerByte)
            held.entity->SetAlpha(alpha, true, true, false);
        if (held.scale != endScale) {
            entity::Entity* holder = held.entity->attachParent;
            held.scale = ApproachExp(held.scale, endScale, rate, dt);
            if (held.scale > endScale) {
                // Full size: from now on the entity follows the holder's scale.
                held.scale = endScale;
                holder->FindChildLink(held.entity)->flags &= ~entity::kChild_KeepScale;
            }
            const ape::Vec3& base =
                held.entity->attachParent->object ? held.entity->attachParent->object->GetScale() : kUnitScale;
            const ape::Vec3 scale = {base.x * held.scale, base.y * held.scale, base.z * held.scale, 0.0f};
            held.entity->SetScale(scale, false);
        }
        const InventorySlotDesc* slot = entry->slots[slotIndex].slot;
        if (slot != nullptr && slot->flag3C && entry->entity != nullptr)
            entry->entity->SetVisible(false, true, true, true);
    }
}

namespace {
// Item definitions that count as pickpocket kinds (0x00AD4CC8), bit order
// of the profile word PlayerProgress::field_134. NOTE: names unknown.
constexpr uint32_t kPickpocketDefs[18] = {
    ape::NameHash("SwissCheese"), 0x4F78B455u, 0x1D0B2B76u, ape::NameHash("KabukiMask"), ape::NameHash("MahjongTile"), ape::NameHash("IvoryChopsticks"),
    ape::NameHash("GoldNugget"), ape::NameHash("DeputyBadge"), ape::NameHash("SilverBuckle"), ape::NameHash("FlintSpearhead"), 0xEF30924Fu, ape::NameHash("PenguinMask"),
    ape::NameHash("PocketWatch"), ape::NameHash("PlatinumGear"), ape::NameHash("ReptileEye"), ape::NameHash("PearlEarring"), ape::NameHash("ScorpionTail"), ape::NameHash("RubyRing"),
};
constexpr uint32_t kAward_PickpocketDefs1 = ape::NameHash("PickpocketA");
constexpr uint32_t kAward_PickpocketDefs2 = ape::NameHash("PickpocketB");
} // namespace

// @func 0x00268158 InventoryComponent::RecordPickpocketedDef
void InventoryComponent::RecordPickpocketedDef(uint32_t defName)
{
    (void)ape::TempHexString(defName);   // compiled-out trace
    game::PlayerProgress& progress = game::CurrentProgress();
    const uint32_t before = progress.field_134;
    for (int i = 0; i < 18; ++i) {
        if (kPickpocketDefs[i] == defName) {
            progress.field_134 |= 1u << i;
            break;
        }
    }
    if (progress.field_134 == before)
        return;
    int kinds = 0;
    for (uint32_t bits = progress.field_134; bits != 0; bits &= bits - 1)
        ++kinds;
    if (kinds == g_inventoryPickpocketAward2NumDefs.Get())
        AwardTrophyByName(kAward_PickpocketDefs2);
    else if (kinds == g_inventoryPickpocketAward1NumDefs.Get())
        AwardTrophyByName(kAward_PickpocketDefs1);
}

// @func 0x00268300 InventoryComponent::UseItem
bool InventoryComponent::UseItem(entity::Entity* user, bool refuseLootTables)
{
    constexpr uint32_t kType_Character = 0x08;
    constexpr uint32_t kType_Pickup = 0x40;
    constexpr int kAbility_HolderBonus = 0x35;   // NOTE: ability name unknown
    constexpr uint32_t kThrowVolume = 0x693B0159u;
    static const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B40

    InventoryEntry* entry = entries[selectedEntry];
    if (entry->noCurrent)
        return false;
    entity::Entity* holder = owner;
    const InventoryHeldSlot& slotRecord = entry->slots[entry->current];
    const InventorySlotDesc* slot = slotRecord.slot;
    if (slot && refuseLootTables && slot->IsLootTable())
        return false;
    entity::Entity* shown = entry->held[entry->current].entity;
    if (shown)
        shown->SetVisible(false, true, true, true);

    bool result = false;
    if (slot) {
        // Spawn frame: the shown entity (else the holder) with unit axes.
        entity::SpawnFrame frame((shown ? shown : holder)->transform);
        ape::Matrix34NormalizeAxes(frame.transform);

        uint32_t defName = slot->GetEntityDefName(int(slotRecord.field_04));
        int32_t minCount = slot->countMin;
        int32_t maxCount = slot->countMax;
        // Raises a count by `percent` of itself, at least by one.
        auto boost = [](int32_t count, float percent) {
            return count + int32_t(std::max(1.0f, float(uint32_t(count)) * percent));
        };
        if (uint32_t(maxCount) > 1 && !slot->IsLootTable()) {
            if (PlayerHasSlyWrench(user)) {
                if (entity::EntityDef* bolts = CacheWindResourceA()) {
                    defName = bolts->nameHash;
                    minCount = boost(minCount, GlobalWindStrength());
                    maxCount = boost(maxCount, GlobalWindStrength());
                }
            } else {
                if (holder && (holder->typeBits[0] & kType_Character) &&
                    static_cast<entity::Character*>(holder)->abilities.IsUsable(kAbility_HolderBonus)) {
                    minCount = maxCount + 1;
                    maxCount *= 2;
                }
                if (user && (user->classBits & 1) &&
                    game::PlayerProfileRef{g_game->players[int8_t(user->flags >> 24)].index}.HasAbility(1)) {
                    const float percent = g_inventoryCoinIncreasePickpocketPercent.Get();
                    minCount = boost(minCount, percent);
                    maxCount = boost(maxCount, percent);
                }
            }
        }

        if (defName != 0) {
            entity::SpawnRequest request;
            request.group.defName = defName;
            request.group.minCount = minCount;
            request.group.maxCount = maxCount;
            const bool loot = slot->IsLootTable();
            if (loot)
                RecordPickpocketedDef(defName);
            entity::SpawnedEntities spawned(4);
            if (user) {
                // Thrown towards the user, flattened.
                ape::Vec3 dir = {user->Position().x - holder->Position().x, 0.0f,
                                 user->Position().z - holder->Position().z, 0.0f};
                const bool zero = std::fabs(dir.x - kZero.x) < 1e-5f && std::fabs(dir.y - kZero.y) < 1e-5f &&
                                  std::fabs(dir.z - kZero.z) < 1e-5f;
                if (!zero) {
                    const float inv = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
                    dir = {dir.x * inv, dir.y * inv, dir.z * inv, 0.0f};
                }
                entity::SpawnRequestThrown(frame, request, kThrowVolume, dir, holder, &spawned);
            } else {
                entity::SpawnRequestAt(frame, request, entity::EntityModuleTag(), &spawned);
            }
            result = loot && spawned.Count() != 0;
            for (entity::Entity* pickup : spawned) {
                if (pickup && (pickup->typeBits[0] & kType_Pickup)) {
                    if (PickupDelayCollection(pickup, g_inventoryPickpocketNoCollectTime.Get()))
                        result = true;
                }
            }
        }
    }

    // Next held entity, or the entry is used up.
    if (++entry->current < entry->slots.Count()) {
        if (entity::Entity* next = entry->held[entry->current].entity)
            next->SetVisible(true, true, true, true);
        return result;
    }
    entry->noCurrent = true;
    ++selectedEntry;
    if (entity::Entity* itemEntity = entry->entity) {
        const InventoryItemDesc* item = entry->item;
        const uint32_t itemDefName = itemEntity->def ? itemEntity->def->nameHash : 0;
        const bool keep = item->group && item->group->flag28;
        if (item->hash2C != 0 && itemDefName == item->hash2C && !keep) {
            // The item entity changes into its used-up form.
            if (itemEntity->IsAlive())
                itemEntity->Release(true);
            if (item->hash28 != 0)
                SpawnInventoryItemEntity(*entry, holder, item->hash28);
        }
    }
    if (selectedEntry >= entries.Count()) {
        if (EntityComponent* interaction = entity::EntityInteraction(holder))
            static_cast<entity::InteractionComponent*>(interaction)->SetState(4);
    }
    return result;
}

// @func 0x00268CC8 InventoryComponent::DropRemaining
void InventoryComponent::DropRemaining(bool fromDeathState)
{
    entity::Entity* holder = owner;
    bool haveRange = false;
    uint32_t locator = 0;
    int32_t minCount = 0;
    int32_t maxCount = 0;
    if (selectedEntry < entries.Count()) {
        constexpr uint32_t kType_Character = 0x08;
        for (uint32_t i = 0; i < entries.Count(); ++i) {
            InventoryEntry* entry = entries[i];
            const InventoryGroupDesc* group = entry->item->group;
            locator = group->hash14;
            if (entry->noCurrent)
                continue;
            for (uint32_t j = (i == selectedEntry) ? entry->current : 0; j < entry->held.Count(); ++j) {
                if (entity::Entity* held = entry->held[j].entity)
                    held->SetVisible(false, true, true, true);
                if (haveRange || !holder || !(holder->typeBits[0] & kType_Character))
                    continue;
                if (entry->slots[j].slot->IsLootTable())
                    continue;
                minCount = fromDeathState ? group->rangeBMin : group->rangeAMin;
                maxCount = fromDeathState ? group->rangeBMax : group->rangeAMax;
                haveRange = true;
            }
            entry->noCurrent = true;
        }
    }

    ThrowCollectibleParams params;
    InitThrowCollectibleParams(params);
    params.offset = {0.0f, 0.0f, 0.0f, 0.0f};
    params.spawner = reinterpret_cast<WorldObject*>(holder);
    params.locator = locator;
    params.flag2F = fromDeathState;
    if (haveRange) {
        params.minCount = minCount;
        params.maxCount = maxCount;
        const bool bonus = game::PlayerProfileRef{g_game->players[0].index}.HasAbility(1) || takedownBonus;
        params.scale = bonus ? g_inventoryCoinIncreaseDeathPercent.Get() : 1.0f;
    }
    ThrowCollectibles(params);
    selectedEntry = entries.Count();
    if (EntityComponent* interaction = entity::EntityInteraction(holder))
        static_cast<entity::InteractionComponent*>(interaction)->SetState(4);
}

// @func 0x00268FD8 InventoryComponent::EntryAttachFrame
ape::Matrix34 InventoryComponent::EntryAttachFrame(uint32_t index) const
{
    const InventoryEntry* entry = entries[index];
    ape::Matrix34 frame;
    if (entry->attachBone != -1)
        frame = owner->BoneTransform(entry->attachBone, true, true);
    else if (entry->attachObject)
        frame = entry->attachObject->GetWorld();
    else
        frame = owner->transform;
    if (owner->object->HasScale())
        ape::Matrix34NormalizeAxes(frame);
    return frame;
}

// @func 0x002691A4 InventoryComponent::FirstEntryAttachFrame
ape::Matrix34 InventoryComponent::FirstEntryAttachFrame() const
{
    if (entries.Count() == 0)
        return {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    return EntryAttachFrame(0);
}

// @func 0x0026924C InventoryComponent::SetItemsOption
void InventoryComponent::SetItemsOption(bool value)
{
    constexpr uint32_t kCompProcAnim = 0x0F;
    for (InventoryEntry* entry : entries) {
        if (entry->entity == nullptr)
            continue;
        for (EntityComponent* c = entry->entity->GetComponent(kCompProcAnim); c;
             c = entry->entity->GetComponent(kCompProcAnim, c))
            c->SetOption(value);
    }
}

// @func 0x00268120 InventoryComponent::SelectedItemHash30
uint32_t InventoryComponent::SelectedItemHash30() const
{
    if (selectedEntry >= entries.Count())
        return 0;
    return entries[selectedEntry]->item->hash30;
}

// @func 0x00267E90 InventoryComponent::SetAlpha
void InventoryComponent::SetAlpha(uint8_t alpha, bool children)
{
    for (InventoryEntry* entry : entries) {
        if (entry->entity)
            entry->entity->SetAlpha(alpha, children, true, false);
        for (InventoryHeldItem& item : entry->held) {
            if (item.entity)
                item.entity->SetAlpha(alpha, children, true, false);
        }
    }
}

// @func 0x00267FE0 InventoryComponent::OnTimeScale
void InventoryComponent::OnTimeScale(uint32_t value, bool children)
{
    for (InventoryEntry* entry : entries) {
        if (entry->entity)
            entry->entity->SetTimeScale(value, children);
        for (InventoryHeldItem& item : entry->held) {
            if (item.entity)
                item.entity->SetTimeScale(value, children);
        }
    }
}

} // namespace components
} // namespace sly

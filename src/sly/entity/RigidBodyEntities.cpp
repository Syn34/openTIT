// openTIT - Rigid body entities: the shared hit reactions and the slot
// overrides of AlterEgoEntity, SystemCrackerShip/B and CompoundEntity
// (0x0016EF50-0x00193300). Each class has its own copy of these overrides on
// the console; they differ only in the definition block they read, the
// state their Release enters and a few details noted per function.
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ReceptacleComponent.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/components/ComponentTuning.h"
#include "sly/game/GameMessages.h"
#include "sly/game/Upgrades.h"
#include "sly/objects/ChainTuning.h"
#include "sly/game/FxManager.h"
#include "sly/game/GameEvent.h"

#include "ape/container/ApeAVLMulti.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/SplineFollower.h"
#include "sly/game/GameMath.h"
#include "sly/game/Tween.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/components/ComponentHooks.h"
#include "ape/math/ApeBounds.h"
#include "sly/game/ObjectHelpers.h"

#include "sly/entity/AlterEgoBentley.h"

#include "sly/entity/EntityHits.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/EntityHooks.h"
#include "ape/world/ApeInstances.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/levels/ai/AIController.h"
#include "sly/levels/ai/AIBehaviours.h"
#include "ape/sys/ApeFrameClock.h"
#include "sly/levels/nav/NavGraph.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/gameplay/Minigame.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/levels/ai/AIHooks.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/components/WeaponComponent.h"
#include "sly/game/hud/HudMeter.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/game/goals/JobManager.h"
#include "sly/tuning/RemoteItemTuning.h"
#include "sly/entity/Character.h"
#include "sly/game/AppRuntime.h"
#include "sly/gameplay/MinigameClasses.h"
#include "agl/AglColors.h"
#include "sly/objects/EntityPlacements.h"
#include "agl/AglRenderTarget.h"

#include <algorithm>
#include <cstring>
#include <cmath>
#include <iterator>

namespace sly {
namespace entity {

namespace {

// Damage types per hit category (shared with the other entity classes).
// NOTE: names unknown.
constexpr uint32_t kType_PhysicsImpact = ape::NameHash("Impact");
constexpr uint32_t kType_Melee = ape::NameHash("Melee");
constexpr uint32_t kType_Blast = ape::NameHash("Blast");
constexpr uint32_t kType_Environment = ape::NameHash("environmental");
constexpr uint32_t kType_Projectile = ape::NameHash("Projectile");

// Entity type bit 8: sources whose projectiles a SystemCrackerShip ignores.
constexpr uint32_t kType_IgnoredByFigures = 0x100;

// Bodies that a push cannot move (keyframed or fixed).
bool IsPushable(void* body)
{
    if (!body)
        return false;
    const uint8_t motion = RigidBodyMotionType(body);
    return motion != 5 && motion != 4;
}

ape::Vec3 Scaled(const ape::Vec3& v, float s) { return { v.x * s, v.y * s, v.z * s, 0.0f }; }

} // namespace

namespace propdamage {

void SetFatal(EntityHitRecord& hit, bool alive)
{
    hit.flags = alive ? uint16_t(hit.flags & ~EntityHitRecord::kHit_Fatal)
                      : uint16_t(hit.flags | EntityHitRecord::kHit_Fatal);
}

// Collisions hurt above a speed threshold, in proportion to the excess
// speed, up to a maximum.
void Collision(ScriptedEntity& self, const PropDamageSettings& settings, EntityHitRecord& hit)
{
    if (!self.ReceiveHit(hit) || settings.collisionScale <= 0.0f || settings.collisionMax <= 0.0f)
        return;
    const float speed = hit.data.collision.speed;
    if (speed <= settings.collisionThreshold)
        return;
    const float amount = std::min((speed - settings.collisionThreshold) * settings.collisionScale,
                                  settings.collisionMax);
    SetFatal(hit, self.Damage(amount, hit.source, kType_PhysicsImpact));
}

// NOTE: the console's push code of this reaction has undecodable instruction
// data in the reference; it is written like the blast and environment pushes
// (against the hit direction).
void ApplyImpact(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit)
{
    const float strength = hit.data.impact.push;
    if (IsPushable(body) && strength != 0.0f && settings.impactPush != 0.0f)
        RigidBodyApplyImpulse(body, Scaled(hit.data.impact.direction, -strength * settings.impactPush));
    if (settings.impactScale > 0.0f)
        SetFatal(hit, self.Damage(hit.data.impact.damage * settings.impactScale, hit.source, kType_Melee));
}

void Impact(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit)
{
    if (self.ReceiveHit(hit))
        ApplyImpact(self, body, settings, hit);
}

// Blasts: full effect inside the inner radius, falling off to the outer one.
void ApplyBlast(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit,
                bool positiveOnly)
{
    const auto& blast = hit.data.blast;
    float falloff = 1.0f;
    if (blast.innerRadius < blast.distance && blast.innerRadius < blast.outerRadius)
        falloff = (blast.outerRadius - blast.distance) / (blast.outerRadius - blast.innerRadius);
    if (IsPushable(body) && blast.force != 0.0f && settings.blastPush > 0.0f)
        RigidBodyApplyImpulse(body, Scaled(blast.pushDirection, blast.force * settings.blastPush * falloff));
    const float amount = blast.damage * falloff * settings.blastScale;
    if (positiveOnly ? amount > 0.0f : settings.blastScale > 0.0f)
        self.Damage(amount, hit.source, kType_Blast);
    hit.flags |= EntityHitRecord::kHit_Fatal;
}

void Blast(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit,
           bool positiveOnly)
{
    if (self.ReceiveHit(hit))
        ApplyBlast(self, body, settings, hit, positiveOnly);
}

void Environment(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit)
{
    if (!self.ReceiveHit(hit))
        return;
    if (IsPushable(body) && hit.data.knock.knockback != 0.0f && settings.environmentPush != 0.0f)
        RigidBodyApplyImpulse(body, Scaled(hit.vec10, hit.data.knock.knockback * settings.environmentPush));
    if (settings.environmentScale > 0.0f)
        SetFatal(hit, self.Damage(hit.data.knock.amount * settings.environmentScale, hit.source, kType_Environment));
}

void Projectile(ScriptedEntity& self, const PropDamageSettings& settings, EntityHitRecord& hit, uint32_t type)
{
    if (!self.ReceiveHit(hit) || settings.projectileScale <= 0.0f)
        return;
    SetFatal(hit, self.Damage(hit.data.projectile.damage * settings.projectileScale, hit.source, type));
}

} // namespace propdamage

// -- shared helpers ------------------------------------------------------------------

void RigidBodyEntity::ReleaseBody(void* action)
{
    if (action)
        PhysicsReleaseAction(action);
    if (rigidBody) {
        if (RigidBodyInWorld(rigidBody))
            RigidBodyRemoveFromWorld(rigidBody);
        RigidBodyClearUserProperties(rigidBody);
        HavokRelease(rigidBody);
    }
}

ape::Vec3 RigidBodyEntity::BodyVelocity() const
{
    return rigidBody ? RigidBodyLinearVelocity(rigidBody) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

// Attacks look for people first: a prop's targeting score counts this much
// more (the lowest score comes first).
constexpr float kAttackScoreScale = 5.0f;

bool RigidBodyEntity::CanBePickedUp(Entity* other, int kind, const PropDamageSettings& settings,
                                    const Entity* refused, float* priority)
{
    if (kind == 0) {
        if (!settings.CanHurt() || (other && other == refused))
            return false;
        if (priority)
            *priority *= kAttackScoreScale;
    } else if (kind != 4) {
        return false;
    }
    return Entity::CanInteractWith(other, kind, priority);
}

void RigidBodyEntity::MoveBody(void* body, const ape::Matrix34& transform)
{
    const ape::Vec3 from = RigidBodyPosition(body);
    RigidBodySetTransform(body, transform);
    if (transform.translation.x - from.x != 0.0f || transform.translation.y - from.y != 0.0f ||
        transform.translation.z - from.z != 0.0f)
        RigidBodyWakeConnected(body);
}

void RigidBodyEntity::SetBodyVelocity(void* body, const ape::Vec3& velocity)
{
    if (!body || !RigidBodyInWorld(body))
        return;
    uint8_t motion = RigidBodyMotionType(body);
    if (motion == 5 || motion == 4)
        return;
    RigidBodySetLinearVelocity(body, { velocity.x, velocity.y, velocity.z, 0.0f });
}

ape::Vec3 RigidBodyEntity::BodyMassCenter() const
{
    return rigidBody ? RigidBodyCenterOfMass(rigidBody) : Position();
}

// -- definition bounds ------------------------------------------------------------------

namespace {
// Bounds of the template body's shape at the identity transform (hkpShape::getAabb,
// converted to an engine box), or the entity default without a body.
void BodyBounds(const EntityDef* def, void* body, ape::Aabb& out)
{
    if (body)
        HavokShapeLocalAabb(RigidBodyShape(body), out);
    else
        EntityDefBaseBounds(def, out);
}
} // namespace

// @func 0x00167370 RigidPropDef::GetBounds
void RigidPropDef::GetBounds(ape::Aabb& out) const { BodyBounds(this, templateBody, out); }
// @func 0x0016B050 AlterEgoBentleyDef::GetBounds
void AlterEgoBentleyDef::GetBounds(ape::Aabb& out) const { BodyBounds(this, templateBody, out); }
// @func 0x00176E80 AlterEgoDef::GetBounds
void AlterEgoDef::GetBounds(ape::Aabb& out) const { BodyBounds(this, templateBody, out); }
// @func 0x0017D940 SystemCrackerShipDef::GetBounds
void SystemCrackerShipDef::GetBounds(ape::Aabb& out) const { BodyBounds(this, templateBody, out); }
// @func 0x0018FE60 SystemCrackerDroneDef::GetBounds
void SystemCrackerDroneDef::GetBounds(ape::Aabb& out) const { BodyBounds(this, templateBody, out); }
// @func 0x001B4650 PushBlockDef::GetBounds
void PushBlockDef::GetBounds(ape::Aabb& out) const { BodyBounds(this, templateBody, out); }
// @func 0x001F9D70 ItemDef::GetBounds
// NOTE: also the slot of the definition class at 0x00B18F18 (inherited).
void ItemDef::GetBounds(ape::Aabb& out) const { BodyBounds(this, templateBody, out); }

// -- AlterEgoEntity (vtable 0x00B14968; damage block at definition +0xC8) -------------

// @func 0x001783E0 AlterEgoEntity::Release
bool AlterEgoEntity::Release(bool kill)
{
    if (kill) {
        SetAlterState(4);
        if (rigidBody) {
            RigidBodyClearUserProperties(rigidBody);
            HavokRelease(rigidBody);
        }
        if (animScript1A4) {
            OrphanAndReleaseAnimScript(animScript1A4);
            animScript1A4 = nullptr;
        }
        if (animScript1A0) {
            OrphanAndReleaseAnimScript(animScript1A0);
            // NOTE: the console clears +0x1A4 here again, leaving +0x1A0 set.
            animScript1A4 = nullptr;
        }
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x00178548 AlterEgoEntity::SetFlag80
void AlterEgoEntity::SetFlag80(bool on, int part)
{
    Entity::SetFlag80(on, part);
    if (!rigidBody || RigidBodyInWorld(rigidBody) != on)
        return;
    if (on)
        RigidBodyRemoveFromWorld(rigidBody);
    else if (alterState != 0)
        RigidBodyAddToWorld(rigidBody, ~0u);
}

// @func 0x0017734C AlterEgoEntity::SetAlterState
void AlterEgoEntity::SetAlterState(int32_t state)
{
    if (state == alterState)
        return;
    switch (state) {
    case 1:
        SetVisible(true, true, true, true);
        if (rigidBody && !RigidBodyInWorld(rigidBody))
            RigidBodyAddToWorld(rigidBody, collisionGroup);
        else if (rigidBody)
            RigidBodySetFilterGroup(rigidBody, collisionGroup);
        stateTime = 0.0f;
        break;
    case 3:
        stateTime = 0.0f;
        break;
    case 4:
        if (rigidBody && RigidBodyInWorld(rigidBody))
            RigidBodyRemoveFromWorld(rigidBody);
        break;
    default:
        break;
    }
    alterState = state;
}

// @func 0x0017B518 AlterEgoEntity::PostUpdate
bool AlterEgoEntity::PostUpdate(float dt)
{
    enum : int32_t { kAlter_Alive = 1, kAlter_Still = 2, kAlter_Fading = 3, kAlter_Gone = 4 };
    constexpr uint32_t kHud_Race = ape::NameHash("ScoreMenu");  // NOTE: element name unknown
    constexpr uint32_t kState_LifetimeOver = ape::NameHash("Destroy");
    constexpr uint32_t kAlterFlag_Remove = 0x8000u;
    constexpr float kStillTolerance = 0.001f;

    flashTime += dt;
    if (flashTime > 1.0f)
        flashTime -= 1.0f;
    if (!ScriptedEntity::PostUpdate(dt))
        return false;

    const AlterEgoDef* alterDef = Def();
    auto copyBodyTransform = [this]() {
        if (rigidBody && RigidBodyInWorld(rigidBody))
            Entity::SetTransform(RigidBodyTransform(rigidBody));
    };
    switch (alterState) {
    case kAlter_Alive:
    case kAlter_Still: {
        // The race HUD holds everything while it shows its element.
        if (levels::ai::HudObjectPausesAI(hud::Find(kHud_Race)))
            return true;
        stateTime += dt;
        UpdateScreenEvents();
        if (health > 0.0f && flashing)
            AddToInstanceRenderList(this);   // so UpdateFade runs this frame
        if (rigidBody && !(flags & kEnt_80) && !RigidBodyInWorld(rigidBody)) {
            // The body was taken out of the world: the alter ego is gone.
            SetAlterState(kAlter_Gone);
            break;
        }
        const float lifetime = alterDef->field_C4;   // negative: forever
        if (lifetime >= 0.0f && stateTime >= lifetime) {
            if (animScript)
                animScript->SetState(kState_LifetimeOver);
            SetAlterState(alterDef->field_F0 > 0.0f ? kAlter_Fading : kAlter_Gone);
            break;
        }
        if (alterState == kAlter_Still && rigidBody && RigidBodyInWorld(rigidBody)) {
            const ape::Vec3 velocity = RigidBodyLinearVelocity(rigidBody);
            if (std::fabs(velocity.x) > kStillTolerance || std::fabs(velocity.y) > kStillTolerance ||
                std::fabs(velocity.z) > kStillTolerance) {
                const ape::Vec3 zero{ 0.0f, 0.0f, 0.0f, 0.0f };
                RigidBodySetLinearVelocity(rigidBody, zero);
                RigidBodySetAngularVelocity(rigidBody, zero);
            }
        }
        copyBodyTransform();
        break;
    }
    case kAlter_Fading: {
        const float fadeTime = alterDef->field_F0;
        stateTime += dt;
        const float t = std::clamp(stateTime / fadeTime, 0.0f, 1.0f);
        SetAlpha(static_cast<uint8_t>(static_cast<int>((1.0f - t) * 255.0f)), true, true, false);
        if (stateTime >= fadeTime)
            SetAlterState(kAlter_Gone);
        copyBodyTransform();
        break;
    }
    case kAlter_Gone:
        return false;
    default:
        break;
    }
    if (alterFlags & kAlterFlag_Remove) {
        alterFlags &= ~kAlterFlag_Remove;
        SetAlterState(kAlter_Gone);
    }
    return true;
}

namespace {

// Script events of the alter ego's place relative to the player. NOTE: the
// names behind the hashes are unknown; these describe when each is sent.
// Screen events: sent strongest first (see UpdateScreenEvents).
constexpr uint32_t kEvent_OnLeft = ape::NameHash("OnLeft");
constexpr uint32_t kEvent_OnAbove = ape::NameHash("OnAbove");
constexpr uint32_t kEvent_OnBelow = ape::NameHash("OnBelow");
constexpr uint32_t kEvent_OnRight = ape::NameHash("OnRight");          // see UpdateScreenEvents
constexpr uint32_t kEvent_OnNear = ape::NameHash("OnNear");
constexpr uint32_t kEvent_OnFar = ape::NameHash("OnFar");
constexpr uint32_t kEvent_OnAxis = ape::NameHash("OnAxis");
// World events.
constexpr uint32_t kEvent_PlayerInSight = 0x9CC1D6D2u;
constexpr uint32_t kEvent_PlayerOutOfSight = 0x93348A0Du;
constexpr uint32_t kEvent_FacingPlayer = ape::NameHash("OnPlayerTargetable");
constexpr uint32_t kEvent_OnTargeted = ape::NameHash("OnTargeted");

constexpr uint32_t kScreenEvents[] = {
    kEvent_OnAbove, kEvent_OnBelow, kEvent_OnLeft, kEvent_OnRight,
    kEvent_OnFar,   kEvent_OnNear,  kEvent_OnAxis,
};
constexpr uint32_t kWorldEvents[] = {kEvent_FacingPlayer, kEvent_PlayerInSight, kEvent_PlayerOutOfSight,
                                     kEvent_OnTargeted};

// The player character nearer to `self` (the first player's when the second
// has none).
float Length3(float x, float y, float z) { return std::sqrt(x * x + y * y + z * z); }
float Distance3(const ape::Vec3& a, const ape::Vec3& b) { return Length3(a.x - b.x, a.y - b.y, a.z - b.z); }

Entity* NearerPlayerCharacter(const Entity* self)
{
    Entity* first = g_game->Player(0).character;
    Entity* second = g_game->Player(1).character;
    if (!second)
        return first;
    if (!first)
        return second;
    const ape::Vec3& p = self->transform.translation;
    return Distance3(p, first->transform.translation) > Distance3(p, second->transform.translation) ? second : first;
}

} // namespace

// @func 0x0017C6D8 AlterEgoSeeThrough
// Entities of these types do not block the alter ego's view of the player
// (line-of-sight filter of CanSeeNearerPlayer). NOTE: the type bits' names
// are not known.
static bool AlterEgoSeeThrough(Entity* entity)
{
    constexpr uint32_t kSeeThroughTypes0 = 0xFFC06800u;
    constexpr uint32_t kSeeThroughTypes1 = 0x000000FDu;
    return (entity->typeBits[0] & kSeeThroughTypes0) != 0 || (entity->typeBits[1] & kSeeThroughTypes1) != 0;
}

// @func 0x0017A1E0 AlterEgoEntity::CanSeeNearerPlayer
bool AlterEgoEntity::CanSeeNearerPlayer()
{
    return HasLineOfSight(this, NearerPlayerCharacter(this), &AlterEgoSeeThrough);
}

// @func 0x0017A3F0 AlterEgoEntity::UpdateScreenEvents
// Two groups of events, each looked at only when one of the anim scripts
// handles an event of the group:
//  * screen events, from where the nearer player and the alter ego appear
//    in the main view (screen units, 0..1, y down). Each applicable event is
//    queued with a weight (more negative = stronger) and the queue is sent
//    in weight order;
//  * world events: whether the player is in sight, whether the alter ego
//    faces the player and whether the player faces it.
void AlterEgoEntity::UpdateScreenEvents()
{
    Entity* player = NearerPlayerCharacter(this);
    if (!player)
        return;

    auto handles = [this](const uint32_t* events, size_t count) {
        for (size_t i = 0; i < count; ++i) {
            if (ScriptHasEvent(events[i], animScript1A0) || ScriptHasEvent(events[i], animScript1A4))
                return true;
        }
        return false;
    };

    if (handles(kScreenEvents, std::size(kScreenEvents))) {
        constexpr float kOffset = 0.05f;        // screen offset that counts as a side
        constexpr float kAligned = 0.07f;       // screen offset that counts as in line
        constexpr float kNear = 0.2f;
        constexpr float kFar = 0.8f;

        ape::AVLMulti<float, uint32_t> queue(true);
        const ape::Vec3 playerOnScreen = WorldToScreenPoint(player->transform.translation);
        const ape::Vec3 selfOnScreen = WorldToScreenPoint(transform.translation);

        const float dx = playerOnScreen.x - selfOnScreen.x;
        if (dx < -kOffset)
            queue.Add(dx, kEvent_OnLeft);

        // On screen and lined up with the player: whether the spline the
        // alter ego follows heads toward the player.
        const bool onScreen =
            selfOnScreen.x > 0.0f && selfOnScreen.x < 1.0f && selfOnScreen.y > 0.0f && selfOnScreen.y < 1.0f;
        if (onScreen && (ScriptHasEvent(kEvent_OnAxis, animScript1A0) ||
                         ScriptHasEvent(kEvent_OnAxis, animScript1A4))) {
            const float playerDy = playerOnScreen.y - selfOnScreen.y;
            const bool alignedX = std::fabs(dx) < kAligned;
            const bool alignedY = std::fabs(playerDy) < kAligned;
            EntityComponent* follower = GetComponent(components::kCompDesc_AeSpline);
            ape::world::ApeSplineInstance* spline =
                follower ? static_cast<components::SplineFollowerComponent*>(follower)->spline : nullptr;
            if ((alignedX || alignedY) && spline) {
                ape::Vec3 tangent{};
                spline->EvaluateTangent(0.1f, tangent, false);
                bool ahead;
                if (std::fabs(tangent.y) > std::fabs(tangent.x))
                    ahead = alignedX && ((tangent.y < 0.0f && playerDy < 0.0f) || (tangent.y > 0.0f && playerDy > 0.0f));
                else
                    ahead = alignedY && ((tangent.x < 0.0f && dx < 0.0f) || (tangent.x > 0.0f && dx > 0.0f));
                if (ahead)
                    queue.Add(dx, kEvent_OnAxis);
            }
        }

        const float dy = selfOnScreen.y - playerOnScreen.y;
        if (dy < -kOffset)
            queue.Add(dy, kEvent_OnAbove);
        if (dy > kOffset)
            queue.Add(-dy, kEvent_OnBelow);
        // NOTE: the console tests the vertical offset again here; by its
        // place next to the "left" event this one was probably meant for the
        // player being to the right (dx > 0.05).
        if (dy > kOffset)
            queue.Add(-dy, kEvent_OnRight);

        const float distance = Length3(selfOnScreen.x - playerOnScreen.x, selfOnScreen.y - playerOnScreen.y,
                                       selfOnScreen.z - playerOnScreen.z);
        if (distance < kNear)
            queue.Add(-((kNear - distance) / kNear), kEvent_OnNear);
        if (distance > kFar)
            queue.Add(-((distance - kFar) / kNear), kEvent_OnFar);

        // Send the queue in weight order. NOTE: the console's walk ends after
        // the first weight that holds more than one event.
        using Node = ape::AVLMulti<float, uint32_t>::Node;
        auto sendInOrder = [this](auto&& self, const Node* node) -> bool {
            if (!node)
                return true;
            if (!self(self, node->left))
                return false;
            SendScriptEvent(node->item);
            if (node->next) {
                for (const Node* link = node->next; link; link = link->next)
                    SendScriptEvent(link->item);
                return false;
            }
            return self(self, node->right);
        };
        sendInOrder(sendInOrder, queue.Root());
    }

    if (!handles(kWorldEvents, std::size(kWorldEvents)))
        return;

    const ape::Vec3& selfPos = transform.translation;
    const ape::Vec3& playerPos = player->transform.translation;
    const float tx = playerPos.x - selfPos.x;
    const float ty = playerPos.y - selfPos.y;
    const float tz = playerPos.z - selfPos.z;
    if (!CanSeeNearerPlayer()) {
        SendScriptEvent(kEvent_PlayerOutOfSight);
        return;
    }
    SendScriptEvent(kEvent_PlayerInSight);

    // The way the alter ego faces: its forward axis, or where its weapon
    // aims.
    constexpr float kFacingCos = 0.9f;
    constexpr float kFacingMiss = 1.0f;     // metres the facing line may pass the player by
    ape::Vec3 facing = transform.zAxis;
    if (EntityComponent* weapon = EntitySkin(this))
        WeaponShotDirection(weapon, facing, nullptr, 0);

    const float inv = 1.0f / Length3(tx, ty, tz);
    const float nx = tx * inv, ny = ty * inv, nz = tz * inv;
    if (facing.x * nx + facing.y * ny + facing.z * nz > kFacingCos) {
        const float along = facing.x * tx + facing.y * ty + facing.z * tz;
        if (Length3(facing.x * along - tx, facing.y * along - ty, facing.z * along - tz) < kFacingMiss)
            SendScriptEvent(kEvent_FacingPlayer);
    }
    const ape::Vec3& playerFacing = player->transform.zAxis;
    if (-nx * playerFacing.x - ny * playerFacing.y - nz * playerFacing.z > kFacingCos)
        SendScriptEvent(kEvent_OnTargeted);
}

// @func 0x0017A178 AlterEgoEntity::SendScriptEvent
void AlterEgoEntity::SendScriptEvent(uint32_t event)
{
    if (animScript1A0)
        static_cast<ape::ApeAnimScriptInstance*>(animScript1A0)->SendEvent(event);
    if (animScript1A4)
        static_cast<ape::ApeAnimScriptInstance*>(animScript1A4)->SendEvent(event);
}

// @func 0x001787E0 AlterEgoEntity::GetGravityFactor
float AlterEgoEntity::GetGravityFactor()
{
    if (!PhysicsWorldPresent())
        return 0.0f;
    void* body = GetRigidBody();
    return body ? RigidBodyGravityFactor(body) : 0.0f;
}

// @func 0x001788A0 AlterEgoEntity::Detached
void AlterEgoEntity::Detached(float gravityFactor)
{
    if (PhysicsWorldPresent()) {
        if (void* body = GetRigidBody())
            RigidBodySetGravityFactor(body, gravityFactor);
    }
    Entity::Detached(gravityFactor);
}

// @func 0x0017BD28 AlterEgoEntity::SetTransform
void AlterEgoEntity::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (rigidBody && RigidBodyInWorld(rigidBody))
        MoveBody(rigidBody, m);
}

// @func 0x0017C7F8 AlterEgoEntity::UpdateFade
void AlterEgoEntity::UpdateFade()
{
    Entity::UpdateFade();
    if (health > 0.0f && flashing && (flags & kEnt_Visible) &&
        std::cos(flashTime * 4.0f * 2.0f * 3.1415f) > 0.0f) {
        EntityApplyFade(this, flashFade, true);
        flashVisible = object && object->IsVisible();
        SetVisible(false, true, true, false);
    }
}

// @func 0x0017A008 AlterEgoEntity::CanInteractWith
bool AlterEgoEntity::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (alterState != 1)
        return false;
    switch (kind) {
    case 0:
        if (Def()->deathFlags & 0x80000000u)
            return false;
        if (other && other == refusedPartner)
            return false;
        if (priority)
            *priority *= kAttackScoreScale;
        break;
    case 3:
        break;
    case 4:
        if (!rigidBody || RigidBodyMass(rigidBody) <= 0.0f || Def()->field_C4 > 0.0f ||
            (classBits & 0x10000))
            return false;
        break;
    default:
        return false;
    }
    return Entity::CanInteractWith(other, kind, priority);
}

// @func 0x00178650 AlterEgoEntity::SetVelocity
void AlterEgoEntity::SetVelocity(const ape::Vec3& velocity) { SetBodyVelocity(rigidBody, velocity); }

// @func 0x00178744 AlterEgoEntity::GetVelocity
ape::Vec3 AlterEgoEntity::GetVelocity() { return BodyVelocity(); }

// @func 0x00179F74 AlterEgoEntity::GetAimPoint
ape::Vec3 AlterEgoEntity::GetAimPoint() { return BodyMassCenter(); }

namespace {
// NOTE: layer meaning unknown; impacts from it are ignored.
constexpr uint32_t kLayer_IgnoredImpacts = 16;
constexpr float kMaxLandingAngle = 1.0471976f;   // 60 degrees

// The impact came from a keyframed or fixed body.
bool HitByStaticBody(const EntityHitRecord& hit)
{
    void* body = HitOtherBody(hit);
    if (!body)
        return false;
    const uint8_t motion = RigidBodyMotionType(body);
    return motion == 5 || motion == 4;
}

// Angle between the contact normal and up.
float ContactAngle(const EntityHitRecord& hit)
{
    return std::acos(std::clamp(hit.data.collision.normalUp, -1.0f, 1.0f));
}

// NOTE: type bits 3 and 74 look like the player characters' (unconfirmed).
bool IsPlayerSide(const Entity* entity)
{
    return entity && (entity->HasTypeBit(3) || entity->HasTypeBit(74));
}

// Collision damage of the settings for the hit's speed (0 below the threshold).
float CollisionAmount(const PropDamageSettings& settings, const EntityHitRecord& hit)
{
    const float speed = hit.data.collision.speed;
    if (speed <= settings.collisionThreshold)
        return 0.0f;
    return std::min((speed - settings.collisionThreshold) * settings.collisionScale, settings.collisionMax);
}
} // namespace

// @func 0x00178990 AlterEgoEntity::OnHitCategory0
void AlterEgoEntity::OnHitCategory0(EntityHitRecord& hit)
{
    if (HitOtherCollisionLayer(hit) == kLayer_IgnoredImpacts || !ReceiveHit(hit))
        return;
    const AlterEgoDef* d = Def();
    const bool hardLanding = (d->deathFlags & (1u << 29)) && HitByStaticBody(hit) &&
                             ContactAngle(hit) < kMaxLandingAngle &&
                             d->damage.collisionThreshold <= hit.data.collision.speed;
    const bool touched = (d->deathFlags & (1u << 30)) && IsPlayerSide(hit.source);
    if (hardLanding || touched) {
        Damage(maxHealth, hit.source, kType_PhysicsImpact);
        hit.flags |= EntityHitRecord::kHit_Fatal;
        return;
    }
    const PropDamageSettings& settings = d->damage;
    if (settings.collisionScale <= 0.0f || settings.collisionMax <= 0.0f)
        return;
    if (hit.data.collision.speed > settings.collisionThreshold)
        propdamage::SetFatal(hit, Damage(CollisionAmount(settings, hit), hit.source, kType_PhysicsImpact));
}

// @func 0x0017C088 AlterEgoEntity::Interface17CSlot5
// @func 0x0017C6B0 AlterEgoEntity::Interface17CSlot5 (thunk, +0x17C)
void AlterEgoEntity::Interface17CSlot5(const void* event)
{
    constexpr uint32_t kLayer_NoImpact = 5;
    constexpr uint32_t kDeath_LandOnStatic = 1u << 28;
    constexpr uint32_t kAlter_Landed = 0x80000000u;   // field_19C bit 31

    const float speed = -ContactEventProjectedVelocity(event);
    ape::Vec3 normal = ContactEventNormal(event);
    void* mine = ContactEventBody(event, 0);
    void* other = ContactEventBody(event, 1);
    if (mine != rigidBody) {
        std::swap(mine, other);
        normal = {-normal.x, -normal.y, -normal.z, 0.0f};
    }
    const uint32_t myFilter = mine ? RigidBodyFilterInfo(mine) : 0u;
    const uint32_t otherFilter = other ? RigidBodyFilterInfo(other) : 0u;
    const bool noImpact = (myFilter & 0x1Fu) == kLayer_NoImpact || (otherFilter & 0x1Fu) == kLayer_NoImpact;
    const bool sameGroup = (myFilter >> 16) == (otherFilter >> 16);

    if (!noImpact && !sameGroup) {
        EntityHitRecord hit;
        hit.reaction = 0;
        hit.damageBits = 0;
        hit.vec10 = ContactEventPosition(event);
        const auto setNormal = [&hit](const ape::Vec3& n) {
            hit.data.collision.normalX = n.x;
            hit.data.collision.normalUp = n.y;
            hit.data.collision.normalZ = n.z;
        };
        const float myMass = RigidBodyMass(mine);
        const float otherMass = RigidBodyMass(other);
        const float totalMass = myMass + otherMass;
        const auto share = [&](float mass) { return totalMass > 0.0f ? speed * mass / totalMass : speed; };

        auto* otherOwner = other ? static_cast<Entity*>(RigidBodyOwner(other)) : nullptr;
        const bool otherIsEntity = other && RigidBodyOwnerType(other) == kBodyOwner_Entity && otherOwner;
        if (otherIsEntity && otherOwner->HasTypeBit(1) && !otherOwner->HasTypeBit(3)) {
            if (otherOwner->HasTypeBit(7)) {
                ContactEventDisable(event);
            } else {
                // The other entity takes our share of the impact.
                hit.flags = EntityHitRecord::kHit_Deferrable;   // category 0: physics impact
                hit.source = this;
                hit.data.collision.otherCollidable = mine;
                setNormal({-normal.x, -normal.y, -normal.z, 0.0f});
                hit.data.collision.speed = share(myMass);
                static_cast<ScriptedEntity*>(otherOwner)->OnHitCategory0(hit);
                if (hit.flags & EntityHitRecord::kHit_Fatal)
                    ContactEventDisable(event);
            }
        }
        hit.flags = EntityHitRecord::kHit_Deferrable;
        hit.source = otherOwner;
        hit.data.collision.otherCollidable = other;
        setNormal(normal);
        hit.data.collision.speed = share(otherMass > 0.0f ? otherMass : totalMass);
        OnHitCategory0(hit);
        if (hit.flags & EntityHitRecord::kHit_Fatal)
            ContactEventDisable(event);
    }

    // Landing on fixed or keyframed ground no steeper than 60 degrees.
    if ((Def()->deathFlags & kDeath_LandOnStatic) && !(field_19C & kAlter_Landed) && other) {
        const uint8_t motion = RigidBodyMotionType(other);
        if ((motion == kMotionType_Fixed || motion == kMotionType_Keyframed) &&
            std::acos(std::clamp(normal.y, -1.0f, 1.0f)) < kMaxLandingAngle) {
            ContactEventDisable(event);
            field_19C |= kAlter_Landed;
        }
    }
}

// @func 0x00178CA0 AlterEgoEntity::OnHitCategory1
void AlterEgoEntity::OnHitCategory1(EntityHitRecord& hit) { HitImpact(Def()->damage, hit); }

// @func 0x00178F20 AlterEgoEntity::OnHitCategory2
void AlterEgoEntity::OnHitCategory2(EntityHitRecord& hit) { HitBlast(Def()->damage, hit, false); }

// @func 0x001791A0 AlterEgoEntity::OnHitCategory3
void AlterEgoEntity::OnHitCategory3(EntityHitRecord& hit) { HitEnvironment(Def()->damage, hit); }

// @func 0x00179390 AlterEgoEntity::OnHitCategory4
void AlterEgoEntity::OnHitCategory4(EntityHitRecord& hit) { HitProjectile(Def()->damage, hit, hit.reaction); }

// @func 0x00179F68 AlterEgoEntity::ProjectileDamageScale
float AlterEgoEntity::ProjectileDamageScale() const { return Def()->damage.projectileScale; }

// -- SystemCrackerDrone (vtable 0x00B14DE0; damage block at definition +0xC4) ----------------

// @func 0x0019211C SystemCrackerDrone::Release
bool SystemCrackerDrone::Release(bool kill)
{
    if (kill) {
        SetTargetState(5);
        ReleaseBody(bodyAction);
    }
    return ScriptedEntity::Release(kill);
}

namespace {

// Shared body of the flag-80 overrides: the body leaves the world with the
// flag, and returns (with its action) when the entity is in `activeState`.
void ToggleBodyInWorld(void* body, void* action, bool on, bool active)
{
    if (!body || RigidBodyInWorld(body) != on)
        return;
    if (on) {
        RigidBodyRemoveFromWorld(body);
    } else if (active) {
        RigidBodyAddToWorld(body, ~0u);
        if (action)
            PhysicsAddAction(action);
    }
}

// Collision group of the entity's body (slot 36 hands it out), else `fallback`.
uint32_t BodyCollisionGroup(Entity* entity, uint32_t fallback)
{
    if (!PhysicsWorldPresent())
        return fallback;
    void* body = entity->GetRigidBody();
    return body ? RigidBodyCollisionGroup(body) : fallback;
}

constexpr uint32_t kMsg_KillOrder = ape::NameHash("ChangeScriptState");
constexpr uint32_t kKillOrder_All = 0x00014FBCu;

} // namespace

// @func 0x00190054 SystemCrackerDrone::SetTargetState
void SystemCrackerDrone::SetTargetState(int state)
{
    GetTargetState97();
    EntitySetState(this, 0, state);
    stateHistory[historyIndex] = uint8_t(state);
    OnTargetStateChanged();
}

// @func 0x0018E9FC SystemCrackerDrone::IsFreeTarget
bool SystemCrackerDrone::IsFreeTarget(Entity* entity)
{
    if (!(entity->typeBits[0] & 0x200))
        return true;
    auto* target = static_cast<SystemCrackerDrone*>(entity);
    return !target->holder && (!target->stacking || !target->parent);
}

// @func 0x001918B0 SystemCrackerDrone::FindObjectByModel
ape::world::ApeObj* SystemCrackerDrone::FindObjectByModel(ape::world::ApeObj* object, uint32_t model)
{
    if (object->GetDef()->GetAnimHash() == model)
        return object;
    for (ape::world::ApeObj* child = object->GetFirstChild(); child; child = child->GetNextSibling()) {
        if (ape::world::ApeObj* found = FindObjectByModel(child, model))
            return found;
    }
    return nullptr;
}

// @func 0x00194714 SystemCrackerDrone::GetTargetState
int SystemCrackerDrone::GetTargetState() { return EntityGetState(this, 0); }

// @func 0x001962A8 SystemCrackerDrone::GetTargetState97
int SystemCrackerDrone::GetTargetState97() { return GetTargetState(); }

// @func 0x001947B0 SystemCrackerDrone::OnTargetStateChanged
void SystemCrackerDrone::OnTargetStateChanged()
{
    constexpr uint32_t kBodyOwnerTypeKey = ape::NameHash("OwnerType");
    constexpr uint32_t kBodyOwnerPtrKey = ape::NameHash("OwnerPtr");
    constexpr uint32_t kBodyOwner_Entity = ape::NameHash("Entity");
    constexpr uint32_t kTargetLayer = 9;
    constexpr float kCapsuleClearance = 0.3f;
    static const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};

    const int state = GetTargetState();
    if (state == 1) {
        historyIndex = 0;
        if (rigidBody)
            return;
        field_1A0 = {field_208, 7.0f, field_208, 0.0f};
        if (collisionGroup == 0 || collisionGroup == ~0u)
            collisionGroup = PhysicsWorldNewCollisionGroup();
        // NOTE: the console stores the owner pointer property by address of
        // a zero vector; the port stores the entity as the other bodies do.
        rigidBody = SystemCrackerDroneCreateBody(physics::CalcFilterInfo(kTargetLayer, collisionGroup, 0, 0), field_208,
                                          field_208 - field_20C + kCapsuleClearance, field_220, field_1EC == 0.0f,
                                          GetDebugName());

        // The world object is lifted by field_20C.
        ape::Matrix34 frame = object->GetWorld();
        frame.translation.y += field_20C;
        object->SetPosition(frame.translation);
        SetRestoreTransform(frame);
        SetTransform(frame);

        RigidBodySetTransform(rigidBody, objectRestoreTransform);
        RigidBodySetLinearVelocity(rigidBody, kZero);
        RigidBodySetAngularVelocity(rigidBody, kZero);
        RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
        RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
        RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
        RigidBodyAddEntityListener(rigidBody, static_cast<EntityInterface180*>(this));
        RigidBodyAddToWorld(rigidBody, ~0u);
        if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this))) {
            weapon->ownerGroup = collisionGroup;
            weapon->projectileTag = kTargetLayer;
        }
        field_230 = objectRestoreTransform.translation;
    } else if (state == 3) {
        historyIndex = 0;
        if (rigidBody) {
            SetTransform(objectRestoreTransform);
            RigidBodySetTransform(rigidBody, objectRestoreTransform);
            // Face where the entity faces (heading about the up axis).
            const ape::Vec3& facing = transform.zAxis;
            const float len = std::sqrt(facing.x * facing.x + facing.z * facing.z);
            if (len > 0.001f) {
                const float heading = std::atan2(facing.x / len, facing.z / len);
                wantedHeading = heading;
                field_1E8 = heading;
            }
        }
        SetTargetState(2);
    }
}

// @func 0x00192220 SystemCrackerDrone::SetFlag80
void SystemCrackerDrone::SetFlag80(bool on, int part)
{
    Entity::SetFlag80(on, part);
    ToggleBodyInWorld(rigidBody, bodyAction, on, !on && GetTargetState() == 2);
}

// @func 0x001924F8 SystemCrackerDrone::GetRenderId
uint32_t SystemCrackerDrone::GetRenderId() { return BodyCollisionGroup(this, collisionGroup); }

// @func 0x001975DC SystemCrackerDrone::SetRenderId
void SystemCrackerDrone::SetRenderId(uint32_t id)
{
    if (PhysicsWorldPresent() && rigidBody)
        RigidBodySetCollisionGroup(rigidBody, id);
    collisionGroup = id;
    Entity::SetRenderId(id);
}

namespace {
// State `stateHash` of the anim script a watcher runs, or null.
ape::ApeAnimScriptState* WatcherScriptState(ape::ApeAnimScriptInstance* instance, uint32_t stateHash)
{
    ape::ApeAnimScript* script = instance ? instance->GetScript() : nullptr;
    return script ? script->FindState(stateHash) : nullptr;
}

// NOTE: state names unknown.
constexpr uint32_t kState_WatcherStacked = ape::NameHash("OnEnter");
constexpr uint32_t kState_WatcherFigure = ape::NameHash("NoSpaceship");
constexpr uint32_t kState_WatcherModel = ape::NameHash("NoKey");
constexpr uint32_t kMsgKey_TargetDropped = ape::NameHash("SystemCracker");
constexpr uint32_t kMsg_TargetDropped = ape::NameHash("OnKeyDropped");
constexpr uint64_t kClass_Carried = 1ull << 17;
} // namespace

// @func 0x001943F0 SystemCrackerDrone::AddWatcher
bool SystemCrackerDrone::AddWatcher(void* watcher)
{
    Entity::AddWatcher(watcher);
    if (!stacking)
        return false;
    auto* instance = static_cast<ape::ApeAnimScriptInstance*>(static_cast<Entity*>(watcher)->GetAnimScript());
    if (!instance)
        return false;
    ape::ApeAnimScriptState* state = WatcherScriptState(instance, kState_WatcherStacked);
    if (!state || !object || !state->HasEvent(instance, object->GetNameHash()))
        return false;
    EntityPostScriptMessage(this, kMsgKey_TargetDropped, kMsg_TargetDropped, 0);
    if (holder)
        holder->held = nullptr;
    stackObject = nullptr;
    holder = nullptr;
    parent = nullptr;
    classBits &= ~kClass_Carried;
    Damage(maxHealth, nullptr, 0);
    return true;
}

// @func 0x0018E384 SystemCrackerShip::AddWatcher
bool SystemCrackerShip::AddWatcher(void* watcher)
{
    Entity::AddWatcher(watcher);
    auto* instance = static_cast<ape::ApeAnimScriptInstance*>(static_cast<Entity*>(watcher)->GetAnimScript());
    if (!instance)
        return true;
    ape::ApeAnimScriptState* state = nullptr;
    if (modelName == 0)
        state = WatcherScriptState(instance, kState_WatcherFigure);
    if (!state)
        state = WatcherScriptState(instance, kState_WatcherModel);
    if (!state)
        return true;
    if (!held)
        instance->SetStateAndUpdate(state);
    return false;
}

// @func 0x00197210 SystemCrackerDrone::UpdateFade
void SystemCrackerDrone::UpdateFade()
{
    Entity::UpdateFade();
    bool on = flashing;
    if (on && std::cos(flashTime * 3.1415f * 2.0f / 0.2f) < 0.0f)
        on = false;
    if (health > 0.0f) {
        if (!on || !(flags & kEnt_Visible))
            return;
        EntityApplyFade(this, flashFade, true);
        if (health <= 0.0f)
            SetVisible(true, true, true, true);
    } else {
        SetVisible(false, true, true, false);
        if (health <= 0.0f)
            SetVisible(true, true, true, true);
        flashVisible = (flags & kEnt_Visible) != 0;
        return;
    }
    flashVisible = (flags & kEnt_Visible) != 0;
    SetVisible(false, true, true, false);
}

// @func 0x00195F70 SystemCrackerDrone::Update
bool SystemCrackerDrone::Update(float dt)
{
    enum : int { kState_Spawn = 0, kState_Appear = 1, kState_Active = 2, kState_Ready = 3, kState_Gone = 6 };
    constexpr uint32_t kHud_Race = ape::NameHash("ScoreMenu");  // NOTE: element name unknown

    if (health > 0.0f && killPending) {
        Damage(maxHealth, g_game->players[0].character, 0);
    }
    if (health <= 0.0f) {
        if (EntityComponent* skin = EntitySkin(this))
            SkinSetFlag30(skin, false);
        if (GetTargetState() == kState_Active)
            SetTargetState(kState_Gone);
    } else if (field_1B4 != 0) {
        --field_1B4;
    }
    if (health > 0.0f && flashing) {
        flashTime += dt;
        AddToInstanceRenderList(this);   // so UpdateFade runs this frame
    }

    if (!raceHud)
        raceHud = hud::Find(kHud_Race);
    // The race HUD shows its element while everyone has to wait.
    const bool held = levels::ai::HudObjectPausesAI(raceHud);
    if (!held) {
        switch (GetTargetState()) {
        case kState_Spawn:
            SetTargetState(kState_Appear);
            break;
        case kState_Appear:
            SetTargetState(kState_Ready);
            break;
        case kState_Active:
            UpdateDriving(dt);
            if (growDuration > 0.0f) {
                growTime += dt;
                float scale = growTime / growDuration;
                if (scale > 1.0f) {
                    scale = 1.0f;
                    growDuration = 0.0f;
                }
                SetScale({ scale, scale, scale, 0.0f }, true);
            }
            break;
        case kState_Ready:
            SetTargetState(kState_Active);
            break;
        default:
            break;
        }
    }
    return ScriptedEntity::Update(dt);
}

// @func 0x001936E8 SystemCrackerDrone::PostUpdate
bool SystemCrackerDrone::PostUpdate(float dt)
{
    enum : int { kState_Active = 2, kState_Ready = 3, kState_Expired = 4, kState_Gone = 6, kState_Finished = 7,
                 kState_Dead = 8 };
    constexpr uint32_t kHud_Race = ape::NameHash("ScoreMenu");
    constexpr uint32_t kScript_Active = ape::NameHash("Impact");
    constexpr uint32_t kScript_Destroy = ape::NameHash("Destroy");
    constexpr uint32_t kAiCommand_Rank = 0x001FF464u;    // racer AI: update the race ranking
    constexpr float kAppearDelay = 0.1f;

    if (!ScriptedEntity::PostUpdate(dt))
        return false;
    if (levels::ai::HudObjectPausesAI(hud::Find(kHud_Race))) {
        pausedTime += dt;
        return true;
    }
    const auto showAll = [this](bool on) { SetVisible(on, true, true, true); };
    const auto stopUpdating = [&]() {
        flags2 |= kEnt2_NoUpdate;
        showAll(false);
    };

    switch (GetTargetState()) {
    case kState_Ready:
        SetTargetState(kState_Active);
        return true;
    case kState_Expired:
        SetTargetState(kState_Ready);
        return true;
    case kState_Finished:
        return false;
    case kState_Dead:
        if (health <= 0.0f) {
            if (object) {
                transform = object->GetLocal();
                objectRestoreTransform = transform;
            }
            SetTargetState(kState_Gone);
            if (listener)
                static_cast<levels::ai::AIController*>(listener)->OnScriptCommand(kAiCommand_Rank, 0, 0, 0.0f);
        }
        return true;
    case kState_Gone: {
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript());
        if (script && script->FindScriptState(kScript_Destroy) && !script->IsFinished(false))
            showAll(false);
        else
            SetTargetState(kState_Finished);
        return true;
    }
    case kState_Active:
        break;
    default:
        return true;
    }

    // State 2.
    const float timeInState = TimeInState(0);
    if (health > 0.0f) {
        if (parent && timeInState < kAppearDelay)
            showAll(false);
        else if (timeInState > kAppearDelay && timeInState - dt <= kAppearDelay)
            showAll(true);
        // Fell well below where it was placed: it dies.
        if (transform.translation.y - objectRestoreTransform.translation.y < -50.0f && timeInState > 1.0f)
            Damage(maxHealth, g_game->players[0].character, 0);
    }
    const bool hasBody = rigidBody != nullptr;
    if (hasBody && transform.translation.y < -200.0f && timeInState > 4.0f) {
        stopUpdating();
        return true;
    }
    if (GameCamera* camera = MainGameCamera()) {
        if (transform.translation.y - camera->transform.translation.y > 1.0f && timeInState > 4.0f && !parent) {
            stopUpdating();
            return true;
        }
    }
    // Only targets near the minigame's height keep their body in the world.
    const bool outOfPlay = std::fabs(MinigameField174() - transform.translation.y) > 15.0f;
    if (hasBody && outOfPlay && !(flags & kEnt_80)) {
        SetFlag80(true, -1);
        showAll(false);
    } else if (hasBody && !outOfPlay && (flags & kEnt_80)) {
        SetFlag80(false, -1);
        showAll(true);
    }

    if (activeScriptPending) {
        if (animScript)
            animScript->SetState(kScript_Active);
        activeScriptPending = false;
    }
    aliveTime += dt;
    const float lifetime = static_cast<const SystemCrackerDroneDef*>(def)->field_C0;
    if (lifetime >= 0.0f && aliveTime >= lifetime) {
        SetTargetState(kState_Expired);
        return true;
    }
    if (!rigidBody)
        return true;
    bool turretBlocked = false;
    bool shielded = false;
    for (size_t i = 0; i < children.Count(); ++i) {
        if (const TargetStackInfo* info = children[i]->stackInfo) {
            turretBlocked |= info->field_34;
            shielded |= info->shieldsParent;
        }
    }
    PlaceOnStack();
    if (!turretBlocked)
        UpdateTurret();
    if (shielded) {
        health = std::max(maxHealth, 0.0f);
        flashing = false;
    }
    return true;
}

// @func 0x0019521C SystemCrackerDrone::FarthestPoint
ape::Vec3 SystemCrackerDrone::FarthestPoint(const SystemCrackerDrone* target, const ape::Vec3& origin, const ape::Vec3& start)
{
    ape::Vec3 farthest = start;
    float best = Distance3(start, origin);
    const float own = Distance3(target->transform.translation, origin);
    if (best < own) {
        farthest = target->transform.translation;
        best = own;
    }
    for (size_t i = 0; i < target->children.Count(); ++i) {
        const ape::Vec3 point = FarthestPoint(target->children[i], origin, farthest);
        const float distance = Distance3(point, origin);
        if (distance > best) {
            farthest = point;
            best = distance;
        }
    }
    return farthest;
}

// @func 0x00197430 SystemCrackerDrone::CollidesWith
bool SystemCrackerDrone::CollidesWith(const Entity* other)
{
    // NOTE: the names of the two definitions are unknown (the second is the
    // wind module's resource B).
    constexpr uint32_t kDef_SpawnGuest = ape::NameHash("EnemyGeneratorB");
    constexpr uint32_t kDef_HealthDynamic = ape::NameHash("HealthDynamic");
    constexpr uint32_t kType_StackableTarget = 0x200;   // type bit 9
    constexpr float kSpawnReach = 2.0f;        // the guest is near the spawn point
    constexpr float kSettleTime = 1.0f;        // seconds in state 0 after which it collides again
    constexpr float kSpawnLeaveDistance = 6.0f;
    constexpr uint32_t kPassFrames = 5;

    const uint32_t otherDef = other->def ? other->def->nameHash : 0;
    if (otherDef == kDef_SpawnGuest) {
        const ape::Vec3& spawn = objectRestoreTransform.translation;
        if (Distance3(spawn, other->transform.translation) > kSpawnReach)
            return true;
        if (TimeInState(0) >= kSettleTime && field_1B4 == 0)
            return true;
        // Still near its spawn point (measured in the ground plane): let the
        // guest through for a few more frames.
        const float dx = spawn.x - transform.translation.x;
        const float dz = spawn.z - transform.translation.z;
        if (std::sqrt(dx * dx + dz * dz) < kSpawnLeaveDistance) {
            field_1B4 = kPassFrames;
            return false;
        }
        return true;
    }
    if (other->typeBits[0] & kType_StackableTarget) {
        if (!field_29D)
            return false;
        const auto* target = static_cast<const SystemCrackerDrone*>(other);
        if (target->stacking || target->field_29E || stacking || field_29E)
            return false;
        const SystemCrackerDrone* otherRoot = target;
        while (otherRoot->parent)
            otherRoot = otherRoot->parent;
        const SystemCrackerDrone* ownRoot = this;
        while (ownRoot->parent)
            ownRoot = ownRoot->parent;
        return otherRoot != ownRoot;
    }
    return otherDef != kDef_HealthDynamic;
}

void SystemCrackerDrone::TurnHeading(float factor)
{
    constexpr float kTwoPi = 6.283f;
    constexpr float kPi = 3.1415f;
    float target = wantedHeading;
    float heading = field_1E8;
    if (heading > target) {
        if (heading - target > kPi)
            target += kTwoPi;
    } else if (target - heading > kPi) {
        target -= kTwoPi;
    }
    heading = target * factor + heading * (1.0f - factor);
    while (heading > kTwoPi)
        heading -= kTwoPi;
    while (heading < 0.0f)
        heading += kTwoPi;
    field_1E8 = heading;
}

void SystemCrackerDrone::PushAwayFrom(const Entity* other, const ape::Vec3& normal)
{
    constexpr float kMinLength = 0.1f;
    ape::Vec3 away{ Position().x - other->Position().x, Position().y - other->Position().y,
                    Position().z - other->Position().z, 0.0f };
    const float len = std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z);
    if (len > kMinLength) {
        away.x /= len;
        away.y /= len;
        away.z /= len;
    }
    field_240.x += away.x + normal.x;
    field_240.y += away.y + normal.y;
    field_240.z += away.z + normal.z;
    float x = field_240.x, z = field_240.z;
    const float sum = std::sqrt(field_240.x * field_240.x + field_240.y * field_240.y + field_240.z * field_240.z);
    if (sum > kMinLength) {
        x /= sum;
        z /= sum;
    }
    wantedHeading = std::atan2(x, z);
    TurnHeading(field_1F0 * ape::g_measuredFrameTime);
}

// @func 0x00196790 SystemCrackerDrone::OnStep
// @func 0x00197128 SystemCrackerDrone::OnStep (thunk, +0x17C)
void SystemCrackerDrone::OnStep(const void* event)
{
    constexpr uint32_t kType_SystemCrackerShip = 0x100;
    constexpr uint32_t kType_StackableTarget = 0x200;
    constexpr uint32_t kType_Bit22 = 0x00400000;      // NOTE: class of entities a stacking target passes through
    constexpr uint32_t kDef_Slider = 0x9472876Du;     // NOTE: definition name unknown (see SystemCrackerShip::OnStep)
    constexpr uint32_t kDef_Killer = ape::NameHash("PropellerA");  // NOTE: definition name unknown
    constexpr float kBounceAge = 1.0f;                // seconds in state before contacts may bounce
    constexpr float kWallNormalY = 0.1f;
    constexpr float kRacerStepNormalY = 0.9f;         // racing AI only keeps near-flat ground contacts
    constexpr uint8_t kSliderRestitution = 0x4C;

    if (!GetRigidBody())
        return;
    auto* ai = static_cast<levels::ai::AIController*>(listener);
    void* own = GetRigidBody();
    if (!own)
        return;
    ape::Vec3 normal = ContactEventNormal(event);
    void* other = ContactEventBody(event, 0);
    if (other == own) {
        other = ContactEventBody(event, 1);
    } else {
        normal = { -normal.x, -normal.y, -normal.z, 0.0f };
    }
    if (!other)
        return;
    auto* owner = static_cast<Entity*>(RigidBodyOwner(other));

    if (stacking) {
        if (owner) {
            if (owner->typeBits[0] & kType_Bit22)
                return;
            if (owner->typeBits[0] & kType_SystemCrackerShip)
                ContactEventDisable(event);
        }
        if (holder)
            ContactEventDisable(event);
    }
    if (TimeInState(0) < kBounceAge)
        ContactEventSetRestitution(event, 0);

    if (owner) {
        if (owner->typeBits[0] & kType_StackableTarget) {
            if (!field_29D) {
                ContactEventDisable(event);
                return;
            }
            const SystemCrackerDrone* otherRoot = static_cast<const SystemCrackerDrone*>(owner);
            while (otherRoot->parent)
                otherRoot = otherRoot->parent;
            const SystemCrackerDrone* ownRoot = this;
            while (ownRoot->parent)
                ownRoot = ownRoot->parent;
            if (otherRoot == ownRoot) {
                ContactEventDisable(event);
                return;
            }
            PushAwayFrom(owner, normal);
            return;
        }
        const uint32_t defName = owner->def ? owner->def->nameHash : 0;
        if (defName == kDef_Slider) {
            ContactEventSetFriction(event, 0.0f);
            ContactEventSetRestitution(event, kSliderRestitution);
            PushAwayFrom(owner, normal);
        } else if (defName == kDef_Killer) {
            killPending = true;
        }
        return;
    }

    // World geometry.
    bool racing = false;
    if (ai) {
        const auto state = static_cast<uint32_t>(ai->GetState());
        if (state == levels::ai::RacerAI::kRacerState_Race || state == levels::ai::RacerAI::kRacerState_WaitPlayer) {
            racing = true;
            if (normal.y < kRacerStepNormalY)
                ContactEventDisable(event);
        }
    }
    if (normal.y < kWallNormalY && normal.y > -kWallNormalY) {
        const float inv = 1.0f / std::sqrt(normal.x * normal.x + normal.z * normal.z);
        if (!field_1C4) {
            field_1C4 = true;
            field_240 = {};
        }
        field_240.x += normal.x * inv;
        field_240.z += normal.z * inv;
        if (!racing && ai) {
            // The racer AI reflects off the wall on its next steering update.
            auto* racer = static_cast<levels::ai::RacerAI*>(ai);
            racer->racerFlags |= levels::ai::RacerAI::kRacer_Bounce;
            racer->bounceNormal = { field_240.x, field_240.y, field_240.z, racer->bounceNormal.pad };
            float x = field_240.x, z = field_240.z;
            const float len = std::sqrt(field_240.x * field_240.x + field_240.y * field_240.y + field_240.z * field_240.z);
            if (len > kWallNormalY) {
                x /= len;
                z /= len;
            }
            wantedHeading = std::atan2(x, z);
            TurnHeading(field_1F0 * ape::g_measuredFrameTime);
        }
    }
    // Parked targets (no top speed) stick to what they touch.
    if (field_1EC == 0.0f)
        ContactEventSetFriction(event, 1.0f);
}

// @func 0x00195440 SystemCrackerDrone::UpdateDriving
void SystemCrackerDrone::UpdateDriving(float dt)
{
    constexpr float kTwoPi = 6.283f;
    constexpr float kActiveHeight = 15.0f;    // only targets near the minigame's height drive
    constexpr float kCrowdWeight = 0.7f;      // share of the crowd push in the new heading
    constexpr float kLeashPushBack = 1.4f;    // how hard a leashed target is turned back
    constexpr float kForceGain = 2.0f;
    constexpr float kRacerLift = 1.2f;        // racing AI keeps (and boosts) its vertical speed

    if (dt <= 0.0f || field_29E || stacking)
        return;
    auto* minigame = static_cast<gameplay::SystemCrackerGame*>(gameplay::ActiveMinigame());
    if (!minigame)
        return;
    auto nearMinigameHeight = [&] {
        return std::fabs(MinigameField174() - Position().y) <= kActiveHeight;
    };
    if (!nearMinigameHeight())
        return;

    // Crowd steering: the wanted heading leans away from neighbours.
    if (field_1F8) {
        ape::Vec3 push = minigame->crowd.Separation(Position());
        const float pushSq = push.x * push.x + push.y * push.y + push.z * push.z;
        if (pushSq > 1e-5f) {
            const float inv = 1.0f / std::sqrt(pushSq);
            const float x = std::sin(wantedHeading) * (1.0f - kCrowdWeight) + push.x * inv * kCrowdWeight;
            const float y = push.y * inv * kCrowdWeight;
            const float z = std::cos(wantedHeading) * (1.0f - kCrowdWeight) + push.z * inv * kCrowdWeight;
            const float len = std::sqrt(x * x + y * y + z * z);
            if (len > 0.001f)
                wantedHeading = std::atan2(x / len, z / len);
        }
    }

    // Turn the heading toward the wanted one the short way round, by
    // field_1F0 of the gap per update, kept in [0, 2pi].
    TurnHeading(ape::EasePerFrame(field_1F0));
    const float heading = field_1E8;

    const float sinH = std::sin(heading);
    const float cosH = std::cos(heading);
    const float speed = field_1EC * throttle;
    ape::Vec3 desired{ sinH * speed, 0.0f, cosH * speed, 0.0f };

    // A racer driven by its AI along the track may climb; others stay level.
    const auto* ai = static_cast<const levels::ai::AIController*>(listener);
    const bool racing = ai && static_cast<uint32_t>(ai->GetState()) == levels::ai::RacerAI::kRacerState_Race;

    if (!rigidBody)
        return;
    ape::Vec3 velocity{};
    if (RigidBodyInWorld(rigidBody)) {
        velocity = RigidBodyLinearVelocity(rigidBody);
        velocity.y = racing ? velocity.y * kRacerLift : 0.0f;
    }

    if (field_1C4) {
        field_1C4 = false;
        const float inv = 1.0f / std::sqrt(field_240.x * field_240.x + field_240.y * field_240.y + field_240.z * field_240.z);
        field_240.x *= inv;
        field_240.y *= inv;
        field_240.z *= inv;
    }

    // A stacked target rides its holder's object instead of driving.
    if (stackObject) {
        if (!placedByHolder && !parent) {
            stackObject->m_root->UpdateWorld(false, true);
            RigidBodySetTransform(rigidBody, stackObject->GetWorld());
            RigidBodySetLinearVelocity(rigidBody, ape::Vec3{});
            RigidBodySetGravityFactor(rigidBody, 0.0f);
        }
        if (parent && stackInfo) {
            float spin = turretHeadingOffset + dt * stackInfo->spinRate;
            if (spin < 0.0f)
                spin += kTwoPi;
            if (spin > kTwoPi)
                spin -= kTwoPi;
            turretHeadingOffset = spin;
        }
        placedByHolder = false;
        return;
    }

    ape::Vec3 force;
    if (throttle > 0.001f) {
        // Leashed to the spawn point: once the stack's farthest point is
        // beyond field_210, the part of the drive leading further out is
        // taken back (and a bit more).
        if (field_210 > 0.0f) {
            const ape::Vec3& spawn = objectRestoreTransform.translation;
            const ape::Vec3 far = FarthestPoint(this, spawn, spawn);
            ape::Vec3 out{ far.x - spawn.x, far.y - spawn.y, far.z - spawn.z, 0.0f };
            const float len = std::sqrt(out.x * out.x + out.y * out.y + out.z * out.z);
            if (len > field_210) {
                out.x /= len;
                out.y /= len;
                out.z /= len;
                const float along = out.x * desired.x + out.y * desired.y + out.z * desired.z;
                if (along > 0.0f) {
                    desired.x -= kLeashPushBack * out.x * along;
                    desired.y -= kLeashPushBack * out.y * along;
                    desired.z -= kLeashPushBack * out.z * along;
                }
            }
        }
        force = { (desired.x - velocity.x * field_21C) * kForceGain,
                  (desired.y - velocity.y * field_21C) * kForceGain,
                  (desired.z - velocity.z * field_21C) * kForceGain, 0.0f };
    } else {
        // No throttle: brake.
        force = { -velocity.x * field_21C * kForceGain, -velocity.y * field_21C * kForceGain,
                  -velocity.z * field_21C * kForceGain, 0.0f };
    }
    if (!racing)
        force.y = 0.0f;
    RigidBodyActivate(rigidBody);
    RigidBodyApplyForce(rigidBody, dt, force);

    if (field_1F8 && nearMinigameHeight())
        minigame->crowd.Add(Position());   // NOTE: the console also passes the facing (sinH, 0, cosH), which Add ignores
    RigidBodySetGravityFactor(rigidBody, field_220);
}

// @func 0x00192F00 SystemCrackerDrone::Damage
bool SystemCrackerDrone::Damage(float amount, Entity* source, uint32_t type)
{
    if (amount <= 0.0f)
        return true;
    for (size_t i = 0; i < children.Count(); ++i) {
        const TargetStackInfo* info = children[i]->stackInfo;
        if (info && info->shieldsParent)
            return health > 0.0f;
    }
    if (health <= 0.0f)
        return false;
    ScriptedEntity::Damage(amount, source, type);
    if (health <= 0.0f) {
        const ape::Matrix34 placed = object->GetLocal();
        ReleaseBody(nullptr);
        rigidBody = nullptr;
        flags |= 0x1000;   // NOTE: meaning of flag bit 12 unknown
        SetTransform(placed);
        objectRestoreTransform = placed;
        SetTargetState(8);
    }
    return health > 0.0f;
}

// @func 0x00197150 SystemCrackerDrone::HandleMessage
void SystemCrackerDrone::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_KillOrder && msg.argument == kKillOrder_All && !IgnoresKillOrder(this))
        Damage(maxHealth, nullptr, 0);
}

// @func 0x00194160 SystemCrackerDrone::SetTransform
void SystemCrackerDrone::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (rigidBody)
        MoveBody(rigidBody, m);
    else if (listener)
        static_cast<levels::ai::AIController*>(listener)->SetTransform(m);
}

// @func 0x00193270 SystemCrackerDrone::CanInteractWith
bool SystemCrackerDrone::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (GetTargetState() != 2 && GetTargetState() < 8)
        return false;
    return CanBePickedUp(other, kind, Def()->damage, refusedPartner, priority);
}

// @func 0x00192370 SystemCrackerDrone::SetVelocity
void SystemCrackerDrone::SetVelocity(const ape::Vec3& velocity) { SetBodyVelocity(rigidBody, velocity); }

// @func 0x00192464 SystemCrackerDrone::GetVelocity
ape::Vec3 SystemCrackerDrone::GetVelocity() { return BodyVelocity(); }

// @func 0x001931C0 SystemCrackerDrone::GetAimPoint
ape::Vec3 SystemCrackerDrone::GetAimPoint() { return BodyMassCenter(); }

// @func 0x001925B0 SystemCrackerDrone::CanBeDamaged
bool SystemCrackerDrone::CanBeDamaged() const { return Def()->damage.CanHurt(); }

// @func 0x00192610 SystemCrackerDrone::OnHitCategory0
void SystemCrackerDrone::OnHitCategory0(EntityHitRecord& hit) { HitCollision(Def()->damage, hit); }

// @func 0x00192750 SystemCrackerDrone::OnHitCategory1
void SystemCrackerDrone::OnHitCategory1(EntityHitRecord& hit) { HitImpact(Def()->damage, hit); }

// @func 0x001929D0 SystemCrackerDrone::OnHitCategory2
// Unlike the props, only positive blast damage is applied.
void SystemCrackerDrone::OnHitCategory2(EntityHitRecord& hit) { HitBlast(Def()->damage, hit, true); }

// @func 0x00192C50 SystemCrackerDrone::OnHitCategory3
void SystemCrackerDrone::OnHitCategory3(EntityHitRecord& hit) { HitEnvironment(Def()->damage, hit); }

// @func 0x00192E40 SystemCrackerDrone::OnHitCategory4
void SystemCrackerDrone::OnHitCategory4(EntityHitRecord& hit) { HitProjectile(Def()->damage, hit, kType_Projectile); }

// @func 0x001931B4 SystemCrackerDrone::ProjectileDamageScale
float SystemCrackerDrone::ProjectileDamageScale() const { return Def()->damage.projectileScale; }

// -- SystemCrackerShip (vtable 0x00B14B98; damage block at definition +0xC4) ----------------

// @func 0x00184830 SystemCrackerShip::Release
bool SystemCrackerShip::Release(bool kill)
{
    if (kill) {
        SetTargetState(6);
        ReleaseBody(bodyAction);
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x0017DB34 SystemCrackerShip::SetTargetState
void SystemCrackerShip::SetTargetState(int state)
{
    GetTargetState97();
    EntitySetState(this, 0, state);
    stateHistory[historyIndex] = uint8_t(state);
    OnTargetStateChanged();
}

// @func 0x00188388 SystemCrackerShip::OnTargetStateChanged
// Entry work of the figure's states: 1 builds the body, 4 starts play (and
// moves on to 3), 3 puts the follow points back on their anchors, 2 and 7
// stop the body, 200 picks a random push direction and hides the figure.
void SystemCrackerShip::OnTargetStateChanged()
{
    enum : int {
        kState_Spawn = 1, kState_Follow = 2, kState_Play = 3, kState_Start = 4, kState_Intro = 7,
        kState_Appear = 200,
    };
    constexpr float kAppearTime = 0.4f;
    static const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};   // console global 0x01164B40

    switch (GetTargetState()) {
    case kState_Spawn:
        field_6A4 = false;
        historyIndex = 0;
        MinigameFlagFigureHit();
        if (!rigidBody)
            CreateFigureBody();
        break;
    case kState_Start:
        StartPlay();
        break;
    case kState_Play:
        ResetFollowPoints();
        break;
    case kState_Follow:
        if (rigidBody) {
            RigidBodyActivate(rigidBody);
            RigidBodySetLinearVelocity(rigidBody, kZero);
        }
        break;
    case kState_Intro:
        if (rigidBody) {
            RigidBodyActivate(rigidBody);
            RigidBodySetLinearVelocity(rigidBody, kZero);
            introStart = transform.translation;
        }
        introTime = 0.0f;
        break;
    case kState_Appear: {
        // teleportTarget doubles as the push direction (see Push).
        const float angle = ape::RandomUnit(ape::g_gameRandom) * 6.2831855f;
        teleportTarget.x = ape::FastCos(angle);
        teleportTarget.y = 0.0f;
        teleportTarget.z = ape::FastSin(angle);
        SetVisible(false, true, false, true);
        appearTime = kAppearTime;
        break;
    }
    default:
        break;
    }
}

// State 1: the figure's capsule body (see SystemCrackerShipFigureCreateBody) in
// its own collision group, owned by this entity (contacts and entity events
// come here), placed one unit above where the world object stands, at rest,
// in the world; the skin's shots ignore the group. field_1A0 becomes the
// figure's extent (1.5, 7, 1.5).
void SystemCrackerShip::CreateFigureBody()
{
    constexpr uint32_t kBodyOwnerTypeKey = ape::NameHash("OwnerType");
    constexpr uint32_t kBodyOwnerPtrKey = ape::NameHash("OwnerPtr");
    constexpr uint32_t kBodyOwner_Entity = ape::NameHash("Entity");
    constexpr uint32_t kFigureLayer = 8;
    static const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};

    field_1A0 = {1.5f, 7.0f, 1.5f, 0.0f};
    if (collisionGroup == 0 || collisionGroup == ~0u)
        collisionGroup = PhysicsWorldNewCollisionGroup();
    rigidBody = SystemCrackerShipFigureCreateBody(physics::CalcFilterInfo(kFigureLayer, collisionGroup, 0, 0),
                                            bodyGravityFactor, GetDebugName());
    RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
    RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
    RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
    RigidBodyAddEntityListener(rigidBody, static_cast<EntityInterface180*>(this));

    // Lift the figure a unit off where it was placed.
    ape::Matrix34 frame = object->GetWorld();
    frame.translation.y += 1.0f;
    object->SetPosition(frame.translation);
    SetRestoreTransform(frame);
    SetTransform(frame);
    SetRestoreTransform(object->GetWorld());

    RigidBodySetTransform(rigidBody, objectRestoreTransform);
    RigidBodySetLinearVelocity(rigidBody, kZero);
    RigidBodySetAngularVelocity(rigidBody, kZero);
    RigidBodyAddToWorld(rigidBody, ~0u);
    if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this)))
        weapon->ownerGroup = collisionGroup;
}

// State 3: every follow point starts at rest on its anchor (in the figure's
// frame), and the tail on the model part.
void SystemCrackerShip::ResetFollowPoints()
{
    for (FollowPoint& point : followPoints) {
        ape::Matrix34TransformPoint(point.anchor, point.offset, transform);
        point.rest = point.anchor;
        point.position = point.anchor;
        point.velocity = {0.0f, 0.0f, 0.0f, 0.0f};
        point.force = {0.0f, 0.0f, 0.0f, 0.0f};
    }
    SnapTailToModelPart();
}

// The tail at rest on its anchor on the model part (nothing without one).
void SystemCrackerShip::SnapTailToModelPart()
{
    if (!model || !model->GetFirstChild())
        return;
    ape::world::ApeObj* part = FindModelPart();
    if (!part)
        return;
    ape::Matrix34TransformPoint(followTail.anchor, followTail.offset, part->GetWorld());
    followTail.rest = followTail.anchor;
    followTail.position = followTail.anchor;
    followTail.velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    followTail.force = {0.0f, 0.0f, 0.0f, 0.0f};
}

// State 4: the figure finds its player slot (with two local players the
// other player's character becomes the health source), plays the slot's
// start state once, fills that player's power meter (and both HUD bars),
// puts the body back at the placement and sets up the follow springs: the
// root on the figure (stiff, height only), four feet at (+-1, 0, +-1) and
// the tail on the model part. Then play (state 3); the beam starts at the
// figure.
void SystemCrackerShip::StartPlay()
{
    constexpr uint32_t kScript_StartPlayer1 = 0x063Fu;     // NOTE: small ids, names unknown
    constexpr uint32_t kScript_StartPlayer2 = 0x065Eu;
    constexpr uint32_t kScript_StartSingle = ape::NameHash("SinglePlayer");
    constexpr float kStiffness = 200.0f;
    constexpr float kRootDamping = 10.0f;
    constexpr float kFootDamping = 5.0f;

    field_6A4 = false;
    historyIndex = 0;
    MinigameFlagFigureHit();

    if (rigidBody) {
        const int players = g_game->localPlayerCount;
        int slot = 0;
        for (int i = 0; i < players; ++i) {
            if (g_game->players[i].character != this)
                continue;
            slot = i;
            healthMode = i;
            if (players == 2)
                healthSource = static_cast<ScriptedEntity*>(g_game->players[1 - i].character);
            if (!startScriptPlayed) {
                auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript());
                if (players != 2)
                    script->SetStateAndUpdate(kScript_StartSingle);
                else
                    script->SetStateAndUpdate(i == 0 ? kScript_StartPlayer1 : kScript_StartPlayer2);
                startScriptPlayed = true;
            }
        }
        GamePlayer& player = g_game->players[slot];
        player.HoldMeter(player.meterMax);
        hud::SetMeterBSecondFill(1.0f);

        SetTransform(objectRestoreTransform);
        RigidBodySetTransform(rigidBody, objectRestoreTransform);

        FollowPoint& root = followPoints[0];
        root.offset = {0.0f, 0.0f, 0.0f, 0.0f};
        root.stiffness = kStiffness;
        root.damping = kRootDamping;
        root.mass = 1.0f;
        root.flat = 1;
        for (int x = 0; x < 2; ++x) {
            for (int z = 0; z < 2; ++z) {
                FollowPoint& foot = followPoints[1 + x * 2 + z];
                foot.offset = {float(x * 2 - 1), 0.0f, float(z * 2 - 1), 0.0f};
                foot.stiffness = kStiffness;
                foot.damping = kFootDamping;
                foot.mass = 1.0f;
            }
        }
        if (model && model->GetFirstChild() && FindModelPart()) {
            followTail.offset = {0.0f, 0.0f, 0.0f, 0.0f};
            followTail.stiffness = kStiffness;
            followTail.damping = kRootDamping;
            followTail.mass = 1.0f;
        }
        // The anchors are placed by state 3's ResetFollowPoints.
    }
    SetTargetState(3);
    beamPosition = transform.translation;
}

// @func 0x00184934 SystemCrackerShip::SetFlag80
void SystemCrackerShip::SetFlag80(bool on, int part)
{
    Entity::SetFlag80(on, part);
    ToggleBodyInWorld(rigidBody, bodyAction, on, !on && GetTargetState() == 3);
}

// @func 0x00184C08 SystemCrackerShip::GetRenderId
uint32_t SystemCrackerShip::GetRenderId() { return BodyCollisionGroup(this, collisionGroup); }

// @func 0x001882B8 SystemCrackerShip::GetTargetState
int SystemCrackerShip::GetTargetState() { return EntityGetState(this, 0); }

// @func 0x0018CDDC SystemCrackerShip::GetTargetState97
int SystemCrackerShip::GetTargetState97() { return GetTargetState(); }

// @func 0x00185B04 SystemCrackerShip::InteractionOffer
uint32_t SystemCrackerShip::InteractionOffer(int kind, Entity* /*other*/) { return Def()->targetingFlags[kind]; }

// @func 0x00185AEC SystemCrackerShip::InteractionNeeds
uint32_t SystemCrackerShip::InteractionNeeds(int kind, Entity* /*other*/) { return Def()->targetingFlags[kind]; }

// @func 0x00185C9C SystemCrackerShip::FindModelPart
ape::world::ApeObj* SystemCrackerShip::FindModelPart() const
{
    if (!modelName)
        return nullptr;
    for (ape::world::ApeObj* child = model->GetFirstChild(); child; child = child->GetNextSibling()) {
        if (child->GetDef()->GetAnimHash() == modelName)
            return child;
    }
    return nullptr;
}

// @func 0x0018CE38 SystemCrackerShip::OnStep
// @func 0x0018D1A0 SystemCrackerShip::OnStep (thunk, +0x17C)
void SystemCrackerShip::OnStep(const void* event)
{
    constexpr uint32_t kDef_Slider = 0x9472876Du;   // NOTE: definition name unknown
    constexpr float kWallNormalY = 0.1f;
    void* own = GetRigidBody();
    if (!own)
        return;
    ape::Vec3 normal = ContactEventNormal(event);
    void* other = ContactEventBody(event, 0);
    if (other == own) {
        other = ContactEventBody(event, 1);
    } else {
        normal = { -normal.x, -normal.y, -normal.z, 0.0f };
    }
    if (!other)
        return;
    auto* owner = static_cast<Entity*>(RigidBodyOwner(other));
    if (!owner) {
        if (normal.y < kWallNormalY && normal.y > -kWallNormalY) {
            const float inv = 1.0f / std::sqrt(normal.z * normal.z + normal.x * normal.x);
            wallPush = { wallPush.x + normal.x * inv, wallPush.y, wallPush.z + normal.z * inv, wallPush.pad };
            ContactEventSetFriction(event, 0.0f);
        }
        return;
    }
    const bool scripted = (owner->typeBits[0] & 0x2) != 0;
    if (scripted && static_cast<ScriptedEntity*>(owner)->IsDead())
        return;
    if (owner->typeBits[0] & 0x2000)
        return;
    if (owner->def && owner->def->nameHash == kDef_Slider) {
        ContactEventSetFriction(event, 0.0f);
        ContactEventSetRestitution(event, 0x80);
    }
    if (!(owner->typeBits[0] & 0x200))
        return;
    if (held && owner == held) {
        ContactEventDisable(event);
        return;
    }
    for (int32_t i = 0; i < field_68C.size; ++i)
        if (field_68C.data[i] == owner)
            return;
    field_68C.PushBack(owner);
}

// @func 0x00188040 SystemCrackerShip::SetTransform
void SystemCrackerShip::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (rigidBody)
        MoveBody(rigidBody, m);
}

// @func 0x00185B28 SystemCrackerShip::CanInteractWith
bool SystemCrackerShip::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (GetTargetState() != 3 && GetTargetState() < 11)
        return false;
    return CanBePickedUp(other, kind, Def()->damage, refusedPartner, priority);
}

// @func 0x00184A80 SystemCrackerShip::SetVelocity
void SystemCrackerShip::SetVelocity(const ape::Vec3& velocity) { SetBodyVelocity(rigidBody, velocity); }

// @func 0x00184B74 SystemCrackerShip::GetVelocity
ape::Vec3 SystemCrackerShip::GetVelocity() { return BodyVelocity(); }

// @func 0x00185AC8 SystemCrackerShip::GetAimPoint
// The figure reports its own position, not the body's.
ape::Vec3 SystemCrackerShip::GetAimPoint() { return Position(); }

// @func 0x00184CC0 SystemCrackerShip::CanBeDamaged
bool SystemCrackerShip::CanBeDamaged() const { return Def()->damage.CanHurt(); }

// @func 0x00184D20 SystemCrackerShip::OnHitCategory0
void SystemCrackerShip::OnHitCategory0(EntityHitRecord& hit) { HitCollision(Def()->damage, hit); }

// @func 0x001850F0 SystemCrackerShip::OnHitCategory2
void SystemCrackerShip::OnHitCategory2(EntityHitRecord& hit) { HitBlast(Def()->damage, hit, false); }

// @func 0x00184E60 SystemCrackerShip::OnHitCategory1
void SystemCrackerShip::OnHitCategory1(EntityHitRecord& hit)
{
    if (impactCooldown > 0.0f)
        return;
    impactCooldown = 0.25f;
    propdamage::Impact(*this, rigidBody, Def()->damage, hit);
}

// @func 0x00185370 SystemCrackerShip::OnHitCategory3
// Hits with damage bits push with a fixed strength and use their own damage type.
void SystemCrackerShip::OnHitCategory3(EntityHitRecord& hit)
{
    constexpr uint32_t kType_EnvironmentBits = ape::NameHash("Laser");
    if (environmentCooldown > 0.0f)
        return;
    environmentCooldown = 0.25f;
    if (!ReceiveHit(hit))
        return;
    if (hit.damageBits != 0)
        hit.data.knock.knockback = 20.0f;
    const PropDamageSettings& settings = Def()->damage;
    if (IsPushable(rigidBody) && hit.data.knock.knockback != 0.0f && settings.environmentPush != 0.0f)
        RigidBodyApplyImpulse(rigidBody, Scaled(hit.vec10, hit.data.knock.knockback * settings.environmentPush));
    if (settings.environmentScale > 0.0f)
        propdamage::SetFatal(hit, Damage(hit.data.knock.amount * settings.environmentScale, hit.source,
                                         hit.damageBits != 0 ? kType_EnvironmentBits : kType_Environment));
}

// @func 0x001856B0 SystemCrackerShip::OnHitCategory4
// The figure ignores its own projectiles and those of type-8 sources.
void SystemCrackerShip::OnHitCategory4(EntityHitRecord& hit)
{
    Entity* source = hit.source;
    if (source == this || (source && (source->typeBits[0] & kType_IgnoredByFigures)))
        return;
    HitProjectile(Def()->damage, hit, kType_Projectile);
}

// @func 0x00185ABC SystemCrackerShip::ProjectileDamageScale
float SystemCrackerShip::ProjectileDamageScale() const { return Def()->damage.projectileScale; }

// -- CompoundEntity (vtable 0x00B14730; damage block at definition +0xC4) -------------

const PropDamageSettings& CompoundEntity::DamageSettings() const
{
    return static_cast<const CompoundEntityDef*>(def)->damage;
}

// @func 0x0016EF50 CompoundEntity::Release
bool CompoundEntity::Release(bool kill)
{
    if (kill) {
        SetPropState(9, 0);
        ReleaseBody(bodyAction);
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x0016BC0C CompoundEntity::SetPropState
void CompoundEntity::SetPropState(int32_t state, uint32_t arg)
{
    (void)arg;
    if (state == propState)
        return;
    if (state == 6) {
        field_30C = 0;
        field_310 = 0;
        if (rigidBody && !RigidBodyInWorld(rigidBody) && !(flags & kEnt_80)) {
            RigidBodyAddToWorld(rigidBody, ~0u);
            RigidBodyClearHalfA6(rigidBody);
            if (bodyAction)
                PhysicsAddAction(bodyAction);
        }
        stateTime = playTime = field_198 = 0.0f;
        classBits |= 1;
    } else if (state == 4) {
        // NOTE: the console also calls slot 15 here and ignores the result.
        if (rigidBody && RigidBodyInWorld(rigidBody)) {
            touchingBodies.size = 0;
            contactCounts.size = 0;
            RigidBodyRemoveFromWorld(rigidBody);
        }
    } else if (state == 3) {
        GameCamera* camera = MainGameCamera();
        camera::CameraMode* mode = camera && camera->modeCount ? camera->modes[camera->modeCount - 1] : nullptr;
        if (mode && mode->GetType() == camera::kCamMode_Shooter) {
            auto* shooter = static_cast<camera::ShooterCameraMode*>(mode);
            shooter->rewindStop = shooter->spline->FindClosestParam(Position(), nullptr, nullptr);
            shooter->rewinding = true;
            MinigameTrackRewound();
        }
    }
    propState = state;
}

namespace {
// Health within 0..maxHealth (as ScriptedEntity::AddHealth keeps it).
float ClampHealth(float value, float maxHealth)
{
    const float capped = std::min(value, maxHealth);
    return capped > 0.0f ? capped : 0.0f;
}
} // namespace

// @func 0x0016F350 CompoundEntity::AddHealth
void CompoundEntity::AddHealth(float amount)
{
    if (playerIndex != 1) {
        health = ClampHealth(health + amount, maxHealth);
        return;
    }
    if (IsSinglePlayerMode())
        return;
    auto* lead = static_cast<ScriptedEntity*>(PlayerEntity(1 - playerIndex));
    if (!lead)
        return;
    lead->AddHealth(amount);
    health = ClampHealth(lead->health, maxHealth);
}

// @func 0x001857A0 SystemCrackerShip::Damage
bool SystemCrackerShip::Damage(float amount, Entity* source, uint32_t type)
{
    constexpr int kState_Destroyed = 11;
    constexpr uint32_t kVar_LastAttackerDef = ape::NameHash("entityType");
    if (GetTargetState() == kState_Destroyed)
        return false;
    if (amount <= 0.0f || GetTargetState() == 2)
        return true;
    if (source && (source->typeBits[0] & kType_IgnoredByFigures))
        return true;
    if (source && (source->typeBits[0] & 0x2000)) {
        Entity* owner = static_cast<PhysicalEntity*>(source)->owner;
        if (owner && (owner->typeBits[0] & kType_IgnoredByFigures))
            return true;
    }
    // The script learns which definition the attacker was built from.
    ape::ApeAnimScriptVar* var = animScript ? animScript->FindVar(kVar_LastAttackerDef) : nullptr;
    if (var && var->GetType() == ape::AnimScriptVarType::Int && source && (source->flags & kEnt_Alive))
        static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(int32_t(source->def ? source->def->nameHash : 0));

    auto* lead = static_cast<ScriptedEntity*>(PlayerEntity(0));
    if (lead && lead != this)
        health = ClampHealth(lead->health, maxHealth);
    if (health > 0.0f) {
        ScriptedEntity::Damage(amount, source, type);
        combo = 0;
        if (health == 0.0f)
            SetTargetState(kState_Destroyed);
    }
    if (lead && lead != this)
        lead->health = ClampHealth(health, lead->maxHealth);
    return health > 0.0f;
}

// @func 0x0018E0C0 SystemCrackerShip::HandleMessage
void SystemCrackerShip::HandleMessage(const EntityMessage& msg)
{
    constexpr uint32_t kMsg_Teleport = ape::NameHash("teleport");
    constexpr uint32_t kMsg_TeleportComplete = ape::NameHash("TeleportComplete");
    constexpr uint32_t kMsg_Killed = ape::NameHash("EntityDeath");
    constexpr uint32_t kMsg_D88EEAE2 = 0xD88EEAE2u;
    constexpr uint32_t kMsg_394E70AC = 0x394E70ACu;
    constexpr uint32_t kComp_Scoring = 0x28;
    Entity* sender = MessageSenderEntity(msg);
    switch (msg.id) {
    case kMsg_Teleport:
        if (sender) {
            teleportTarget = sender->Position();
            SetTargetState(2);
        }
        break;
    case kMsg_TeleportComplete:
        SetTargetState(3);
        break;
    case kMsg_KillOrder:
        if (msg.argument == kKillOrder_All)
            SetTargetState(7);
        break;
    case kMsg_Killed: {
        if (!sender || !(sender->typeBits[0] & 0x2))
            break;
        // Something this figure fired counts as the figure.
        Entity* killer = AttackTargetOf(sender);
        if (killer && killer != this && (killer->typeBits[0] & 0x2000) &&
            static_cast<PhysicalEntity*>(killer)->owner == this)
            killer = this;
        if (killer != this && (sender->typeBits[0] & 0x2000) && static_cast<PhysicalEntity*>(sender)->owner == this)
            lastThrown = sender;
        if (killer != this && !(killer && killer == lastThrown))
            break;
        ++combo;
        EntityComponent* scoring = sender->GetComponent(kComp_Scoring);
        if (!scoring || ScoringPaid(scoring))
            break;
        const int points = int(ScoringValue(scoring));
        if (auto* lead = static_cast<SystemCrackerShip*>(PlayerEntity(0)))
            lead->comboScore += points * int(combo / 10) + points;
        ScoringAward(scoring, points, int(combo / 10) + 1);
        ScoringSetPaid(scoring);
        break;
    }
    case kMsg_D88EEAE2:
        field_6A4 = true;
        break;
    case kMsg_394E70AC:
        field_6A4 = false;
        break;
    default:
        break;
    }
}

// @func 0x0018E8E8 SystemCrackerShip::AddHealth
void SystemCrackerShip::AddHealth(float amount)
{
    if (healthMode != 1) {
        health = ClampHealth(health + amount, maxHealth);
        return;
    }
    if (!healthSource)
        return;
    healthSource->AddHealth(amount);
    health = ClampHealth(healthSource->health, maxHealth);
}

// @func 0x00170418 CompoundEntity::Damage
bool CompoundEntity::Damage(float amount, Entity* source, uint32_t type)
{
    if (amount <= 0.0f)
        return true;
    const uint32_t oldFlags = buffFlags;
    killCount = 0;
    buffFlags |= 0x4000000;
    if (source && (source->typeBits[0] & 0x400))
        return true;
    if (oldFlags & 0x2000000)
        return health > 0.0f;

    auto* lead = static_cast<ScriptedEntity*>(PlayerEntity(0));
    if (lead && lead != this)
        health = ClampHealth(lead->health, maxHealth);
    if (health >= 0.0f) {
        ScriptedEntity::Damage(amount, source, type);
        if (health == 0.0f) {
            SetPropState(12, 0);
            gameplay::Minigame* minigame = gameplay::ActiveMinigame();
            if (minigame && (minigame->flags1C & 0x20))
                minigame->field_105 = 0;
        }
    }
    if (lead && lead != this)
        lead->health = ClampHealth(health, lead->maxHealth);
    return health > 0.0f;
}

Entity* CompoundEntity::s_target = nullptr;

// @func 0x00175A20 CompoundEntity::UpdateFade
void CompoundEntity::UpdateFade()
{
    Entity::UpdateFade();
    bool on = flashing;
    if (!on)
        flashTime = 0.0f;
    else if (std::cos(flashTime * 3.1415f * 2.0f * 2.0f) < 0.0f)
        on = false;
    if (health > 0.0f && on && propState != 3 && (flags & kEnt_Visible)) {
        EntityApplyFade(this, flashFade, false);
        flashVisible = (flags & kEnt_Visible) != 0;
        SetVisible(false, true, true, false);
    }
}

// @func 0x00175758 CompoundEntity::HandleMessage
void CompoundEntity::HandleMessage(const EntityMessage& msg)
{
    constexpr uint32_t kMsg_Killed = ape::NameHash("EntityDeath");
    constexpr uint32_t kMsg_Removed = ape::NameHash("OnPickup");  // NOTE: name unknown; does not count as a kill
    constexpr uint32_t kComp_Scoring = 0x28;
    if (msg.id != kMsg_Killed && msg.id != kMsg_Removed)
        return;
    Entity* sender = MessageSenderEntity(msg);
    if (!sender)
        return;
    if (void* body = sender->GetRigidBody()) {
        if (!IsSinglePlayerMode()) {
            if (auto* other = static_cast<CompoundEntity*>(PlayerEntity(1 - playerIndex)))
                other->ForgetHavokObject(body);
        }
        ForgetHavokObject(body);
    }
    if (!(sender->typeBits[0] & 0x2) || AttackTargetOf(sender) != this)
        return;
    const int multiplier = partLevel ? int(partLevel) : 1;
    if (msg.id != kMsg_Removed)
        ++killCount;
    if (EntityComponent* scoring = sender->GetComponent(kComp_Scoring)) {
        const int points = int(ScoringValue(scoring));
        ScoringAward(scoring, points, multiplier);
        if (auto* lead = static_cast<CompoundEntity*>(PlayerEntity(0)))
            lead->score += multiplier * points;
    }
}

// @func 0x0016F04C CompoundEntity::SetFlag80
void CompoundEntity::SetFlag80(bool on, int part)
{
    Entity::SetFlag80(on, part);
    ToggleBodyInWorld(rigidBody, bodyAction, on, propState == 6);
}

// @func 0x00175C00 CompoundEntity::DriveTowards
void CompoundEntity::DriveTowards(const ape::Vec3& target, float dt)
{
    if (!rigidBody || dt <= 0.0f)
        return;
    const ape::Vec3 from = RigidBodyPosition(rigidBody);
    const float rate = 1.0f / dt;
    SetVelocity({ (target.x - from.x) * rate, (target.y - from.y) * rate, (target.z - from.z) * rate, 0.0f });
}

// @func 0x0016F1C0 CompoundEntity::SetVelocity
void CompoundEntity::SetVelocity(const ape::Vec3& velocity) { SetBodyVelocity(rigidBody, velocity); }

// @func 0x0016F2B4 CompoundEntity::GetVelocity
ape::Vec3 CompoundEntity::GetVelocity() { return BodyVelocity(); }

float CompoundEntity::HeadingTo(const ape::Vec3& point) const
{
    // NOTE: the console converts with 3.1415 rather than pi.
    float degrees = std::atan2(point.y - Position().y, point.x - Position().x) * 180.0f / 3.1415f;
    if (degrees < 0.0f)
        degrees += 360.0f;
    if (degrees > 360.0f)
        degrees -= 360.0f;
    return degrees;
}

// @func 0x0016F570 CompoundEntity::OnHitCategory0
// Collisions hurt above a speed threshold (without the deferred-hit check
// of the other entities) and record their direction.
void CompoundEntity::OnHitCategory0(EntityHitRecord& hit)
{
    const PropDamageSettings& settings = DamageSettings();
    if (settings.collisionScale <= 0.0f || settings.collisionMax <= 0.0f)
        return;
    const float speed = hit.data.collision.speed;
    if (speed <= settings.collisionThreshold)
        return;
    const float amount = std::min((speed - settings.collisionThreshold) * settings.collisionScale,
                                  settings.collisionMax);
    propdamage::SetFatal(hit, Damage(amount, hit.source, kType_PhysicsImpact));
    hitHeading = HeadingTo(hit.vec10);
}

// @func 0x0016F730 CompoundEntity::OnHitCategory1
void CompoundEntity::OnHitCategory1(EntityHitRecord& hit)
{
    constexpr uint32_t kDef_MarksBuff = ape::NameHash("CPUBoss");  // NOTE: definition name unknown
    if (hit.source && hit.source->def && hit.source->def->nameHash == kDef_MarksBuff)
        buffFlags |= 0x800000;
    const PropDamageSettings& settings = DamageSettings();
    propdamage::ApplyImpact(*this, rigidBody, settings, hit);
    if (settings.impactScale > 0.0f)
        hitHeading = HeadingTo(hit.vec10);
}

// @func 0x0016FA70 CompoundEntity::OnHitCategory2
void CompoundEntity::OnHitCategory2(EntityHitRecord& hit)
{
    const PropDamageSettings& settings = DamageSettings();
    propdamage::ApplyBlast(*this, rigidBody, settings, hit, false);
    if (settings.blastScale > 0.0f)
        hitHeading = HeadingTo(hit.vec10);
}

// @func 0x0016FD78 CompoundEntity::OnHitCategory3
void CompoundEntity::OnHitCategory3(EntityHitRecord& hit)
{
    constexpr uint32_t kType_Environment = ape::NameHash("environmental");  // NOTE: damage type name unknown
    constexpr float kRewindStep = 3.0f;
    constexpr float kRewindMinDistance = 1.0f;
    buffFlags |= 0x800000;

    const bool hazard = hit.source == nullptr;
    if (hazard && hazardCooldown <= 0.0f) {
        // Rewind the shooter camera until its spline point is at least a
        // unit behind where it is now.
        GameCamera* camera = MainGameCamera();
        camera::CameraMode* mode = camera && camera->modeCount ? camera->modes[camera->modeCount - 1] : nullptr;
        if (mode && mode->GetType() == camera::kCamMode_Shooter) {
            auto* shooter = static_cast<camera::ShooterCameraMode*>(mode);
            ape::Vec3 current, tangent;
            shooter->spline->Evaluate(shooter->progress, current, tangent, false);
            auto stepBack = [&](const ape::Vec3& along) {
                return ape::Vec3{current.x - kRewindStep * along.x, current.y - kRewindStep * along.y,
                                 current.z - kRewindStep * along.z, 0.0f};
            };
            auto distance = [&](const ape::Vec3& p) {
                const float dx = current.x - p.x, dy = current.y - p.y, dz = current.z - p.z;
                return std::sqrt(dx * dx + dy * dy + dz * dz);
            };
            ape::Vec3 probe = stepBack(tangent);
            float param = shooter->spline->FindClosestParam(probe, nullptr, nullptr);
            while (distance(probe) < kRewindMinDistance) {
                ape::Vec3 point;
                shooter->spline->Evaluate(param, point, tangent, false);
                probe = stepBack(tangent);
                param = shooter->spline->FindClosestParam(probe, nullptr, nullptr);
                shooter->spline->EvaluatePosition(param, probe, false);
            }
            shooter->rewinding = true;
            shooter->rewindStop = param;
        }
    }

    const PropDamageSettings& settings = DamageSettings();
    if (rigidBody) {
        const uint8_t motion = RigidBodyMotionType(rigidBody);
        const float knockback = hit.data.knock.knockback;
        if (motion != kMotionType_Fixed && motion != kMotionType_Keyframed && knockback != 0.0f &&
            settings.environmentPush != 0.0f && (!hazard || hazardCooldown <= 0.0f)) {
            const float push = knockback * settings.environmentPush;
            RigidBodyActivate(rigidBody);
            RigidBodyApplyImpulse(rigidBody, {hit.vec10.x * push, hit.vec10.y * push, hit.vec10.z * push, 0.0f});
        }
    }

    if (settings.environmentScale <= 0.0f)
        return;
    if (hazard) {
        if (hazardCooldown > 0.0f)
            return;
        hazardCooldown = 1.0f;
        MinigameClearCheckpoint();
    } else {
        hazardCooldown = 0.0f;
    }
    propdamage::SetFatal(hit, Damage(hit.data.knock.amount * settings.environmentScale, hit.source,
                                     kType_Environment));
    const ape::Vec3 from{Position().x - hit.vec10.x, Position().y - hit.vec10.y, Position().z - hit.vec10.z, 0.0f};
    hitHeading = HeadingTo(from);
}

// @func 0x001702C8 CompoundEntity::OnHitCategory4
// Projectiles from type-10 sources pass through.
void CompoundEntity::OnHitCategory4(EntityHitRecord& hit)
{
    Entity* source = hit.source;
    if (source && (source->typeBits[0] & 0x400))
        return;
    const float scale = DamageSettings().projectileScale;
    if (scale <= 0.0f)
        return;
    propdamage::SetFatal(hit, Damage(hit.data.projectile.damage * scale, source, hit.reaction));
    hitHeading = HeadingTo(hit.vec10);
}

// @func 0x00175B60 CompoundEntity::SetPartLevel
void CompoundEntity::SetPartLevel(uint32_t level)
{
    for (uint32_t i = 0; i <= level; ++i)
        parts[i]->Enter(this);
    partLevel = level;
}

// @func 0x0016DCF0 CompoundEntity::ForgetHavokObject
void CompoundEntity::ForgetHavokObject(void* object)
{
    if (!object)
        return;
    for (int32_t i = 0; i < touchingBodies.size; ++i) {
        if (touchingBodies.data[i] == object) {
            touchingBodies.data[i] = nullptr;
            return;
        }
    }
}

ape::Vec3 CompoundEntity::s_bodyOffset{ 0.0f, 0.0f, 0.0f, 0.0f };

// @func 0x001725C0 CompoundEntity::SetTransform
void CompoundEntity::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (!rigidBody || !RigidBodyInWorld(rigidBody))
        return;
    constexpr uint32_t kBentleyLayer = 8;
    ape::Matrix34 bodyTransform = m;
    bodyTransform.translation = { m.translation.x + s_bodyOffset.x, m.translation.y + s_bodyOffset.y,
                                  m.translation.z + s_bodyOffset.z, 0.0f };
    // NOTE: the console compares against the position before the move, but
    // without the offset (always zero in practice).
    MoveBody(rigidBody, bodyTransform);
    RigidBodySetFilterInfo(rigidBody, physics::MakeFilterInfo(kBentleyLayer, collisionGroup));
    classBits |= 1;   // player
}

// @func 0x001728F0 CompoundEntity::OnStep
// @func 0x00172B48 CompoundEntity::OnStep (thunk, +0x17C)
void CompoundEntity::OnStep(const void* event)
{
    constexpr int32_t kMaxTouching = 0x80;
    if (touchingBodies.size > kMaxTouching)
        return;
    void* own = GetRigidBody();
    if (!own)
        return;
    void* other = ContactEventBody(event, 0);
    if (other == own)
        other = ContactEventBody(event, 1);
    if (!other)
        return;
    auto* owner = static_cast<Entity*>(RigidBodyOwner(other));
    if (owner && owner->HasTypeBit(10)) {
        ContactEventDisable(event);
        return;
    }
    for (int32_t i = 0; i < touchingBodies.size; ++i) {
        if (touchingBodies.data[i] == other) {
            ++contactCounts.data[i];
            return;
        }
    }
    touchingBodies.PushBack(other);
    contactCounts.PushBack(1);
}

// @func 0x00172BD0 CompoundEntity::DropBomb
// Sets a bomb off: its effect script (holding the Bentley's object), one
// bomb fewer, and a category 3 knockback hit (fire reaction, 20 damage,
// upwards) on every entity whose body lies within 20 units, except the
// Bentley and the other player's. Shooter enemies are flagged as blown up
// first; a bomb stops at the first one busy with a sequence.
void CompoundEntity::DropBomb()
{
    constexpr uint32_t kScript_Bomb = ape::NameHash("BentlyRambo_SmartBomb");
    constexpr uint32_t kVar_Bentley = 0x0027469Eu;
    constexpr uint32_t kReaction_Fire = ape::NameHash("Fire");
    constexpr uint32_t kDef_ShooterEnemy = ape::NameHash("CPUBoss");
    constexpr float kRadius = 20.0f;
    constexpr float kDamage = 20.0f;
    constexpr uint32_t kType_Physical = 0x2;   // typeBits[0] bit 1

    if (ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(kScript_Bomb)) {
        script->SetRemoveWhenFinished(true);
        ape::ApeAnimScriptVar* var = script->FindVar(kVar_Bentley);
        if (var && var->GetType() == ape::AnimScriptVarType::Object)
            static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(object);
        script->Update(1.0f / 60.0f);
    }
    SetBombs(bombs - 1);

    const ape::Vec3 centre = Position();
    EntityHitRecord hit{};
    hit.SetKnockback(this, kReaction_Fire, 0, false, {0.0f, 1.0f, 0.0f, 0.0f}, kDamage, 0.0f);

    Entity* otherBentley = nullptr;
    if (g_game->localPlayerCount != 1)
        otherBentley = g_game->players[1 - playerIndex].character;

    const ape::Vec3 lo = {centre.x - kRadius, centre.y - kRadius, centre.z - kRadius, 0.0f};
    const ape::Vec3 hi = {centre.x + kRadius, centre.y + kRadius, centre.z + kRadius, 0.0f};
    for (const physics::WorldObject* object : physics::QueryAabbObjects(lo, hi)) {
        if (object->Type() != physics::ObjectType::Body)
            continue;
        const auto* body = static_cast<const physics::Body*>(object);
        Entity* owner = physics::OwnerEntity(body);
        if (!owner || !(owner->typeBits[0] & kType_Physical) || owner == this || owner == otherBentley)
            continue;
        const ape::Vec3& at = body->Position();
        const float dx = at.x - centre.x, dy = at.y - centre.y, dz = at.z - centre.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (distance <= 0.0f || distance >= kRadius)
            continue;
        if (owner->def && owner->def->nameHash == kDef_ShooterEnemy) {
            // The pattern boss: open to one more hit before it staggers.
            if (auto* ai = dynamic_cast<levels::ai::PatternBossAI*>(owner->listener)) {
                if (ai->loopScript)
                    return;
                ai->hitCount = 6;
                ai->field_178 = true;
            }
        }
        static_cast<ScriptedEntity*>(owner)->OnHitCategory3(hit);
    }
}

// @func 0x00173208 CompoundEntity::UpdateScalePulse
void CompoundEntity::UpdateScalePulse(float dt)
{
    if (pulseTimer == 0.0f)
        return;
    pulseTimer = std::max(pulseTimer - dt, 0.0f);
    const float progress = 1.0f - pulseTimer / pulseTime;
    const float remaining = 1.0f - progress;
    const float base = pulseBase * remaining + progress;
    // NOTE: the console uses 3.1415 for pi here.
    const float wave = ape::FastSin(progress * 3.1415f * 2.0f * pulseFrequency);
    pulseScale = remaining * remaining * wave * wave * pulseAmplitude + base;
    pulseBase = pulseBase * 0.05f + 0.95f;
    const ape::Vec3 scale = { pulseScale, pulseScale, pulseScale, 0.0f };
    SetScale(scale, false);
}

// @func 0x0016CDE8 CompoundEntity::PlayPowerUpFx
void CompoundEntity::PlayPowerUpFx(uint32_t fx)
{
    constexpr uint32_t kFx_Death = ape::NameHash("Death");  // the "killed" event's effect
    if (health > 0.0f || lastFx != kFx_Death) {
        PlayCharacterFx(GetCharacterComponent(), fx, 1.0f, 0.25f);
        lastFx = fx;
    }
}

// @func 0x0016F4F8 CompoundEntity::CanBeDamaged
bool CompoundEntity::CanBeDamaged() const { return DamageSettings().CanHurt(); }

// @func 0x00170630 CompoundEntity::ProjectileDamageScale
float CompoundEntity::ProjectileDamageScale() const { return DamageSettings().projectileScale; }

// -- PushBlock (vtable 0x00B160A8) ----------------------------------------------------

// @func 0x001B8D84 PushBlock::GetVelocity
ape::Vec3 PushBlock::GetVelocity()
{
    return rigidBody ? RigidBodyLinearVelocity(rigidBody) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

// @func 0x001B8DF8 PushBlock::OnSuspend
void PushBlock::OnSuspend()
{
    ScriptedEntity::OnSuspend();
    savedVelocity = { 0.0f, 0.0f, 0.0f, savedVelocity.pad };
    if (rigidBody && RigidBodyInWorld(rigidBody)) {
        const ape::Vec3 velocity = RigidBodyLinearVelocity(rigidBody);
        savedVelocity = { velocity.x, velocity.y, velocity.z, savedVelocity.pad };
        RigidBodySetLinearVelocity(rigidBody, { 0.0f, 0.0f, 0.0f, 0.0f });
    }
}

// @func 0x001B5120 PushBlockDef::Spawn
Entity* PushBlockDef::Spawn(EntityPlacement* placement)
{
    constexpr uint32_t kFlag_Bit31 = 0x80000000u, kFlag_Bit29 = 0x20000000u;
    // NOTE: the console passes a module global (0x00B16098) as field_28.
    objects::PushBlockInstanceDesc desc(4, 0x80, InstanceName(placement), this, nullptr, "", ape::world::kWorldIdentity,
                                     ape::world::kWorldUnitScale, (blockFlags & kFlag_Bit31) != 0,
                                     (blockFlags & kFlag_Bit29) != 0, false, true, false, true, false, false, 0,
                                     0xFF, 0);
    desc.typeBits[1] |= 0x20000u;   // push block type
    desc.moveSpeed = moveSpeed;      // push speed default
    desc.field_C8.Init(4, nullptr, true);
    for (const Point& point : points)
        desc.field_C8.PushBack(point);
    placement->FillInstanceDesc(desc);
    PushBlock* block = new PushBlock(desc);
    block->OnSpawn();
    return block;
}

// @func 0x001B4A10 PushBlock::PushBlock
PushBlock::PushBlock(const objects::PushBlockInstanceDesc& desc) : ScriptedEntity(desc)
{
    pushSpeed = desc.moveSpeed;

    // The forward rays of a push start from the description's points (x, y
    // in block space) and from the middle, raised a little.
    probePoints.Init(desc.field_C8.Count() + 1u, nullptr, true);
    for (const PushBlockPoint& point : desc.field_C8)
        probePoints.PushBack({point.xy[0], point.xy[1], 0.0f, 0.0f});
    probePoints.PushBack({0.0f, objects::g_pushBlockRaycastForwardYOffset.Get(), 0.0f, 0.0f});

    const auto* blockDef = static_cast<const PushBlockDef*>(def);
    constexpr uint32_t kDefFlag_Locked = 0x20000000u;
    blockFlags = int16_t((blockDef->blockFlags & kDefFlag_Locked) ? (blockFlags | 0x8000) : (blockFlags & 0x7FFF));

    if (blockDef->templateBody) {
        rigidBody = RigidBodyClone(blockDef->templateBody, object ? object->GetName() : "<unknown>");
        RigidBodySetTransform(rigidBody, desc.transform);
        RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
        RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
        RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
        RigidBodyAddEntityListener(rigidBody, static_cast<EntityInterface180*>(this));
        RigidBodyAddToWorld(rigidBody, ~0u);
    }

    // The attached pieces are named by the definition. NOTE: a missing one
    // only produces a debug message on the console.
    for (int i = 0; i < 4; ++i)
        pieces[i] = blockDef->field_D4[i] ? FindInHierarchy(object, blockDef->field_D4[i]) : nullptr;

    hasNavObstacle = false;
    AddNavObstacle();
    SetState(0, 0);
}

// @func 0x001B6C98 PushBlock::UpdateNeighbours
void PushBlock::UpdateNeighbours()
{
    constexpr uint32_t kTypeWord1_PushBlock = 0x20000u;
    if (!rigidBody || !RigidBodyInWorld(rigidBody))
        return;

    ape::Aabb bounds;
    def->GetBounds(bounds);
    const float forward = objects::g_pushBlockRaycastForwardDist.Get();
    const float reachX = (bounds.max.x - bounds.min.x) * 0.5f + forward;
    const float reachZ = (bounds.max.z - bounds.min.z) * 0.5f + forward;

    auto toWorld = [](const ape::Matrix34& m, const ape::Vec3& p) {
        return ape::Vec3{m.xAxis.x * p.x + m.yAxis.x * p.y + m.zAxis.x * p.z + m.translation.x,
                         m.xAxis.y * p.x + m.yAxis.y * p.y + m.zAxis.y * p.z + m.translation.y,
                         m.xAxis.z * p.x + m.yAxis.z * p.y + m.zAxis.z * p.z + m.translation.z, 0.0f};
    };
    // A push block hit on a side learns about this one.
    auto noteNeighbour = [this, kTypeWord1_PushBlock](Entity* hit) {
        if (!hit || !(hit->typeBits[1] & kTypeWord1_PushBlock))
            return;
        for (const auto& record : pushRecords)
            if (record.first == hit->nameHash)
                return;
        static_cast<PushBlock*>(hit)->pushRecords.emplace_back(nameHash, this);
    };

    const ape::Vec3 negX{-transform.xAxis.x, -transform.xAxis.y, -transform.xAxis.z, 0.0f};
    const ape::Vec3 negZ{-transform.zAxis.x, -transform.zAxis.y, -transform.zAxis.z, 0.0f};
    const ape::Vec3 posX{transform.xAxis.x, transform.xAxis.y, transform.xAxis.z, 0.0f};
    const ape::Vec3 posZ{transform.zAxis.x, transform.zAxis.y, transform.zAxis.z, 0.0f};
    struct Side {
        ape::Vec3 direction;
        float reach;
        bool turn;   // the +z side is the block's own facing
        bool free;
    } sides[4] = {{negX, reachX, true, true}, {posX, reachX, true, true}, {negZ, reachZ, true, true},
                  {posZ, reachZ, false, true}};

    // NOTE: the console turns one shared copy of the transform for each side.
    ape::Matrix34 facing = transform;
    for (const ape::Vec3& probe : probePoints) {
        for (Side& side : sides) {
            if (!side.free)
                continue;
            ape::Vec3 from;
            if (side.turn) {
                OrientAlong(side.direction, facing);
                from = toWorld(facing, probe);
            } else {
                from = toWorld(transform, probe);
            }
            Entity* hit = nullptr;
            side.free = !CastRay(side.direction, from, side.reach, nullptr, nullptr, &hit);
            noteNeighbour(hit);
        }
    }

    // Only the parts of the free sides are shown.
    for (int i = 0; i < 4; ++i)
        if (pieces[i])
            pieces[i]->SetVisible(sides[i].free, true);
}

// @func 0x001B4848 PushBlock::AddNavObstacle
void PushBlock::AddNavObstacle()
{
    constexpr uint32_t kNavMode_Obstacle = ape::NameHash("Dynamic");  // NOTE: name of the mode unknown
    const auto* blockDef = static_cast<const PushBlockDef*>(def);
    if (blockDef->navMode != kNavMode_Obstacle || hasNavObstacle)
        return;
    levels::NavManager* nav = levels::GetNavManager();
    if (!nav)
        return;
    ape::Aabb bounds;
    blockDef->GetBounds(bounds);
    levels::NavObstacleDesc desc;
    desc.extents = {bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y, bounds.max.z - bounds.min.z, 0.0f};
    ape::Matrix34FromTranslation(desc.transform,
                                 {Position().x, Position().y + desc.extents.y * 0.5f, Position().z, 0.0f});
    desc.name = "PushBlock";
    desc.mask = 0xFFFF;
    navObstacle = levels::AddNavObstacle(*nav, desc);
    hasNavObstacle = true;
}

// @func 0x001B5AA0 PushBlock::DriveBody
void PushBlock::DriveBody(float dt, float speed, float accel, const ape::Vec3& direction)
{
    if (dt <= 0.0f)
        return;
    const ape::Matrix34 bodyTransform = RigidBodyTransform(rigidBody);
    const ape::Vec3 velocity = RigidBodyLinearVelocity(rigidBody);
    const float current = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    ape::Quat rotation;
    ape::QuatFromMatrix34(rotation, bodyTransform);
    const float inv = 1.0f / std::sqrt(rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z +
                                       rotation.w * rotation.w);
    rotation = {rotation.x * inv, rotation.y * inv, rotation.z * inv, rotation.w * inv};

    const float v = current > 0.0f ? current : speed;
    const float distance = v * dt + 0.5f * accel * dt * dt;
    const ape::Vec3& from = bodyTransform.translation;
    const ape::Vec3 target = {from.x + direction.x * distance, from.y + direction.y * distance,
                              from.z + direction.z * distance, 0.0f};
    RigidBodyApplyHardKeyFrame(rigidBody, target, {rotation.x, rotation.y, rotation.z, rotation.w}, 1.0f / dt);
}

// @func 0x001B58BC PushBlock::Release
bool PushBlock::Release(bool kill)
{
    if (kill) {
        if (hasNavObstacle) {
            if (levels::NavManager* nav = levels::GetNavManager())
                levels::RemoveNavObstacle(*nav, navObstacle);
            hasNavObstacle = false;
        }
        if (rigidBody) {
            if (RigidBodyInWorld(rigidBody)) {
                RigidBodyClearUserProperties(rigidBody);
                RigidBodyRemoveFromWorld(rigidBody);
            }
            HavokRelease(rigidBody);
            rigidBody = nullptr;
        }
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x001B5EB0 PushBlock::CastRay
bool PushBlock::CastRay(const ape::Vec3& direction, const ape::Vec3& from, float length, float* minFraction,
                        float* maxFraction, Entity** nearestEntity) const
{
    float nearest = 3.40282e+38f;
    float farthest = -3.40282e+38f;
    Entity* nearestOwner = nullptr;
    if (minFraction)
        *minFraction = nearest;
    if (maxFraction)
        *maxFraction = farthest;
    if (nearestEntity)
        *nearestEntity = nullptr;

    const ape::Vec3 to = { from.x + direction.x * length, from.y + direction.y * length,
                           from.z + direction.z * length, 0.0f };
    physics::RayHit hits[4];
    const int count = physics::CastRayAll(from, to, hits, 4, 0x1C);
    if (count == 0)
        return false;

    bool counted = false;
    for (int i = 0; i < count; ++i) {
        const physics::RayHit& hit = hits[i];
        const auto* object = static_cast<const physics::WorldObject*>(hit.body);
        if (!object || object->Type() != physics::ObjectType::Body || hit.body == rigidBody)
            continue;
        const uint32_t layer = hit.collisionLayer;
        if (layer != 1 && layer != 3 && layer != 27 && layer != 28)
            continue;
        Entity* owner = hit.entity;
        if (owner && owner->HasTypeBit(49)) {
            const uint8_t state = owner->GetState(0);
            if (state == 2 || (state == 3 && owner->GetState(1) == 1))
                continue;
        }
        counted = true;
        if (hit.fraction < nearest) {
            if (owner)
                nearestOwner = owner;
            nearest = hit.fraction;
        }
        if (hit.fraction > farthest)
            farthest = hit.fraction;
    }

    if (minFraction)
        *minFraction = nearest;
    if (maxFraction)
        *maxFraction = farthest;
    if (nearestEntity)
        *nearestEntity = nearestOwner;
    return counted;
}

namespace {
// The Entity.PushBlock.CamShake* shake everywhere (breaks and impacts).
void PushBlockCameraShake()
{
    game::CameraShake shake;
    shake.values[0] = 0.0f;
    shake.values[1] = objects::g_pushBlockCamShakeDuration.Get();
    shake.values[2] = objects::g_pushBlockCamShakeMagnitude.Get();
    shake.values[3] = objects::g_pushBlockCamShakeRampUpStartMagnitude.Get();
    const uint32_t falloff = objects::g_pushBlockCamShakeFOModeHash.Get();
    std::memcpy(&shake.values[4], &falloff, sizeof(falloff));
    shake.values[5] = objects::g_pushBlockCamShakeFOStartTime.Get();
    shake.values[6] = objects::g_pushBlockCamShakePitch.Get();
    shake.values[7] = objects::g_pushBlockCamShakeYaw.Get();
    shake.values[8] = objects::g_pushBlockCamShakeRoll.Get();
    shake.values[9] = objects::g_pushBlockCamShakePitchFrequency.Get();
    shake.values[10] = objects::g_pushBlockCamShakeYawFrequency.Get();
    shake.values[11] = objects::g_pushBlockCamShakeRollFrequency.Get();
    shake.values[12] = 0.0f;
    shake.position = {0.0f, 0.0f, 0.0f, 0.0f};
    shake.radius = -1.0f;
    game::GetFxManager()->AddCameraShake(shake);
}
} // namespace

// @func 0x001B76DC PushBlock::Break
void PushBlock::Break(bool feedback)
{
    constexpr int kState_Broken = 4;
    constexpr uint32_t kAnimState_Break = ape::NameHash("onLocked");

    SetState(0, kState_Broken);
    if (levels::NavManager* nav = levels::GetNavManager())
        levels::RemoveNavObstacle(*nav, navObstacle);
    hasNavObstacle = false;

    if (feedback) {
        GameEvent event{};
        InitEvent15(event, reinterpret_cast<WorldObject*>(this), 0, 0, 0);
        g_game->RecordEvent(0, event);
        PushBlockCameraShake();
    }

    if (animScript)
        animScript->SetStateAndUpdate(kAnimState_Break);
    for (ape::world::ApeObj* piece : pieces)
        if (piece)
            piece->SetVisible(false, true);
}

// @func 0x001B6638 PushBlock::Update
bool PushBlock::Update(float dt)
{
    constexpr int kState_Pushed = 2;
    constexpr int kState_Falling = 3;
    constexpr uint32_t kScript_Push = ape::NameHash("onStartMove");
    constexpr uint32_t kScript_StartMoveRight = ape::NameHash("onStartMoveRight");   // NOTE: side names from the axis signs
    constexpr uint32_t kScript_StartMoveLeft = ape::NameHash("onStartMoveLeft");
    constexpr uint32_t kScript_StartMoveBackward = ape::NameHash("onStartMoveBackward");
    constexpr uint32_t kScript_StartMoveForward = ape::NameHash("onStartMoveForward");
    constexpr uint32_t kScript_Fall = ape::NameHash("onStartFall");
    constexpr float kPushAccel = 0.3f;

    if (!ScriptedEntity::Update(dt))
        return false;
    if (!rigidBody || !RigidBodyInWorld(rigidBody))
        return true;

    const int state = EntityGetState(this, 0);
    if (state == kState_Pushed) {
        auto* push = reinterpret_cast<PushStateData*>(EntityStateData(this, 0));
        if (!push)
            return true;
        const int phase = EntityGetState(this, 1);
        if (phase == 0) {
            // Anything in the way within reach cancels the push.
            ape::Aabb bounds;
            def->GetBounds(bounds);
            const float halfSize = push->localDirection.x == 0.0f ? (bounds.max.z - bounds.min.z) * 0.5f
                                                                  : (bounds.max.x - bounds.min.x) * 0.5f;
            const float reach = halfSize + objects::g_pushBlockRaycastForwardDist.Get();
            ape::Matrix34 facing = transform;
            OrientAlong(push->direction, facing);
            for (const ape::Vec3& probe : probePoints) {
                const ape::Vec3 from = {
                    facing.xAxis.x * probe.x + facing.yAxis.x * probe.y + facing.zAxis.x * probe.z + facing.translation.x,
                    facing.xAxis.y * probe.x + facing.yAxis.y * probe.y + facing.zAxis.y * probe.z + facing.translation.y,
                    facing.xAxis.z * probe.x + facing.yAxis.z * probe.y + facing.zAxis.z * probe.z + facing.translation.z,
                    0.0f};
                if (CastRay(push->direction, from, reach, nullptr, nullptr, nullptr)) {
                    SetState(0, 1);
                    return true;
                }
            }

            pushRecords.emplace_back(nameHash, this);
            if (animScript) {
                animScript->SetStateAndUpdate(kScript_Push);
                const ape::Vec3& side = push->localDirection;
                if (side.x != 0.0f)
                    animScript->SetStateAndUpdate(side.x < 0.0f ? kScript_StartMoveRight : kScript_StartMoveLeft);
                else if (side.z != 0.0f)
                    animScript->SetStateAndUpdate(side.z < 0.0f ? kScript_StartMoveBackward : kScript_StartMoveForward);
            }
            if (levels::NavManager* nav = levels::GetNavManager())
                levels::RemoveNavObstacle(*nav, navObstacle);
            hasNavObstacle = false;
            SetState(1, 1);
        } else if (phase == 1) {
            for (ape::world::ApeObj* piece : pieces)
                if (piece)
                    piece->SetVisible(false, true);
            SetState(1, 2);
        }
        DriveBody(dt, pushSpeed, kPushAccel, push->direction);
        return true;
    }

    if (state == kState_Falling) {
        const int phase = EntityGetState(this, 1);
        if (phase == 0) {
            if (animScript)
                animScript->SetStateAndUpdate(kScript_Fall);
            SetState(1, 1);
        } else if (phase == 1) {
            DriveBody(dt, 0.0f, std::fabs(PhysicsWorldGravity()) * 2.0f, {0.0f, -1.0f, 0.0f, 0.0f});
        }
    }
    return true;
}

// @func 0x001B8400 PushBlock::PostUpdate
bool PushBlock::PostUpdate(float dt)
{
    constexpr int kState_Settling = 0;
    constexpr int kState_Idle = 1;
    constexpr int kState_Falling = 3;
    constexpr uint32_t kSettle_Break = 0x80000000u;       // see SetLocked
    constexpr uint32_t kSettle_Feedback = 0x40000000u;
    constexpr float kSpinEpsilon = 1e-4f;   // NOTE: console constant at 0x001B83D4 assumed tiny

    if (!ScriptedEntity::PostUpdate(dt))
        return false;
    if (impactFlags & kImpact_Pending) {
        impactFlags &= ~kImpact_Pending;
        HandleImpact();
    }

    if (EntityGetState(this, 0) == kState_Settling && rigidBody && RigidBodyInWorld(rigidBody)) {
        ape::Aabb bounds;
        def->GetBounds(bounds);
        const float height = bounds.max.y - bounds.min.y;
        const ape::Vec3 from = {Position().x, Position().y + height * 0.5f, Position().z, 0.0f};
        const float length = height * 0.5f + objects::g_pushBlockRaycastFallDist.Get();
        const ape::Vec3 down = {0.0f, -1.0f, 0.0f, 0.0f};
        float fraction = 0.0f;
        uint32_t request = 0;
        if (const uint8_t* data = EntityStateData(this, 0))
            std::memcpy(&request, data, sizeof(request));
        if (!CastRay(down, from, length, &fraction, nullptr, nullptr)) {
            SetState(0, kState_Falling);
            SetState(1, 0);
            if (uint8_t* data = EntityStateData(this, 0)) {
                uint32_t word;
                std::memcpy(&word, data, sizeof(word));
                word = (word & 0x3FFFFFFFu) | (request & (kSettle_Break | kSettle_Feedback));
                std::memcpy(data, &word, sizeof(word));
            }
            for (ape::world::ApeObj* piece : pieces)
                if (piece)
                    piece->SetVisible(false, true);
        } else {
            // Onto the ground, at rest.
            ape::Matrix34 placed = transform;
            placed.translation.y = from.y - fraction * length;
            RigidBodySetTransform(rigidBody, placed);
            RigidBodyActivate(rigidBody);
            RigidBodySetLinearVelocity(rigidBody, {0.0f, 0.0f, 0.0f, 0.0f});
            if (request & kSettle_Break) {
                Break((request & kSettle_Feedback) != 0);
            } else {
                pushRecords.emplace_back(nameHash, this);
                SetState(0, kState_Idle);
            }
        }
    }

    if (rigidBody) {
        if (RigidBodyInWorld(rigidBody)) {
            const ape::Vec3 spin = RigidBodyAngularVelocity(rigidBody);
            if (std::fabs(spin.x) > kSpinEpsilon || std::fabs(spin.y) > kSpinEpsilon ||
                std::fabs(spin.z) > kSpinEpsilon) {
                RigidBodyActivate(rigidBody);
                RigidBodySetAngularVelocity(rigidBody, {0.0f, 0.0f, 0.0f, 0.0f});
            }
        }
        const ape::Matrix34 bodyTransform = RigidBodyTransform(rigidBody);
        const ape::Vec3* from[4] = {&bodyTransform.xAxis, &bodyTransform.yAxis, &bodyTransform.zAxis,
                                    &bodyTransform.translation};
        ape::Vec3* to[4] = {&transform.xAxis, &transform.yAxis, &transform.zAxis, &transform.translation};
        for (int i = 0; i < 4; ++i) {
            to[i]->x = from[i]->x;
            to[i]->y = from[i]->y;
            to[i]->z = from[i]->z;
        }
    }

    if (!pushRecords.empty()) {
        UpdateNeighbours();
        pushRecords.clear();
    }
    return true;
}

// @func 0x001B7A70 PushBlock::HandleImpact
void PushBlock::HandleImpact()
{
    constexpr int kState_Settling = 0;
    constexpr int kState_Idle = 1;
    constexpr int kState_Falling = 3;
    constexpr int kState_Broken = 4;
    constexpr uint32_t kSettle_Break = 0x80000000u;
    constexpr uint32_t kSettle_Feedback = 0x40000000u;
    constexpr uint32_t kScript_OnCollide = ape::NameHash("OnCollide");
    constexpr uint32_t kScript_Land = 0x22071484u;
    constexpr uint32_t kScript_Hit = 0x220A78DAu;

    if (!rigidBody || !RigidBodyInWorld(rigidBody)) {
        SetState(0, kState_Idle);
        return;
    }
    ape::Aabb bounds;
    def->GetBounds(bounds);
    const ape::Vec3 direction = impactDirection;
    ape::Vec3 base = impactTransform.translation;
    const float height = bounds.max.y - bounds.min.y;
    const float halfSize = impactLocalDirection.x != 0.0f ? (bounds.max.x - bounds.min.x) * 0.5f
                                                          : (bounds.max.z - bounds.min.z) * 0.5f;

    // Where the block comes to rest against what it hit.
    const int state = EntityGetState(this, 0);
    bool found = false;
    ape::Vec3 rest{};
    if (state == kState_Falling) {
        base.y += height * 0.5f;
        const float length = height * 0.5f + objects::g_pushBlockRaycastDownwardDist.Get();
        float fraction = 0.0f;
        if (CastRay(direction, base, length, &fraction, nullptr, nullptr)) {
            const float d = fraction * length;
            rest = {base.x + direction.x * d, base.y + direction.y * d, base.z + direction.z * d, 0.0f};
            found = true;
        }
    } else {
        const float reach = objects::g_pushBlockRaycastForwardDist.Get() + halfSize;
        ape::Matrix34 facing = impactTransform;
        OrientAlong(direction, facing);
        for (const ape::Vec3& probe : probePoints) {
            const ape::Vec3 from = {
                facing.xAxis.x * probe.x + facing.yAxis.x * probe.y + facing.zAxis.x * probe.z + facing.translation.x,
                facing.xAxis.y * probe.x + facing.yAxis.y * probe.y + facing.zAxis.y * probe.z + facing.translation.y,
                facing.xAxis.z * probe.x + facing.yAxis.z * probe.y + facing.zAxis.z * probe.z + facing.translation.z,
                0.0f};
            float fraction = 0.0f;
            if (CastRay(direction, from, reach, &fraction, nullptr, nullptr)) {
                const float d = fraction * reach - halfSize;
                rest = {base.x + direction.x * d, base.y + direction.y * d, base.z + direction.z * d, 0.0f};
                found = true;
                break;
            }
        }
    }
    if (!found)
        return;

    // Snap there and stop.
    Position() = {rest.x, rest.y, rest.z, Position().pad};
    SetLocalTransform(transform);
    RigidBodySetTransform(rigidBody, transform);
    RigidBodyActivate(rigidBody);
    RigidBodySetLinearVelocity(rigidBody, {0.0f, 0.0f, 0.0f, 0.0f});
    AddNavObstacle();
    if (animScript) {
        animScript->SetStateAndUpdate(kScript_OnCollide);
        animScript->SetStateAndUpdate(EntityGetState(this, 0) == kState_Falling ? kScript_Land : kScript_Hit);
    }

    uint32_t request = 0;
    if (const uint8_t* data = EntityStateData(this, 0))
        std::memcpy(&request, data, sizeof(request));
    const bool fell = EntityGetState(this, 0) == kState_Falling;
    if (fell && (request & kSettle_Break)) {
        Break((request & kSettle_Feedback) != 0);
        return;
    }
    // Settle again; a block that fell breaks once it has settled.
    if (EntityGetState(this, 0) != kState_Broken) {
        SetState(0, kState_Settling);
        if (uint8_t* data = EntityStateData(this, 0)) {
            uint32_t word;
            std::memcpy(&word, data, sizeof(word));
            word = (word & 0x7FFFFFFFu) | (fell ? kSettle_Break : 0u) | kSettle_Feedback;
            std::memcpy(data, &word, sizeof(word));
        }
    }

    GameEvent event{};
    InitEvent14(event, reinterpret_cast<WorldObject*>(this), 0, 0, 0);
    g_game->RecordEvent(0, event);
    if (impactEntity) {
        GameEvent hitEvent{};
        InitEvent13(hitEvent, reinterpret_cast<WorldObject*>(impactEntity), 0, 0, 0);
        g_game->RecordEvent(0, hitEvent);
    }
    PushBlockCameraShake();
}

// @func 0x001B90F0 PushBlock::OnHitCategory1
void PushBlock::OnHitCategory1(EntityHitRecord& hit)
{
    constexpr int kState_Idle = 1;
    constexpr int kState_Pushed = 2;
    constexpr float kAxisCone = 0.87266f;   // 50 degrees

    if (!ReceiveHit(hit) || EntityGetState(this, 0) != kState_Idle)
        return;
    ape::Aabb bounds;
    def->GetBounds(bounds);
    const ape::Vec3 extent = {bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y, bounds.max.z - bounds.min.z,
                              0.0f};
    const ape::Vec3& from = hit.source->Position();
    if (from.y - Position().y > extent.y)
        return;   // from above

    // The hitter in the block's frame, around its middle.
    const ape::Matrix34& m = transform;
    const ape::Vec3 middle = {Position().x + m.yAxis.x * extent.x * 0.5f, Position().y + m.yAxis.y * extent.y * 0.5f,
                              Position().z + m.yAxis.z * extent.z * 0.5f, 0.0f};
    const ape::Vec3 offset = {from.x - middle.x, from.y - middle.y, from.z - middle.z, 0.0f};
    float localX = offset.x * m.xAxis.x + offset.y * m.xAxis.y + offset.z * m.xAxis.z;
    float localZ = offset.x * m.zAxis.x + offset.y * m.zAxis.y + offset.z * m.zAxis.z;
    const float lengthSq = localX * localX + localZ * localZ;
    if (lengthSq >= 1e-5f) {
        const float inv = 1.0f / std::sqrt(lengthSq);
        localX *= inv;
        localZ *= inv;
    }

    // Pushed away from the hitter along the nearer axis.
    PushStateData push{};
    if (std::acos(std::min(std::fabs(localX), 1.0f)) < kAxisCone) {
        const float sign = localX >= 0.0f ? -1.0f : 1.0f;
        push.direction = {m.xAxis.x * sign, m.xAxis.y * sign, m.xAxis.z * sign, 0.0f};
        push.localDirection = {sign, 0.0f, 0.0f, 0.0f};
    } else {
        const float sign = localZ >= 0.0f ? -1.0f : 1.0f;
        push.direction = {m.zAxis.x * sign, m.zAxis.y * sign, m.zAxis.z * sign, 0.0f};
        push.localDirection = {0.0f, 0.0f, sign, 0.0f};
    }
    if (push.direction.x == 0.0f && push.direction.y == 0.0f && push.direction.z == 0.0f)
        return;
    SetState(0, kState_Pushed);
    SetState(1, 0);
    if (auto* data = reinterpret_cast<PushStateData*>(EntityStateData(this, 0)))
        *data = push;
}

// @func 0x001B95A8 PushBlock::OnStep
// @func 0x001B9B3C PushBlock::OnStep (thunk, +0x17C)
void PushBlock::OnStep(const void* event)
{
    constexpr int kState_Pushed = 2;
    constexpr int kState_Moving = 3;
    constexpr uint32_t kTypeBit_Scripted = 1;
    constexpr uint32_t kEnt_Hurtable = 0x00C00000u;   // NOTE: flags bits 22-23, names unknown
    constexpr float kRadToDeg = 57.2958f;

    ape::Vec3 normal = ContactEventNormal(event);
    void* other;
    if (ContactEventBody(event, 0) == rigidBody) {
        other = ContactEventBody(event, 1);
    } else if (ContactEventBody(event, 1) == rigidBody) {
        other = ContactEventBody(event, 0);
        normal = {-normal.x, -normal.y, -normal.z, 0.0f};
    } else {
        return;
    }
    const float approachSpeed = -ContactEventProjectedVelocity(event);
    auto* owner = static_cast<Entity*>(RigidBodyOwner(other));

    const int state = EntityGetState(this, 0);
    if (state != kState_Pushed && !(state == kState_Moving && EntityGetState(this, 1) == 1))
        return;

    // Movement direction: the push while pushed, else straight down.
    ape::Vec3 direction{0.0f, -1.0f, 0.0f, 0.0f};
    ape::Vec3 localDirection = direction;
    if (state == kState_Pushed) {
        if (const auto* data = reinterpret_cast<const PushStateData*>(EntityStateData(this, 0))) {
            direction = data->direction;
            localDirection = data->localDirection;
        }
    }

    const uint32_t otherInfo = RigidBodyFilterInfo(other);
    const uint32_t layer = otherInfo & 31;
    switch (layer) {
    case 1:
    case 3:
    case 27:
    case 28: {
        // Something solid ahead: an impact when the contact faces the movement.
        const float dot = std::clamp(direction.x * normal.x + direction.y * normal.y + direction.z * normal.z, -1.0f,
                                     1.0f);
        const float angle = 180.0f - std::acos(dot) * kRadToDeg;
        if (angle > objects::g_pushBlockImpactAngleThreshold.Get())
            return;
        impactDirection = direction;
        impactLocalDirection = localDirection;
        impactFlags |= kImpact_Pending;
        impactTransform = transform;
        impactEntity = owner;
        return;
    }
    case 5:
        return;
    default:
        break;
    }

    // Crushing another entity.
    const uint32_t ownGroup = RigidBodyFilterInfo(rigidBody) >> 16;
    if (ownGroup != 0 && ownGroup == (otherInfo >> 16))
        return;
    if (!owner || !owner->HasTypeBit(kTypeBit_Scripted) || owner == this || (owner->classBits & 1) ||
        !(owner->flags & kEnt_Hurtable))
        return;
    auto* victim = static_cast<ScriptedEntity*>(owner);
    ContactEventDisable(event);

    const auto* blockDef = static_cast<const PushBlockDef*>(def);
    // Barriers made to be broken by a block take this damage type alone.
    constexpr uint16_t kDamage_PushBlock = 1u << 3;   // place of "PushBlock" in the damage type names
    EntityHitRecord hit;
    hit.SetImpact(nullptr, 0, kDamage_PushBlock, true, ContactEventPosition(event), {-normal.x, -normal.y, -normal.z, 0.0f},
                  RigidBodyLinearVelocity(rigidBody), victim->maxHealth, approachSpeed * blockDef->field_EC, true,
                  false, nullptr);
    victim->OnHitCategory1(hit);
}

// @func 0x001B7974 PushBlock::SetLocked
void PushBlock::SetLocked(bool flag, bool locked)
{
    if (EntityGetState(this, 0) == 4)
        return;
    EntitySetState(this, 0, 0);
    if (uint8_t* data = EntityStateData(this, 0)) {
        uint32_t word;
        std::memcpy(&word, data, sizeof(word));
        word = (word & 0x3FFFFFFFu) | (flag ? 0x40000000u : 0u) | (locked ? 0x80000000u : 0u);
        std::memcpy(data, &word, sizeof(word));
    }
}

// @func 0x001B8BB0 PushBlock::SetTransform
void PushBlock::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (rigidBody && RigidBodyInWorld(rigidBody))
        RigidBodySetTransform(rigidBody, m);
}

// @func 0x001B8F20 PushBlock::OnResume
void PushBlock::OnResume()
{
    ScriptedEntity::OnResume();
    if (rigidBody && RigidBodyInWorld(rigidBody))
        RigidBodySetLinearVelocity(rigidBody, { savedVelocity.x, savedVelocity.y, savedVelocity.z, 0.0f });
}

// @func 0x001B900C PushBlock::CanInteractWith
bool PushBlock::CanInteractWith(Entity* other, int kind, float* priority)
{
    if ((kind == 0 && blockFlags < 0) || kind == 4)
        return false;
    return Entity::CanInteractWith(other, kind, priority);
}

// -- ItemBase (vtable 0x00B18B48; damage block at definition +0xE8) -----------

namespace {
// Environment reaction that hurts at full strength. NOTE: name unknown.
constexpr uint32_t kReaction_Water = ape::NameHash("Water");
} // namespace

// @func 0x001FAE1C ItemBase::Release
bool ItemBase::Release(bool kill)
{
    if (kill) {
        SetTargetState(4, 0);
        if (rigidBody) {
            RigidBodyClearUserProperties(rigidBody);
            HavokRelease(rigidBody);
            rigidBody = nullptr;
        }
        thrower = nullptr;
    }
    return ScriptedEntity::Release(kill);
}

void ItemBase::AddNavObstacle()
{
    if (!Slot42())
        return;
    ape::Aabb bounds;
    Def()->GetBounds(bounds);
    const uint32_t mask = (Def()->hitFlags & (1u << 24)) ? 0xFFFFu : 0xFFFEu;
    navObstacle = NavAddBodyObstacle(rigidBody, bounds, GetDebugName(), mask);
}

// @func 0x001FC6E8 ItemBase::CanInteractWith
bool ItemBase::CanInteractWith(Entity* other, int kind, float* priority)
{
    constexpr uint32_t kHit_NoInteract = 1u << 31;
    constexpr uint32_t kHit_NoThrowAt = 1u << 20;
    constexpr uint32_t kHit_NoCarry = 1u << 21;
    constexpr uint32_t kHit_DiesOnPlayerTouch = (1u << 28) | (1u << 29);
    constexpr uint16_t kTarget_Bit7 = 0x80;          // NOTE: meaning unknown
    constexpr uint64_t kClass_Bit16 = 1ull << 16;    // NOTE: meaning unknown

    if (((targetFlags >> 12) & 0xF) != 1)
        return false;
    const ItemDef* targetDef = Def();
    const uint32_t hit = targetDef->hitFlags;
    switch (kind) {
    case 0:
        if ((hit & kHit_NoInteract) || (targetFlags & kTarget_Bit7))
            return false;
        if (other && thrower == other)
            return false;
        if (priority)
            *priority *= g_itemTargetingScoreBias.Get() * targetDef->field_118;
        return Entity::CanInteractWith(other, kind, priority);
    case 2:
        if ((hit & (kHit_NoInteract | kHit_NoThrowAt)) || (targetFlags & kTarget_Bit7) || IsInvulnerable())
            return false;
        if (stateFlags & kState_Immortal) {
            const uint32_t deathStage = (stateFlags & 0x0F000000u) >> kState_DeathStageShift;
            const uint32_t stages = (targetDef->damageFlags >> 4) & 0xF;
            if (deathStage == stages)
                return false;
        }
        if (auto* receptacle = static_cast<components::ReceptacleComponent*>(EntityCarry(this))) {
            if (receptacle->FreeSlot() == -1)
                return false;
        } else if (priority) {
            *priority *= g_itemTargetingScoreBiasThrow.Get() * targetDef->field_114;
        }
        return Entity::CanInteractWith(other, kind, priority);
    case 3:
        return Entity::CanInteractWith(other, kind, priority);
    case 4: {
        if ((hit & (kHit_NoInteract | kHit_NoCarry | kHit_DiesOnPlayerTouch)) || targetDef->field_E4 > 0.0f ||
            (classBits & kClass_Bit16))
            return false;
        if (!(rigidBody && Mass() > 0.0f) && !g_itemCarryStatic.Get())
            return false;
        if (object && object->GetRenderNode())
            return false;
        // Not while the other stands on the body.
        if (other) {
            auto* physics = static_cast<components::PhysicsComponent*>(other->GetComponent00());
            if (physics && physics->MovementMode() == components::kPhysMode_Ground && physics->hasGround &&
                physics->groundBody && physics->groundBody == RigidBodyAsBody(rigidBody))
                return false;
        }
        return Entity::CanInteractWith(other, kind, priority);
    }
    default:
        return false;
    }
}

// @func 0x001FAF44 ItemBase::SetFlag80
void ItemBase::SetFlag80(bool on, int part)
{
    Entity::SetFlag80(on, part);
    if (!rigidBody || RigidBodyInWorld(rigidBody) != on)
        return;
    if (on) {
        RigidBodyRemoveFromWorld(rigidBody);
        if (levels::NavManager* nav = levels::GetNavManager())
            levels::RemoveNavObstacle(*nav, navObstacle);
    } else if ((targetFlags >> 12) != 0) {
        RigidBodyAddToWorld(rigidBody, ~0u);
        AddNavObstacle();
        SetTransform(transform);
    }
}

// @func 0x001F9F70 ItemBase::SetTargetState
void ItemBase::SetTargetState(int32_t state, uint32_t arg)
{
    (void)arg;
    if ((targetFlags >> 12) == uint32_t(state))
        return;
    if (state == 0 || state == 4) {
        if (rigidBody && RigidBodyInWorld(rigidBody)) {
            RigidBodyRemoveFromWorld(rigidBody);
            if (levels::NavManager* nav = levels::GetNavManager())
                levels::RemoveNavObstacle(*nav, navObstacle);
        }
    } else if (state == 1) {
        SetVisible(true, true, true, true);
        // NOTE: the console also clears filter bits 5-15 here.
        if (rigidBody) {
            RigidBodySetFilterGroup(rigidBody, renderId);
            if (!RigidBodyInWorld(rigidBody)) {
                RigidBodyAddToWorld(rigidBody, ~0u);
                AddNavObstacle();
            }
        }
        stateTime = 0.0f;
    } else if (state == 3) {
        stateTime = 0.0f;
    }
    targetFlags = uint16_t((uint32_t(state) << 12) | (targetFlags & 0xFFF));
}

// @func 0x001FF4B0 CollectItem::Release
bool CollectItem::Release(bool kill)
{
    if (kill) {
        GameWorldDequeueCallbacks(3, this);
        if (linked) {
            linked->Release(false);
            linked = nullptr;
        }
    }
    return ItemBase::Release(kill);
}

namespace {
// CollectItemDef::linkFlags bits read by the collect code.
constexpr uint32_t kLinkDef_Treasure = 0x08000000u;      // bit 27: a treasure (returned through the microgame)
constexpr uint32_t kLinkDef_ForcedCollect = 0x02000000u; // bit 25: collected even with the auto collect forced on
constexpr uint64_t kClass_PlayerControlled = 0x1;         // class bit 0
constexpr uint64_t kClass_NoCollect = 0x100;              // class bit 8. NOTE: meaning unknown
} // namespace

// @func 0x00201EA4 CollectItem::InteractionBegin
bool CollectItem::InteractionBegin(Entity* user)
{
    const game::JobManager* jobs = game::GetJobManager();
    if (jobs && jobs->failingGoal)
        return true;
    if (!user || !(linkedFlags & kLinked_Active) || !(LinkedDef()->linkFlags & kLinkDef_Treasure) ||
        g_itemCollectTreasureAutoCollectEnabled.Get() || !(user->classBits & kClass_PlayerControlled))
        return true;
    Entity* interacting = InteractionUser(EntityInteraction(this));
    if (interacting && interacting->HasTypeBit(3))
        static_cast<Character*>(interacting)->LeaveInteractState();
    g_game->ShowPrompt(user, "$STR_TREASURE_OBJECTIVE", "$BUTTON_X $STR_YES $BUTTON_CIRCLE $STR_NO",
                       &CollectItem::OnReturnPromptYes, this, nullptr, nullptr, true, true);
    return true;
}

// @func 0x001FF640 CollectItem::CanInteractWith
bool CollectItem::CanInteractWith(Entity* other, int kind, float* priority)
{
    constexpr uint32_t kLinkDef_AlwaysNear = 0x02000000u;   // bit 25 (kLinkDef_ForcedCollect)
    constexpr uint32_t kAbility_Collect = 3;                // NOTE: ability name unknown
    constexpr uint64_t kClass_Bit30 = 1ull << 30;           // NOTE: meaning unknown

    if (kind == 2)
        return false;
    const CollectItemDef* linkDef = LinkedDef();
    if ((linkDef->linkFlags & kLinkDef_Treasure) && !g_itemCollectTreasureAutoCollectEnabled.Get()) {
        if (kind == 4 || (kind == 3 && g_game->ReturnTreasureActive()))
            return false;
        return ItemBase::CanInteractWith(other, kind, priority);
    }

    const uint32_t targetState = (targetFlags >> 12) & 0xF;
    const bool reach = kind == 5 && (targetState == 1 || targetState == 2) && !linked &&
                       (linkedFlags & kLinked_Active) && !(linkedFlags & kLinked_OnProp) && other &&
                       (other->classBits & kClass_PlayerControlled) && !(other->classBits & kClass_NoCollect);
    if (!reach || !Entity::CanInteractWith(other, kind, priority)) {
        if (linked || targetState >= 5)
            return false;
        return ItemBase::CanInteractWith(other, kind, priority);
    }

    auto distanceSq = [&] {
        const ape::Vec3& a = Position();
        const ape::Vec3& b = other->Position();
        return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z);
    };
    auto linkTo = [&] {
        if (!linked) {
            linked = other;
            other->AddRef();
        }
    };

    GamePlayer& player = g_game->players[int8_t(other->flags >> 24)];
    const bool forced = g_itemCollectAutoCollectForceOn.Get() || (linkedFlags & kLinked_Placement);
    if ((linkDef->linkFlags & kLinkDef_AlwaysNear) || !forced) {
        // Collected once close enough.
        const float safety = g_itemCollectAutoCollectSafetyCollectDist.Get();
        if (distanceSq() <= safety * safety) {
            linkedFlags |= kLinked_Collected;
            linkTo();
        }
        return true;
    }

    // Linked to the collector, which carries it.
    if (!(linkedFlags & (kLinked_Placement | kLinked_Dropped)) &&
        !game::PlayerProfileRef{player.index}.HasAbility(kAbility_Collect)) {
        const Entity* character = player.character;
        if (!character || !(character->classBits & kClass_Bit30)) {
            const float initial = g_itemCollectAutoCollectInitialCollectDist.Get();
            if (distanceSq() > initial * initial)
                return true;
        }
    }
    linkTo();
    if (linkDef->field_190) {
        holdBone = linked->FindBone(linkDef->field_190);
        if (holdBone == -1)
            holdObject = EntityFindObject(linked, linkDef->field_190);
    }
    return false;
}

void CollectItem::CollectBy(Entity* source)
{
    if (!source || !(source->classBits & kClass_PlayerControlled) || (source->classBits & kClass_NoCollect))
        return;
    linkedFlags |= kLinked_Collected;
    if (!linked) {
        linked = source;
        source->AddRef();
    }
}

// @func 0x00201FC8 CollectItem::OnHitCategory0
void CollectItem::OnHitCategory0(EntityHitRecord& hit)
{
    const uint32_t linkFlags = LinkedDef()->linkFlags;
    if ((linkFlags & kLinkDef_Treasure) && !g_itemCollectTreasureAutoCollectEnabled.Get())
        return;
    if ((linkedFlags & kLinked_Collected) || !(linkedFlags & kLinked_Active))
        return;
    if (g_itemCollectAutoCollectForceOn.Get() && !(linkFlags & kLinkDef_ForcedCollect))
        return;
    CollectBy(hit.source);
}

// @func 0x00202098 CollectItem::OnHitCategory1
void CollectItem::OnHitCategory1(EntityHitRecord& hit)
{
    const CollectItemDef* linkDef = LinkedDef();
    if ((linkDef->linkFlags & kLinkDef_Treasure) && !g_itemCollectTreasureAutoCollectEnabled.Get())
        return;
    if (hit.data.impact.damage * linkDef->damage.impactScale <= 0.0f)
        return;
    if ((linkedFlags & kLinked_Collected) || !(linkedFlags & kLinked_Active))
        return;
    CollectBy(hit.source);
}

// @func 0x001FFA00 CollectItem::BeginHudFlight
void CollectItem::BeginHudFlight()
{
    constexpr uint32_t kReward_Coins = ape::NameHash("Monetary");  // reward kinds (definition rewardKind). NOTE: names from use
    constexpr uint32_t kReward_Mask = 0x0023FEECu;
    constexpr uint32_t kReward_Health = ape::NameHash("Health");
    constexpr uint32_t kHud_CoinCounter = ape::NameHash("CoinCounter");  // "CoinCounter" (0x00F64CDC)
    constexpr uint32_t kHud_MaskCounter = ape::NameHash("MaskCounter");  // (0x00F64CD8) NOTE: name not recovered
    constexpr uint32_t kLod_DrawOnTop = 13;

    agl::AglRenderTarget* view = g_game->mainView;
    if (!view)
        return;
    // Screen point of a world position in `target`, at a near plane of 1.
    auto toScreen = [](agl::AglRenderTarget* target, const ape::Vec3& at) {
        const float savedNear = target->zNear;
        target->SetNear(1.0f);
        float screen[4];
        target->WorldToScreen(screen, at);
        target->SetNear(savedNear);
        return ape::Vec3{screen[0], screen[1], 0.0f, 0.0f};
    };
    if (object)
        hudPath[0] = toScreen(view, object->GetWorldPosition());

    // The end: the counter's object (through the HUD view) or a fixed point.
    const CollectItemDef* linkDef = LinkedDef();
    hudTarget = nullptr;
    auto endAtCounter = [&](uint32_t counter, const ape::TuningVec2& fallback) {
        if (linkDef->field_1C0) {
            hud::HudObject* element = hud::Find(counter);
            hudTarget = element && element->object ? FindInHierarchy(element->object, linkDef->field_1C0) : nullptr;
            if (hudTarget) {
                if (g_game->hud3dView)
                    hudPath[3] = toScreen(g_game->hud3dView, hudTarget->GetWorldPosition());
                return;
            }
        }
        const float* xy = fallback.Get();
        hudPath[3] = {xy[0], xy[1], 0.0f, 0.0f};
    };
    if (linkDef->rewardKind == kReward_Coins) {
        endAtCounter(kHud_CoinCounter, g_itemCollectMonetaryEndHudPos);
    } else if (linkDef->rewardKind == kReward_Mask) {
        endAtCounter(kHud_MaskCounter, g_itemCollectMaskEndHudPos);
    } else if (linkDef->rewardKind == kReward_Health) {
        const float* xy = g_itemCollectHealthEndHudPos.Get();
        hudPath[3] = {xy[0], xy[1], 0.0f, 0.0f};
    }

    // The middle points, raised.
    const ape::Vec3 d = {hudPath[3].x - hudPath[0].x, hudPath[3].y - hudPath[0].y, hudPath[3].z - hudPath[0].z, 0.0f};
    if (d.x == 0.0f && d.y == 0.0f && d.z == 0.0f) {
        hudPath[1] = hudPath[0];
        hudPath[2] = hudPath[3];
    } else {
        const float a = g_itemCollectHudCollectSplinePt1Percent.Get();
        const float b = g_itemCollectHudCollectSplinePt2Percent.Get();
        hudPath[1] = {hudPath[0].x + d.x * a, hudPath[0].y + d.y * a, hudPath[0].z + d.z * a, 0.0f};
        hudPath[2] = {hudPath[0].x + d.x * b, hudPath[0].y + d.y * b, hudPath[0].z + d.z * b, 0.0f};
    }
    const float lift = g_itemCollectHudCollectMoveYOffset.Get();
    hudPath[1].y += lift;
    hudPath[2].y += lift;

    // Drawn over everything.
    if (object && object->GetType() == ape::world::kObjType_GeomInstance) {
        auto* render = static_cast<ape::world::ApeRenderObj*>(object);
        if (render->m_flags142 & 0x80) {
            render->m_flags142 &= uint8_t(~0x80);
            render->OnBoundsChanged();
        }
        render->SetLodField(kLod_DrawOnTop);
        SetGeomDepthAlways(object);
    }
    SetTargetState(6, 0);
    hudFlightTime = 0.0f;
}

// @func 0x00202180 CollectItem::UpdateHudFlight
void CollectItem::UpdateHudFlight(float dt)
{
    constexpr uint32_t kState_Collected = ape::NameHash("HudCollectFinished");  // NOTE: state name not recovered
    const float lifetime = g_itemCollectHudCollectLifetimeMax.Get();
    hudFlightTime = std::min(hudFlightTime + dt, lifetime);

    if (agl::AglRenderTarget* view = g_game->mainView) {
        // The end point follows the HUD counter on screen.
        agl::AglRenderTarget* hud3d = g_game->hud3dView;
        if (hudTarget && hud3d) {
            const float savedNear = hud3d->zNear;
            hud3d->SetNear(1.0f);
            float screen[4];
            hud3d->WorldToScreen(screen, hudTarget->GetWorldPosition());
            hudPath[3] = {screen[0], screen[1], 0.0f, 0.0f};
            hud3d->SetNear(savedNear);
        }

        const float progress = std::min(lifetime > 0.0f ? hudFlightTime / lifetime : 1.0f, 1.0f);
        const float e = (ape::FastCos(3.14159265f * (1.0f - progress)) + 1.0f) * 0.5f;   // ease in-out
        const float u = 1.0f - e;
        const float w0 = u * u * u, w1 = 3.0f * u * u * e, w2 = 3.0f * u * e * e, w3 = e * e * e;
        const float point[2] = {
            w0 * hudPath[0].x + w1 * hudPath[1].x + w2 * hudPath[2].x + w3 * hudPath[3].x,
            w0 * hudPath[0].y + w1 * hudPath[1].y + w2 * hudPath[2].y + w3 * hudPath[3].y};

        const float savedNear = view->zNear;
        view->SetNear(1.0f);
        float local[3];
        view->ScreenToWorld(local, point[0], point[1]);
        view->SetNear(savedNear);

        // In front of the camera, turned like it.
        ape::Matrix34 placed = view->camera;
        placed.translation = {local[0], local[1], local[2], 0.0f};
        SetLocalTransform(placed);

        const float start = g_itemCollectHudCollectStartScale.Get();
        const float scale = std::max(start + (g_itemCollectHudCollectEndScale.Get() - start) * e, 0.1f);
        SetScale({scale, scale, scale, 0.0f}, false);
        if (object) {
            object->MarkDirty();
            object->UpdateWorld(false, false);
        }
    }

    if (hudFlightTime < lifetime)
        return;
    if (linked && (linked->classBits & kClass_PlayerControlled)) {
        const auto* linkDef = LinkedDef();
        float amount = 0.0f;
        std::memcpy(&amount, &linkDef->rewardValue, sizeof(amount));
        g_game->ShowPickup(uint32_t(int32_t(int8_t(linked->flags >> 24))), linkDef->rewardKind, amount);
    }
    if (animScript)
        animScript->SetStateAndUpdate(kState_Collected);
    SetTargetState(4, 0);
}

// @func 0x00202588 CollectItem::HudFlightCallback
// NOTE: the console callback receives the frame time in a float register;
// the PC world callback has none, so the frame clock's is used.
void CollectItem::HudFlightCallback(void* /*owner*/, Entity* entity)
{
    static_cast<CollectItem*>(entity)->UpdateHudFlight(ape::FrameDeltaTime());
}

// @func 0x001FFF58 CollectItem::Collect
void CollectItem::Collect(Entity* collector)
{
    constexpr uint32_t kLinkDef_HudFlight = 0x00800000u;    // bit 23: flies to its HUD counter
    constexpr uint32_t kLinkDef_GroundPlayer = 0x01000000u; // bit 24: the collector is put on the ground
    constexpr uint32_t kReward_Coins = ape::NameHash("Monetary");
    constexpr uint32_t kReward_Mask = 0x0023FEECu;
    constexpr uint32_t kHud_CoinCounter = ape::NameHash("CoinCounter");
    constexpr uint32_t kHud_MaskCounter = ape::NameHash("MaskCounter");
    constexpr uint32_t kMsgKey_Collected = ape::NameHash("PickupGroup");
    constexpr uint32_t kMsg_Collected = ape::NameHash("OnPickup");
    constexpr uint32_t kScriptState_Collected = ape::NameHash("Collect");
    constexpr uint32_t kVar_Collector = ape::NameHash("Player");  // cutscene bindings
    constexpr uint32_t kVar_Thrower = ape::NameHash("Pickpocketee");
    constexpr uint32_t kVar_Item = ape::NameHash("Item");
    constexpr uint32_t kVar_Amount = ape::NameHash("MonetaryValue");
    constexpr uint32_t kMsg_DroppedForCutscene = ape::NameHash("PlayerKill");
    constexpr int kState_Taken = 4;
    constexpr int kState_Cutscene = 8;
    constexpr float kGroundProbeDepth = 3.0f;
    constexpr uint32_t kGroundProbeLayer = 13;

    if (!collector)
        return;
    game::JobManager* jobs = game::GetJobManager();
    if ((jobs && jobs->failingGoal) || !(collector->classBits & kClass_PlayerControlled)) {
        linked = nullptr;
        SetTargetState(kState_Taken, 0);
        return;
    }

    killer = collector;
    PostToListeners(this, kMsgKey_Collected, kMsg_Collected, nameHash);
    if (animScript)
        animScript->SetStateAndUpdate(kScriptState_Collected);

    const CollectItemDef* linkDef = LinkedDef();
    if (!linkDef->field_1B4) {
        if (!(linkDef->linkFlags & kLinkDef_HudFlight)) {
            g_game->CollectPickup(uint32_t(int8_t(collector->flags >> 24)), this, false);
            SetTargetState(kState_Taken, 0);
            return;
        }
        if (linked->classBits & kClass_PlayerControlled)
            g_game->CollectPickup(uint32_t(int8_t(linked->flags >> 24)), this, true);
        BeginHudFlight();
        // The counter of the reward kind shows the new count (unless it is
        // on its way in or out).
        const auto counterIdle = [](hud::HudObject* counter) {
            const uint32_t state = counter->animState >> 1;
            return state != 2 && state != 3;
        };
        if (LinkedDef()->rewardKind == kReward_Coins) {
            hud::HudObject* counter = hud::Find(kHud_CoinCounter);
            if (counter && counterIdle(counter)) {
                static const uint8_t kNoTint[4] = {0, 0, 0, 0};
                counter->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
            }
        } else if (LinkedDef()->rewardKind == kReward_Mask) {
            hud::HudObject* counter = hud::Find(kHud_MaskCounter);
            if (counter && counterIdle(counter))
                jobs->ShowMaskCount(counter);
        }
        return;
    }

    // A player character is put somewhere safe for the cutscene.
    if (!(linkDef->linkFlags & kLinkDef_Treasure) && collector->HasTypeBit(3) &&
        !(collector->GetState(0) == 0 && collector->GetState(1) == 5)) {
        auto* character = static_cast<Character*>(collector);
        const uint32_t player = uint32_t(int8_t(collector->flags >> 24));
        bool placed = false;
        if (linkDef->linkFlags & kLinkDef_GroundPlayer) {
            const ape::Vec3& at = collector->transform.translation;
            const ape::Vec3 below{at.x, at.y - kGroundProbeDepth, at.z, 0.0f};
            physics::RayHit hit;
            if (physics::CastRayClosest(at, below, kGroundProbeLayer, hit)) {
                float slopeMax = components::g_physicsInputGroundSlopeMax;
                if (EntityComponent* comp = collector->GetComponent00())
                    slopeMax = static_cast<components::PhysicsComponent*>(comp)->input.groundSlopeMax;
                const float slope = std::acos(std::clamp(hit.normal.y, -1.0f, 1.0f));
                if (slope <= slopeMax * 0.0174533f) {
                    ape::Matrix34 frame = collector->transform;
                    frame.translation.y = at.y - kGroundProbeDepth * hit.fraction;
                    g_game->PlacePlayer(player, frame);
                    placed = true;
                }
            }
        }
        if (!placed && character->restoreStates[0] == 0)
            g_game->PlacePlayer(player, character->restoreTransform);
    }

    std::vector<TextField> bindings;
    bindings.reserve(3);
    AddEntityBinding(bindings, kVar_Collector, reinterpret_cast<WorldObject*>(collector));
    AddEntityBinding(bindings, kVar_Thrower, reinterpret_cast<WorldObject*>(thrower));
    AddEntityBinding(bindings, kVar_Item, reinterpret_cast<WorldObject*>(static_cast<Entity*>(this)));
    if (linkDef->rewardKind == kReward_Coins && int32_t(linkDef->rewardValue) > 0)
        AddUIntBinding(bindings, kVar_Amount, linkDef->rewardValue);
    if (linkDef->linkFlags & kLinkDef_Treasure) {
        const float scale = g_itemCollectTreasureCollectScale;
        SetScale({scale, scale, scale, 0.0f}, true);
    }
    g_game->QueueCutscene(linkDef->field_1B4, 0, false, bindings.empty() ? nullptr : bindings.data(),
                          bindings.size(), 0, nullptr, false, false, false);
    g_game->RefreshOpenMenu();
    g_game->flags2D |= 0x04;
    if (collector->HasTypeBit(3)) {
        auto* character = static_cast<Character*>(collector);
        if (Entity* carried = character->carried) {
            character->DropCarried(false);
            EntityMessage msg;
            msg.sender = collector;
            msg.receiver = carried;
            msg.id = kMsg_DroppedForCutscene;
            carried->HandleMessage(msg);
        }
    }
    g_game->flags2D &= uint8_t(~0x04);
    SetTargetState(kState_Cutscene, 0);
}

// @func 0x002025B0 CollectItem::BeginReturnTreasure
void CollectItem::BeginReturnTreasure(Entity* carrier)
{
    ape::Vec3 offset = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::Vec3 angles = {0.0f, 0.0f, 0.0f, 0.0f};
    uint32_t part = 0;
    if (carrier && carrier->HasTypeBit(3)) {
        const auto* charDef = static_cast<const CharacterDef*>(carrier->def);
        part = charDef->treasurePart;
        offset = charDef->treasureOffset;
        angles = charDef->treasureAngles;
    }
    // Quaternion of the Euler angles (x, then y, then z).
    const float cx = ape::FastCos(angles.x * 0.5f), sx = ape::FastSin(angles.x * 0.5f);
    const float cy = ape::FastCos(angles.y * 0.5f), sy = ape::FastSin(angles.y * 0.5f);
    const float cz = ape::FastCos(angles.z * 0.5f), sz = ape::FastSin(angles.z * 0.5f);
    const ape::Vec4 rotation = {sx * cy * cz + cx * sy * sz, cx * sy * cz + sx * cy * sz,
                                cx * cy * sz - sx * sy * cz, cx * cy * cz - sx * sy * sz};
    const float* scale = g_itemCollectTreasureApproachEndScale.Get();
    g_game->StartReturnTreasure(LinkedDef()->field_1B8, carrier, this, part, offset, rotation,
                                {scale[0], scale[1], scale[2], 0.0f});
}

// @func 0x002027B0 CollectItem::OnReturnPromptYes
// NOTE: the console's prompt also hands over the prompting player, who
// carries the treasure; the PC prompt callback only has the treasure, so
// the first player carries it.
void CollectItem::OnReturnPromptYes(void* treasure)
{
    static_cast<CollectItem*>(treasure)->BeginReturnTreasure(PlayerEntity(0));
}

// @func 0x001FB770 ItemBase::GetGravityFactor
// NOTE: Entity slot 36 ("GetRigidBody") hands out the physics body here.
float ItemBase::GetGravityFactor()
{
    if (attachParent) {
        const EntityChildLink* link = attachParent->FindChildLink(this);
        return link ? link->restoreBlend : 0.0f;
    }
    void* body = GetRigidBody();
    return body ? RigidBodyGravityFactor(body) : 0.0f;
}

// @func 0x001FB804 ItemBase::Detached
void ItemBase::Detached(float gravityFactor)
{
    if (void* body = GetRigidBody())
        RigidBodySetGravityFactor(body, gravityFactor);
    Entity::Detached(gravityFactor);
}

// @func 0x001FD2C8 ItemBase::SetTransform
void ItemBase::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (rigidBody && RigidBodyInWorld(rigidBody))
        RigidBodyEntity::MoveBody(rigidBody, m);
}

// @func 0x001FB370 ItemBase::SetVelocity
void ItemBase::SetVelocity(const ape::Vec3& velocity) { RigidBodyEntity::SetBodyVelocity(rigidBody, velocity); }

// @func 0x001FB464 ItemBase::GetVelocity
ape::Vec3 ItemBase::GetVelocity()
{
    return rigidBody ? RigidBodyLinearVelocity(rigidBody) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

// @func 0x001FB178 ItemBase::Mass
float ItemBase::Mass() const
{
    return rigidBody ? RigidBodyMass(rigidBody) : 0.0f;
}

// @func 0x001FB1C8 ItemBase::SetMass
// NOTE: making the body dynamic also sets bit 0 of the collidable's "force
// collide on PPU" byte (+0x21), an SPU detail the port leaves out.
void ItemBase::SetMass(float mass)
{
    if (!rigidBody)
        return;
    const bool dynamic = mass != 0.0f;
    if (dynamic != (RigidBodyMass(rigidBody) != 0.0f)) {
        RigidBodySetMotionType(rigidBody, dynamic ? 1u : kMotionType_Fixed);
        RigidBodySetQualityType(rigidBody, dynamic ? 4 : 0);
        // Collision layer 4 for dynamic bodies, 2 for fixed ones (the group
        // stays); the world re-filters a body it holds.
        RigidBodySetFilterInfo(rigidBody, (RigidBodyFilterInfo(rigidBody) & 0xFFFF0000u) | (dynamic ? 4u : 2u));
    }
    RigidBodySetMass(rigidBody, mass);
}

// @func 0x001FB510 ItemBase::ApplyImpulse
void ItemBase::ApplyImpulse(const ape::Vec3& impulse)
{
    if (!rigidBody)
        return;
    const uint8_t motion = RigidBodyMotionType(rigidBody);
    if (motion == kMotionType_Fixed || motion == kMotionType_Keyframed || !RigidBodyInWorld(rigidBody))
        return;
    RigidBodyApplyImpulse(rigidBody, impulse);
}

// @func 0x001FB640 ItemBase::ApplyPointImpulse
void ItemBase::ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point)
{
    if (!rigidBody)
        return;
    const uint8_t motion = RigidBodyMotionType(rigidBody);
    if (motion == kMotionType_Fixed || motion == kMotionType_Keyframed)
        return;
    RigidBodyActivate(rigidBody);
    RigidBodyApplyPointImpulse(rigidBody, impulse, point);
}

// @func 0x001FD620 ItemBase::GetCenter
ape::Vec3 ItemBase::GetCenter()
{
    const ape::Vec3& o = Def()->aimOffset;
    if (o.x == 0.0f && o.y == 0.0f && o.z == 0.0f)
        return Entity::GetCenter();
    const ape::Matrix34& m = transform;
    return { m.translation.x + m.xAxis.x * o.x + m.yAxis.x * o.y + m.zAxis.x * o.z,
             m.translation.y + m.xAxis.y * o.x + m.yAxis.y * o.y + m.zAxis.y * o.z,
             m.translation.z + m.xAxis.z * o.x + m.yAxis.z * o.y + m.zAxis.z * o.z, 0.0f };
}

// @func 0x001FC570 ItemBase::GetAimPoint
ape::Vec3 ItemBase::GetAimPoint()
{
    if (EntityComponent1F(this))
        return GetCenter();
    if (!rigidBody)
        return Position();
    const ape::Vec3& offset = Def()->aimOffset;
    if (offset.x == 0.0f && offset.y == 0.0f && offset.z == 0.0f)
        return RigidBodyCenterOfMass(rigidBody);
    return GetCenter();
}

// @func 0x001FB888 ItemBase::CanBeDamaged
bool ItemBase::CanBeDamaged() const { return Def()->damage.CanHurt(); }

// @func 0x001FB910 ItemBase::OnHitCategory0
// Hits queued during the physics step only predict whether they will kill.
void ItemBase::OnHitCategory0(EntityHitRecord& hit)
{
    if (HitOtherCollisionLayer(hit) == kLayer_IgnoredImpacts)
        return;
    const ItemDef* d = Def();
    Entity* source = hit.source;
    const bool playerSide = IsPlayerSide(source);
    bool kill;
    if ((targetFlags >> 8 & 3) != 0 ||
        (playerSide && (d->hitFlags & (1u << 29)) && (source->classBits & 1) && source != thrower) ||
        (playerSide && (d->hitFlags & (1u << 30)) && source != thrower)) {
        kill = true;
    } else {
        kill = (d->hitFlags & (1u << 28)) && HitByStaticBody(hit) && ContactAngle(hit) < kMaxLandingAngle &&
               d->damage.collisionThreshold <= hit.data.collision.speed;
    }
    if (kill)
        hit.flags |= EntityHitRecord::kHit_Fatal;

    const float amount = CollisionAmount(d->damage, hit);
    if (!ReceiveHit(hit)) {
        if (hit.flags & EntityHitRecord::kHit_Deferrable)
            propdamage::SetFatal(hit, amount < health);
    } else if (kill) {
        Damage(maxHealth, source, kType_PhysicsImpact);
    } else if (amount > 0.0f) {
        propdamage::SetFatal(hit, Damage(amount, source, kType_PhysicsImpact));
    }
}

// @func 0x001FBC80 ItemBase::OnHitCategory1
void ItemBase::OnHitCategory1(EntityHitRecord& hit)
{
    const ItemDef* d = Def();
    if ((d->hitFlags & (1u << 29)) && (hit.damageBits & 0x1000))
        return;
    const float amount = hit.data.impact.damage * d->damage.impactScale;
    if (!ReceiveHit(hit)) {
        if (hit.flags & EntityHitRecord::kHit_Deferrable)
            propdamage::SetFatal(hit, amount < health);
        return;
    }
    const float strength = hit.data.impact.push;
    if (IsPushable(rigidBody) && strength != 0.0f && d->damage.impactPush != 0.0f)
        RigidBodyApplyImpulse(rigidBody, Scaled(hit.data.impact.direction, -strength * d->damage.impactPush));
    if (amount > 0.0f)
        propdamage::SetFatal(hit, Damage(amount, hit.source, kType_Melee));
    RecordMeleeHit(this, hit);
}

// @func 0x001FBF80 ItemBase::OnHitCategory2
void ItemBase::OnHitCategory2(EntityHitRecord& hit)
{
    propdamage::Blast(*this, rigidBody, Def()->damage, hit, false);
}

// @func 0x001FC200 ItemBase::OnHitCategory3
// Like the standard environment reaction, except that one reaction always
// hurts at full strength and only positive damage is applied.
void ItemBase::OnHitCategory3(EntityHitRecord& hit)
{
    const PropDamageSettings& settings = Def()->damage;
    if (!ReceiveHit(hit))
        return;
    if (rigidBody && RigidBodyMotionType(rigidBody) != 5 && RigidBodyMotionType(rigidBody) != 4 &&
        hit.data.knock.knockback != 0.0f && settings.environmentPush != 0.0f) {
        const float s = hit.data.knock.knockback * settings.environmentPush;
        RigidBodyApplyImpulse(rigidBody, { hit.vec10.x * s, hit.vec10.y * s, hit.vec10.z * s, 0.0f });
    }
    const float scale = hit.reaction == kReaction_Water ? 1.0f : settings.environmentScale;
    const float amount = hit.data.knock.amount * scale;
    if (amount > 0.0f)
        propdamage::SetFatal(hit, Damage(amount, hit.source, kType_Environment));
}

// @func 0x001FC410 ItemBase::OnHitCategory4
void ItemBase::OnHitCategory4(EntityHitRecord& hit)
{
    propdamage::Projectile(*this, Def()->damage, hit, hit.reaction);
}

// @func 0x001FC4C8 ItemBase::Damage
bool ItemBase::Damage(float amount, Entity* source, uint32_t type)
{
    if (amount <= 0.0f)
        return true;
    ScriptedEntity::Damage(amount, source, type);
    if (health == 0.0f)
        targetFlags |= 0x400;
    return health > 0.0f;
}

// @func 0x001FC564 ItemBase::ProjectileDamageScale
float ItemBase::ProjectileDamageScale() const { return Def()->damage.projectileScale; }

// @func 0x00170CB0 CopyMatrixClearW
// @func 0x0017DC20 CopyMatrixClearW (copy 2)
// @func 0x00200C10 CopyMatrixClearW (copy 3)
void CopyMatrixClearW(ape::Matrix34& out, const ape::Matrix34& in)
{
    out.xAxis = {in.xAxis.x, in.xAxis.y, in.xAxis.z, 0.0f};
    out.yAxis = {in.yAxis.x, in.yAxis.y, in.yAxis.z, 0.0f};
    out.zAxis = {in.zAxis.x, in.zAxis.y, in.zAxis.z, 0.0f};
    out.translation = {in.translation.x, in.translation.y, in.translation.z, 0.0f};
}


// @func 0x0016BF00 CompoundEntity::CompoundEntity
CompoundEntity::CompoundEntity(const objects::CompoundEntityInstanceDesc& desc) : RigidBodyEntity(desc)
{
    constexpr uint32_t kBentleyLayer = 8;
    constexpr uint8_t kQuality_Moving = 4;
    constexpr int32_t kMotion_Dynamic = 1;
    constexpr float kBodyMass = 100.0f;
    constexpr uint32_t kListenerGroup_PropsA = 0xABB250AEu;   // NOTE: group names unknown
    constexpr uint32_t kListenerGroup_PropsB = ape::NameHash("PickupGroup");
    constexpr uint32_t kBodyOwnerTypeKey = ape::NameHash("OwnerType");
    constexpr uint32_t kBodyOwnerPtrKey = ape::NameHash("OwnerPtr");
    constexpr uint32_t kBodyOwner_Entity = ape::NameHash("Entity");

    field_1A0 = ape::world::kWorldZero;
    startTransform = ape::world::kWorldIdentity;
    buffFlags &= 0x003FFFFFu;   // bits 22..31 start clear
    pulseTime = 2.0f;
    pulseBase = 1.0f;
    pulseScale = 1.0f;
    pulseAmplitude = 0.5f;
    pulseFrequency = 4.0f;
    hitHeading = -1.0f;
    std::memcpy(flashFade, agl::kColorWhite, sizeof(flashFade));

    if (object)
        object->SetBoundingRadius(1000.0f);
    const auto* bentleyDef = static_cast<const AlterEgoBentleyDef*>(def);
    field_19C = desc.field_C8;
    SetPropState(1, 0);
    flags |= kEnt_08;
    SetSuspended(false);
    stateFlags |= kState_Busy;
    stateTime = playTime = field_198 = 0.0f;

    // The power-up states, in level order.
    parts[0] = new AlterEgoBentleyState();
    parts[1] = new AlterEgoBentleyStateA();
    parts[2] = new AlterEgoBentleyStateB();
    parts[3] = new AlterEgoBentleyStateC();
    parts[4] = new AlterEgoBentleyStateD();
    parts[5] = new AlterEgoBentleyScriptStateA();
    parts[6] = new AlterEgoBentleyStateB();
    parts[7] = new AlterEgoBentleyStateC();
    parts[8] = new AlterEgoBentleyStateA();
    parts[9] = new AlterEgoBentleyScriptStateA();
    parts[10] = new AlterEgoBentleyScriptStateB();
    for (int i : {5, 9}) {
        auto* state = static_cast<AlterEgoBentleyScriptStateA*>(parts[i]);
        state->strength = 2.2f;
        state->period = 3.0f;
        state->field_18 = 1.0f;
    }

    if (bentleyDef->templateBody) {
        // NOTE: the console clones the template (its slot 8), names it and
        // adds the owner properties only when the clone lacks them; the
        // helper always does both.
        const char* name = object ? object->GetName() : "<unknown>";
        rigidBody = ActorPartCloneBody(bentleyDef->templateBody, name, this);
        if (collisionGroup == 0 || collisionGroup == 0xFFFFFFFFu)
            collisionGroup = PhysicsWorldNewCollisionGroup();
        RigidBodySetFilterInfo(rigidBody, physics::MakeFilterInfo(kBentleyLayer, collisionGroup));
        RigidBodySetMotionType(rigidBody, kMotion_Dynamic);
        RigidBodySetQualityType(rigidBody, kQuality_Moving);
        RigidBodySetMass(rigidBody, kBodyMass);
        ape::Matrix34 bodyTransform = transform;
        bodyTransform.translation = {transform.translation.x + s_bodyOffset.x, transform.translation.y + s_bodyOffset.y,
                                     transform.translation.z + s_bodyOffset.z, 0.0f};
        RigidBodySetTransform(rigidBody, bodyTransform);
    }
    // The entity (and its world object) take the description's transform.
    transform = desc.transform;
    if (object) {
        object->SetLocal(desc.transform);
        object->MarkDirty();
    }
    if (rigidBody) {
        if (!RigidBodyHasProperty(rigidBody, kBodyOwnerTypeKey)) {
            RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
            RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
        }
        // NOTE: the console adds the listener only while the body has no
        // contact listener yet (its count at +0x204).
        RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
        RigidBodyClearHalfA6(rigidBody);
    }

    RefreshPowMeter();
    skinLevel = 0;
    SetBombs(0);
    ShowLevel(0, true);
    EntityJoinListenerGroup(this, kListenerGroup_PropsA, true);
    EntityJoinListenerGroup(this, kListenerGroup_PropsB, true);
    // NOTE: the console reads +0xA4 of whatever minigame runs (the hacking
    // shooter's score).
    if (auto* shooter = dynamic_cast<gameplay::AlterEgoGame*>(g_game->minigame))
        score = int32_t(shooter->score);
    hud::SetPowMeterPrefix("AlterEgo_Bentley");
}

// @func 0x0016C9EC AlterEgoBentleyDef::Spawn
Entity* AlterEgoBentleyDef::Spawn(EntityPlacement* placement)
{
    constexpr uint32_t kDefClass_AlterEgoBentley = 0x400;
    // NOTE: the console's field28 argument is a pointer into its data (0x00B145D0).
    objects::CompoundEntityInstanceDesc desc(0, 0, InstanceName(placement), this, nullptr, "",
                                             ape::world::kWorldIdentity, ape::world::kWorldUnitScale, true, true,
                                             false, true, false, true, false, false, 0, 0xFF, 0);
    desc.typeBits[0] |= kDefClass_AlterEgoBentley;
    desc.field_C8 = 0;
    placement->FillInstanceDesc(desc);
    auto* bentley = new CompoundEntity(desc);
    bentley->OnSpawn();
    SkinSetLevel(EntitySkin(bentley), 0);
    return bentley;
}


// -- Item post-updates -----------------------------------------------------------

namespace {
constexpr ape::Vec3 kTargetUp = {0.0f, 1.0f, 0.0f, 0.0f};      // console global 0x01164B60
constexpr ape::Vec3 kTargetDown = {0.0f, -1.0f, 0.0f, 0.0f};   // console global 0x01164B90
constexpr uint16_t kTarget_ImpactScriptPending = 0x0010;        // bit 4
constexpr uint16_t kTarget_ImpactScriptPlayed = 0x0020;         // bit 5
constexpr uint16_t kTarget_Inactive = 0x0040;                   // bit 6: waits for the activation delay
constexpr uint16_t kTarget_Destroyed = 0x0400;                  // bit 10
constexpr uint16_t kTarget_Settle = 0x0800;                     // bit 11: settles on the ground in state 1
constexpr float kBodyRestTolerance = 0.0f;
} // namespace

// @func 0x001FD7D8 ItemBase::Interface17CSlot5
// @func 0x001FDF54 ItemBase::Interface17CSlot5 (thunk, +0x17C)
void ItemBase::Interface17CSlot5(const void* event)
{
    constexpr uint16_t kTarget_IgnoreContacts = 0x0200;   // bit 9
    constexpr uint32_t kLayer_Player = 1;                 // NOTE: layer names from use
    constexpr uint32_t kLayer_NoImpact = 5;
    constexpr uint32_t kLayer_Trigger = 8;
    constexpr uint32_t kHitFlag_ScriptOnPlayerTouch = 1u << 19;
    constexpr uint32_t kHitFlag_SettleOnStatic = 1u << 26;
    constexpr uint32_t kHitFlag_HurtByAnyEntity = 1u << 28;

    if (targetFlags & kTarget_IgnoreContacts) {
        ContactEventDisable(event);
        return;
    }
    if (listener)
        ListenerOnContact(listener, event);

    // Sort the two sides into ours and the other one; the normal is made
    // to point from the other body towards ours.
    const float speed = -ContactEventProjectedVelocity(event);
    ape::Vec3 normal = ContactEventNormal(event);
    void* mine = ContactEventBody(event, 0);
    void* other = ContactEventBody(event, 1);
    if (mine != rigidBody) {
        std::swap(mine, other);
        normal = {-normal.x, -normal.y, -normal.z, 0.0f};
    }
    const uint32_t myLayer = mine ? (RigidBodyFilterInfo(mine) & 0x1Fu) : 0u;
    const uint32_t otherLayer = other ? (RigidBodyFilterInfo(other) & 0x1Fu) : 0u;
    const ItemDef* d = Def();

    if (!(targetFlags & kTarget_ImpactScriptPlayed) && otherLayer == kLayer_Player &&
        (d->hitFlags & kHitFlag_ScriptOnPlayerTouch))
        targetFlags |= kTarget_ImpactScriptPending;
    if ((targetFlags & kTarget_Inactive) && otherLayer == kLayer_Trigger) {
        ContactEventDisable(event);
        return;
    }

    // Landing on fixed or keyframed ground: a target with the settle flag
    // stops there (the post-update settles it at the remembered position).
    const auto trySettle = [&]() {
        if (!(d->hitFlags & kHitFlag_SettleOnStatic) || (targetFlags & kTarget_Settle) || !other)
            return;
        const uint8_t motion = RigidBodyMotionType(other);
        if (motion != kMotionType_Fixed && motion != kMotionType_Keyframed)
            return;
        // NOTE: the console reads the word at +0x1B4 of the body (the
        // motion's linear velocity y): only a body not moving up settles.
        if (rigidBody && RigidBodyLinearVelocity(rigidBody).y > 0.0f)
            return;
        ContactEventDisable(event);
        targetFlags |= kTarget_Settle;
        field_190 = transform.translation;
    };
    if (myLayer == kLayer_NoImpact || otherLayer == kLayer_NoImpact) {
        trySettle();
        return;
    }

    EntityHitRecord hit;
    hit.source = nullptr;
    hit.reaction = 0;
    hit.damageBits = 0;
    hit.flags = EntityHitRecord::kHit_Deferrable;   // category 0: physics impact
    hit.vec10 = ContactEventPosition(event);
    const auto setNormal = [&hit](const ape::Vec3& n) {
        hit.data.collision.normalX = n.x;
        hit.data.collision.normalUp = n.y;
        hit.data.collision.normalZ = n.z;
    };
    const float myMass = RigidBodyMass(mine);
    const float otherMass = RigidBodyMass(other);
    const float totalMass = myMass + otherMass;

    auto* otherOwner = other && RigidBodyOwnerType(other) == kBodyOwner_Entity
                           ? static_cast<Entity*>(RigidBodyOwner(other)) : nullptr;
    auto* otherScripted = otherOwner && otherOwner->HasTypeBit(1) ? static_cast<ScriptedEntity*>(otherOwner) : nullptr;

    // Any impact mode (bits 8-9) on either targetable makes the touch count
    // both ways.
    bool mutualImpact = ((targetFlags >> 8) & 3u) != 0;
    if (!mutualImpact && otherScripted && otherScripted->HasTypeBit(5))
        mutualImpact = ((static_cast<ItemBase*>(otherScripted)->targetFlags >> 8) & 3u) != 0;

    bool hurtSelf = mutualImpact;
    if (otherScripted) {
        if (otherScripted->HasTypeBit(3)) {
            const uint8_t motion = rigidBody ? RigidBodyMotionType(rigidBody) : 0;
            if (motion == kMotionType_Fixed || motion == kMotionType_Keyframed)
                return;
        }
        if (otherScripted->HasTypeBit(7) || otherScripted->HasTypeBit(8)) {
            ContactEventDisable(event);
        } else if (mutualImpact) {
            // The other entity takes our share of the impact.
            hit.source = this;
            hit.data.collision.otherCollidable = mine;
            setNormal({-normal.x, -normal.y, -normal.z, 0.0f});
            hit.data.collision.speed = std::fabs(totalMass > 0.0f ? speed * myMass / totalMass : speed);
            otherScripted->OnHitCategory0(hit);
            if (hit.flags & EntityHitRecord::kHit_Fatal)
                ContactEventDisable(event);
        }
    }

    if (hurtSelf || HasTypeBit(6) || (d->hitFlags & kHitFlag_HurtByAnyEntity)) {
        hit.flags = EntityHitRecord::kHit_Deferrable;
        hit.source = otherOwner;
        hit.data.collision.otherCollidable = other;
        setNormal(normal);
        const float share = (totalMass > 0.0f && otherMass > 0.0f) ? otherMass : totalMass;
        hit.data.collision.speed = std::fabs(totalMass > 0.0f ? speed * share / totalMass : speed);
        OnHitCategory0(hit);
        if (hit.flags & EntityHitRecord::kHit_Fatal)
            ContactEventDisable(event);
    }
    trySettle();
}

// @func 0x001FCAB8 ItemBase::PostUpdate
bool ItemBase::PostUpdate(float dt)
{
    constexpr uint32_t kScript_Impact = ape::NameHash("onFirstWorldHit");
    constexpr uint32_t kScript_Expired = ape::NameHash("Destroy");
    constexpr uint32_t kScript_DestroyedA = ape::NameHash("Juggernaut_Throw_Explode");  // impact mode 2
    constexpr uint32_t kScript_DestroyedB = ape::NameHash("Diablo_Slam_Explode");  // impact mode 3
    if (!ScriptedEntity::PostUpdate(dt))
        return false;

    if (!(targetFlags & kTarget_ImpactScriptPlayed) && (targetFlags & kTarget_ImpactScriptPending) && animScript) {
        targetFlags |= kTarget_ImpactScriptPlayed;
        animScript->SetState(kScript_Impact);
    }
    targetFlags &= uint16_t(~kTarget_ImpactScriptPending);
    if (listener)
        return true;

    const ItemDef* targetDef = Def();
    const uint32_t state = targetFlags >> 12;
    const auto followBody = [this]() {
        if (rigidBody && RigidBodyInWorld(rigidBody)) {
            const ape::Matrix34 m = RigidBodyTransform(rigidBody);
            transform = m;
        }
    };
    if (state == 1 || state == 2) {
        stateTime += dt;
        if (rigidBody && !(flags & kEnt_80) && !RigidBodyInWorld(rigidBody)) {
            SetTargetState(4, 0);   // knocked out of the world
        } else if (field_1A8 >= 0.0f && stateTime >= field_1A8) {
            if (animScript)
                animScript->SetState(kScript_Expired);
            SetTargetState(targetDef->field_110 > 0.0f ? 3 : 4, 0);
        } else {
            if (state == 2 && rigidBody && RigidBodyInWorld(rigidBody)) {
                const ape::Vec3 v = RigidBodyLinearVelocity(rigidBody);
                if (std::fabs(v.x) > kBodyRestTolerance || std::fabs(v.y) > kBodyRestTolerance ||
                    std::fabs(v.z) > kBodyRestTolerance) {
                    RigidBodyActivate(rigidBody);
                    RigidBodySetLinearVelocity(rigidBody, {0.0f, 0.0f, 0.0f, 0.0f});
                    RigidBodySetAngularVelocity(rigidBody, {0.0f, 0.0f, 0.0f, 0.0f});
                }
            }
            followBody();
        }
    } else if (state == 3) {
        // Fades out over the definition's fade time.
        stateTime += dt;
        const float t = targetDef->field_110 > 0.0f ? std::clamp(stateTime / targetDef->field_110, 0.0f, 1.0f) : 1.0f;
        SetAlpha(uint8_t(int((1.0f - t) * 255.0f)), true, true, false);
        if (stateTime >= targetDef->field_110)
            SetTargetState(4, 0);
        followBody();
    } else if (state == 4) {
        return false;
    }

    if (targetFlags & kTarget_Destroyed) {
        const uint32_t mode = (targetFlags >> 8) & 3;
        if (mode == 2)
            StartScript(kScript_DestroyedA, 0, true);
        else if (mode == 3)
            StartScript(kScript_DestroyedB, 0, true);
        targetFlags &= uint16_t(~kTarget_Destroyed);
        SetTargetState(4, 0);
    }
    return true;
}

// @func 0x002008C0 CollectItem::HoldPoint
ape::Vec3 CollectItem::HoldPoint() const
{
    if (!linked)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    const auto* linkDef = static_cast<const CollectItemDef*>(def);
    const ape::Matrix34 frame = holdObject ? holdObject->GetWorld() : linked->BoneTransform(holdBone, true, true);
    const ape::Vec3& o = linkDef->field_160;
    return {o.x * frame.xAxis.x + o.y * frame.yAxis.x + o.z * frame.zAxis.x + frame.translation.x,
            o.x * frame.xAxis.y + o.y * frame.yAxis.y + o.z * frame.zAxis.y + frame.translation.y,
            o.x * frame.xAxis.z + o.y * frame.yAxis.z + o.z * frame.zAxis.z + frame.translation.z, 0.0f};
}

// @func 0x00202810 CollectItem::SetTargetState
void CollectItem::SetTargetState(int32_t state, uint32_t arg)
{
    const auto unit = [](float x, float y, float z) {
        const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
        return ape::Vec3{x * inv, y * inv, z * inv, 0.0f};
    };
    const auto takeBodyOut = [this]() {
        if (rigidBody && RigidBodyInWorld(rigidBody))
            RigidBodyRemoveFromWorld(rigidBody);
    };
    if ((targetFlags >> 12) != uint32_t(state)) {
        const CollectItemDef* linkDef = LinkedDef();
        if (state == 5) {
            if (!rigidBody) {
                // NOTE: console global 0x01164B70, assumed to be the z axis.
                field_1C0 = {0.0f, 0.0f, 1.0f, 0.0f};
                field_240 = 2.0f;
                field_244 = 1.0f;
            } else {
                takeBodyOut();
                const ape::Vec3 goal = HoldPoint();
                ape::Vec3 dir = {goal.x - transform.translation.x, goal.y - transform.translation.y,
                                 goal.z - transform.translation.z, 0.0f};
                const float distSq = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
                // The collect radius: the holder's smallest extent (slot 72).
                const ape::Vec3 extent = linked->GetUpVector();
                const float ax = std::fabs(extent.x), ay = std::fabs(extent.y), az = std::fabs(extent.z);
                const float smallest = (ax <= ay && ax <= az) ? extent.x : (ay <= ax && ay <= az) ? extent.y : extent.z;
                field_244 = smallest > 0.0f ? smallest * smallest : 1.0f;
                field_240 = distSq;
                if (distSq >= 1e-5f) {
                    const float inv = 1.0f / std::sqrt(distSq);
                    dir = {dir.x * inv, dir.y * inv, dir.z * inv, 0.0f};
                }
                dir.y += linkDef->field_1A4;
                dir = unit(dir.x, dir.y, dir.z);
                // A random turn of the start direction.
                const auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
                const float rx = lerp(linkDef->field_130.x, linkDef->field_140.x, ape::RandomUnit(ape::g_gameRandom));
                const float ry = lerp(linkDef->field_130.y, linkDef->field_140.y, ape::RandomUnit(ape::g_gameRandom));
                const float rz = lerp(linkDef->field_130.z, linkDef->field_140.z, ape::RandomUnit(ape::g_gameRandom));
                ape::Quat turn;
                ape::QuatFromEuler(rx, ry, rz, turn);
                const ape::Quat inverse = {-turn.x, -turn.y, -turn.z, turn.w};
                ape::Quat rotated;
                ape::QuatMul(rotated, turn, {dir.x, dir.y, dir.z, 0.0f});
                ape::QuatMul(rotated, ape::Quat(rotated), inverse);
                field_1C0 = unit(rotated.x, rotated.y, rotated.z);
            }
        } else if (state == 7) {
            if (!rigidBody) {
                ItemBase::SetTargetState(state, 0);
                return;
            }
            takeBodyOut();
            // The holder's frame: its bone or object named by the
            // definition, else the holder itself.
            ape::Matrix34 frame = linked->transform;
            if (linkDef->field_190) {
                const int bone = linked->FindBone(linkDef->field_190);
                if (bone != -1)
                    frame = linked->BoneTransform(bone, true, true);
                else if (ape::world::ApeObj* part = EntityFindObject(linked, linkDef->field_190))
                    frame = part->GetWorld();
            }
            ape::Matrix34 frameInverse;
            ape::Matrix34InverseRigid(frameInverse, frame);
            ape::Matrix34 relative = transform;
            ape::Matrix34PostMultiply(relative, frameInverse);

            EntityChildLink link(this);
            link.partName = linkDef->field_190;
            link.flags |= kChild_KeepScale;
            ape::QuatFromMatrix34(link.rotation, relative);
            link.offset = relative.translation;
            linked->AttachChild(link);

            // The link blends from here to the carry point (see PostUpdate).
            field_1D0 = link.rotation;
            field_1E0 = linkDef->rotation;
            const ape::Vec3& lift = linkDef->field_180;
            const ape::Vec3& end = linkDef->field_160;
            hudPath[0] = link.offset;
            hudPath[1] = {link.offset.x + lift.x, link.offset.y + lift.y, link.offset.z + lift.z, 0.0f};
            hudPath[2] = {end.x + lift.x, end.y + lift.y, end.z + lift.z, 0.0f};
            hudPath[3] = end;
            hudFlightTime = 0.0f;
        } else if (state == 6) {
            takeBodyOut();
        } else if (uint32_t(state) < 5 && linked) {
            linked->Release(false);
            linked = nullptr;
        }
    }
    (void)arg;
    ItemBase::SetTargetState(state, 0);
}

// @func 0x00200D98 CollectItem::PostUpdate
bool CollectItem::PostUpdate(float dt)
{
    constexpr uint32_t kLinkDef_ScaleOnApproach = 0x80000000u;   // bit 31
    constexpr uint32_t kLinkDef_KeepUpright = 0x40000000u;       // bit 30
    constexpr uint32_t kLinkDef_ScriptOnCollect = 0x04000000u;   // bit 26
    constexpr uint32_t kScript_LinkBlend = ape::NameHash("AttachSpline");
    constexpr uint32_t kScript_Approach = ape::NameHash("Approach");
    constexpr uint32_t kScript_Settled = ape::NameHash("Settle");
    constexpr uint32_t kScript_TreasureCollected = ape::NameHash("OnSafeTreasureCollectedMsg");
    constexpr uint32_t kPoint_TreasureReturn = ape::NameHash("Spawn_TreasureEnd");
    constexpr uint32_t kHudText_Treasure = 0x0001447Bu;
    constexpr uint32_t kNotify_TreasureSeen = 0x40;
    constexpr float kSettleLift = 0.3f;
    constexpr float kMinScale = 0.1f;
    constexpr float kPi = 3.14159265f;

    if (!ItemBase::PostUpdate(dt))
        return false;
    const CollectItemDef* linkDef = LinkedDef();
    if (linkedFlags & kLinked_Collected) {
        Collect(linked);
        linkedFlags &= ~kLinked_Collected;
    }
    uint32_t state = targetFlags >> 12;
    if (state != 1 && object)
        SetLocalTransform(object->GetLocal());

    // State 5's end: the item takes its new position (rotation kept).
    const auto placeAtPosition = [this]() {
        ape::Matrix34 m = GetLocalTransform();
        m.translation = transform.translation;
        SetLocalTransform(m);
    };

    switch (state) {
    case 1:
    case 2: {
        if (!(linkedFlags & kLinked_Active) && stateTime >= field_24C) {
            targetFlags &= uint16_t(~kTarget_Inactive);
            linkedFlags |= kLinked_Active;
        }
        if (!linked) {
            if (state == 1 && (targetFlags & kTarget_Settle)) {
                // Settles on the ground below, resting on its box.
                const ape::Vec3 from = {field_190.x + kTargetUp.x * kSettleLift, field_190.y + kTargetUp.y * kSettleLift,
                                        field_190.z + kTargetUp.z * kSettleLift, 0.0f};
                if (CastRayFromIgnoring(kTargetDown, from, g_itemCollectRBSettleRaycastDist.Get(),
                                        &transform.translation, thrower)) {
                    ape::Aabb box;
                    HavokShapeLocalAabb(RigidBodyShape(rigidBody), box);
                    transform.translation.y += (box.max.y - box.min.y) * 0.5f;
                    RigidBodySetTransform(rigidBody, transform);
                    SetTargetState(2, 0);
                    stateTime = 0.0f;
                    if (animScript)
                        animScript->SetState(kScript_Settled);
                } else {
                    targetFlags &= uint16_t(~kTarget_Settle);
                }
            }
        } else if (linkedFlags & kLinked_Placement) {
            Collect(linked);
        } else if (linkDef->field_1BC > 0.0f) {
            SetTargetState(7, 0);
            if (animScript)
                animScript->SetState(kScript_LinkBlend);
        } else {
            SetTargetState(5, 0);
            if (animScript)
                animScript->SetState(kScript_Approach);
        }
        if (object && (linkDef->linkFlags & kLinkDef_KeepUpright)) {
            // Stands up straight, keeping its heading.
            ape::Matrix34 m = transform;
            const ape::Vec3 z = m.zAxis;
            m.yAxis = kTargetUp;
            m.xAxis = {kTargetUp.y * z.z - kTargetUp.z * z.y, kTargetUp.z * z.x - kTargetUp.x * z.z,
                       kTargetUp.x * z.y - kTargetUp.y * z.x, 0.0f};
            const ape::Vec3 x = m.xAxis;
            m.zAxis = {x.y * kTargetUp.z - x.z * kTargetUp.y, x.z * kTargetUp.x - x.x * kTargetUp.z,
                       x.x * kTargetUp.y - x.y * kTargetUp.x, 0.0f};
            SetLocalTransform(ape::Matrix34NormalizeAxes(m));
        }
        return true;
    }
    case 5: {   // flies to the holder's carry point
        if (!(linked->flags & kEnt_Alive)) {
            linked = nullptr;
            SetTargetState(4, 0);
            placeAtPosition();
            return true;
        }
        if (!(linked->classBits & kClass_NoCollect)) {
            const float maxStep = linkDef->field_198 * dt;
            approachSpeed = std::max(std::min(linkDef->field_194 * linkDef->field_194 * dt * dt + approachSpeed, maxStep), 0.0f);
            approachTime += dt;
            const float blend = EaseInOutQuad(std::clamp(approachTime / linkDef->field_19C, 0.0f, 1.0f));
            const ape::Vec3& at = transform.translation;
            const ape::Vec3 moved = {at.x + field_1C0.x * approachSpeed, at.y + field_1C0.y * approachSpeed,
                                     at.z + field_1C0.z * approachSpeed, 0.0f};
            // NOTE: the console also asks the holder's slot 72 here and drops the answer.
            const ape::Vec3 goal = HoldPoint();
            transform.translation = {moved.x + (goal.x - moved.x) * blend, moved.y + (goal.y - moved.y) * blend,
                                     moved.z + (goal.z - moved.z) * blend, 0.0f};
            const ape::Vec3 rest = {goal.x - transform.translation.x, goal.y - transform.translation.y,
                                    goal.z - transform.translation.z, 0.0f};
            const float distSq = rest.x * rest.x + rest.y * rest.y + rest.z * rest.z;
            if (distSq <= field_244) {
                Collect(linked);
            } else {
                const float inv = 1.0f / std::sqrt(distSq);
                const ape::Vec3 dir = {rest.x * inv, rest.y * inv, rest.z * inv, 0.0f};
                ape::Vec3 turned;
                ApproachExp3(turned, linkDef->field_1A0, dt, field_1C0, dir);
                const float len = std::sqrt(turned.x * turned.x + turned.y * turned.y + turned.z * turned.z);
                field_1C0 = {turned.x / len, turned.y / len, turned.z / len, 0.0f};
                if (linkDef->linkFlags & kLinkDef_ScaleOnApproach) {
                    // Shrinks as it closes in (field_240 .. field_244 squared distances).
                    const float t = std::clamp((distSq - field_244) / (field_240 - field_244), 0.0f, 1.0f);
                    const float minScale = g_itemCollectMinApproachScale.Get();
                    const float scale = std::max(RampedMoveFraction(t, 0.0f) * (1.0f - minScale) + minScale, kMinScale);
                    SetScale({scale, scale, scale, 0.0f}, false);
                }
            }
        }
        placeAtPosition();
        return true;
    }
    case 6:
        g_game->AddCallback(3, reinterpret_cast<void*>(&CollectItem::HudFlightCallback), this, this);
        return true;
    case 7: {   // the child link blends along linkPath (stored in hudPath)
        if (!(linked->flags & kEnt_Alive))
            return true;
        const float duration = linkDef->field_1BC;
        hudFlightTime = std::min(hudFlightTime + dt, duration);
        if (EntityChildLink* link = linked->FindChildLink(this)) {
            const float t = duration > 0.0f ? std::min(hudFlightTime / duration, 1.0f) : 1.0f;
            if (t > 0.0f) {
                const float e = (ape::FastCos(kPi - t * kPi) + 1.0f) * 0.5f;
                ape::QuatSlerp(link->rotation, field_1D0, field_1E0, e);
                const float u = 1.0f - e;
                const float w0 = u * u * u, w1 = 3.0f * u * u * e, w2 = 3.0f * u * e * e, w3 = e * e * e;
                link->offset = {w0 * hudPath[0].x + w1 * hudPath[1].x + w2 * hudPath[2].x + w3 * hudPath[3].x,
                                w0 * hudPath[0].y + w1 * hudPath[1].y + w2 * hudPath[2].y + w3 * hudPath[3].y,
                                w0 * hudPath[0].z + w1 * hudPath[1].z + w2 * hudPath[2].z + w3 * hudPath[3].z, 0.0f};
            }
        }
        if (hudFlightTime >= duration) {
            game::JobManager* jobs = game::GetJobManager();
            if (jobs && jobs->failingGoal) {
                linked = nullptr;
                SetTargetState(4, 0);
            } else {
                SetTargetState(10, 0);
            }
        }
        return true;
    }
    case 8: {   // collected (after the cutscene)
        if (g_game->cutsceneQueue.Count() != 0)
            return true;
        bool kill = true;
        const uint32_t player = uint32_t(int8_t(linked->flags >> 24));
        if (linkDef->linkFlags & kLinkDef_Treasure) {
            if (void* point = components::FindPointInstance(kPoint_TreasureReturn))
                g_game->PlacePlayer(player, components::PointInstanceTransform(point));
            if (linked->classBits & kClass_PlayerControlled) {
                // NOTE: the console reads the player's own progress record.
                game::PlayerProgress& progress = game::CurrentProgress();
                if (progress.notifyBits & kNotify_TreasureSeen) {
                    SetVisible(false, true, true, true);
                    hud::ShowTextByName(3.0f, kHudText_Treasure, "$HIDEOUT_MESSAGE_TREASURE02", true);
                } else {
                    progress.notifyBits |= kNotify_TreasureSeen;
                    g_game->ShowPrompt(linked, "$HIDEOUT_MESSAGE_TREASURE01", "$BUTTON_X $STR_CONTINUE", nullptr,
                                       nullptr, nullptr, nullptr, true, false);
                    kill = false;
                }
            }
        } else if (linkDef->linkFlags & kLinkDef_ScriptOnCollect) {
            if (animScript)
                animScript->SetStateAndUpdate(kScript_TreasureCollected);
            kill = false;
        }
        if (linked->classBits & kClass_PlayerControlled)
            g_game->CollectPickup(player, this, true);
        if (kill)
            Damage(maxHealth, nullptr, 0);
        else
            SetTargetState(9, 0);
        return true;
    }
    case 9:
        Damage(maxHealth, nullptr, 0);
        return true;
    default:
        return true;
    }
}


namespace {
// Shortest rotation taking unit vector `a` onto unit vector `b`.
ape::Quat ShortestArc(const ape::Vec3& a, const ape::Vec3& b)
{
    const float w = 1.0f + (a.x * b.x + a.y * b.y + a.z * b.z);
    ape::Quat q{};
    if (std::fabs(w) > 0.001f) {
        q = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, w};
        const float inv = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
    }
    // Opposite vectors: half a turn about an axis perpendicular to `a`.
    if (a.x > a.y) {
        const float len = std::sqrt(a.x * a.x + a.z * a.z);
        if (len < 0.0001f)
            return {0.0f, 0.0f, 0.0f, 1.0f};
        return {-a.z / len, 0.0f, a.x / len, 0.0f};
    }
    const float len = std::sqrt(a.y * a.y + a.z * a.z);
    if (len < 0.0001f)
        return {0.0f, 0.0f, 0.0f, 1.0f};
    return {0.0f, a.z / len, -a.y / len, 0.0f};
}

ape::Vec3 Normalized(float x, float y, float z)
{
    const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
    return {x * inv, y * inv, z * inv, 0.0f};
}
} // namespace

// @func 0x00185D18 SystemCrackerShip::UpdateFollowFrame
void SystemCrackerShip::UpdateFollowFrame()
{
    // PC: the console steps 1/60 s a frame; frames can be shorter here.
    const float step = ape::FrameShare() / 60.0f;
    constexpr float kVerticalAim = 0.9f;
    constexpr float kAnchorSlack = 0.5f;
    constexpr float kLookRaise = 4.0f;
    constexpr float kUpEase = 0.04f;
    const ape::Vec3 worldUp{0.0f, 1.0f, 0.0f, 0.0f};

    // Upright base frame, facing the aim direction while aiming.
    ape::Matrix34 base{};
    ape::Matrix34FromTranslation(base, {0.0f, 0.0f, 0.0f, 0.0f});
    if (aiming) {
        const ape::Vec3& front = std::fabs(aimFrame.zAxis.y) > kVerticalAim ? aimFrame.yAxis : aimFrame.zAxis;
        const float c = ape::FastCos(facingAngle), s = ape::FastSin(facingAngle);
        const ape::Vec3 dir = Normalized(front.x * c + aimFrame.xAxis.x * s, 0.0f,
                                         front.z * c + aimFrame.xAxis.z * s);
        base.xAxis = {dir.z, 0.0f, -dir.x, 0.0f};
        base.yAxis = worldUp;
        base.zAxis = dir;
    }
    if (rigidBody)
        base.translation = RigidBodyPosition(rigidBody);

    for (FollowPoint& point : followPoints)
        point.Step(*this, base, step);

    // The tail trails the model part, one unit behind it.
    if (model && model->GetFirstChild()) {
        if (ape::world::ApeObj* part = FindModelPart()) {
            ape::Matrix34 tailFrame = part->GetWorld();
            tailFrame.translation.x -= tailFrame.zAxis.x;
            tailFrame.translation.y -= tailFrame.zAxis.y;
            tailFrame.translation.z -= tailFrame.zAxis.z;
            followTail.Step(*this, tailFrame, step);
        }
    }

    ape::Quat rotation{};
    ape::QuatFromMatrix34(rotation, base);

    // Average look direction from the first point and ground normal.
    const ape::Vec3 root = followPoints[0].position;
    ape::Vec3 look{0.0f, 0.0f, 0.0f, 0.0f};
    ape::Vec3 normalSum{0.0f, 0.0f, 0.0f, 0.0f};
    int grounded = 0;
    for (int i = 0; i < 5; ++i) {
        const FollowPoint& point = followPoints[i];
        if (i > 0) {
            float dx = point.position.x - point.anchor.x;
            float dy = point.position.y - point.anchor.y;
            float dz = point.position.z - point.anchor.z;
            const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (len > kAnchorSlack) {
                const float scale = kAnchorSlack / len;
                dx *= scale, dy *= scale, dz *= scale;
            }
            const ape::Vec3 to = Normalized(point.anchor.x + dx - root.x, point.anchor.y + dy + kLookRaise - root.y,
                                            point.anchor.z + dz - root.z);
            look.x += to.x, look.y += to.y, look.z += to.z;
        }
        if (point.grounded) {
            normalSum.x += point.groundNormal.x;
            normalSum.y += point.groundNormal.y;
            normalSum.z += point.groundNormal.z;
            ++grounded;
        }
    }
    look = Normalized(look.x, look.y, look.z);
    const ape::Vec3 targetUp = grounded ? Normalized(normalSum.x, normalSum.y, normalSum.z) : worldUp;
    const float ease = ape::EasePerFrame(kUpEase);
    smoothedUp = Normalized(smoothedUp.x + (targetUp.x - smoothedUp.x) * ease,
                            smoothedUp.y + (targetUp.y - smoothedUp.y) * ease,
                            smoothedUp.z + (targetUp.z - smoothedUp.z) * ease);

    ape::Quat tilted{};
    ape::QuatMul(tilted, ShortestArc(worldUp, smoothedUp), rotation);
    ape::Quat turned{};
    ape::QuatMul(turned, ShortestArc(worldUp, look), tilted);
    ape::QuatNormalizeInPlace(turned);

    ape::Matrix34 frame{};
    ape::Matrix34FromQuat(frame, turned, {0.0f, 0.0f, 0.0f, 0.0f});
    frame.translation = root;
    transform = frame;
    object->SetLocalTransform(frame);
}

} // namespace entity
} // namespace sly

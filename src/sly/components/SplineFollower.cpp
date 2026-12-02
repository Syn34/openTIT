// openTIT - Spline follower controller (<AeSpline>, vtable 0x00B1C4C8).
#include "sly/components/SplineFollower.h"

#include "sly/components/ComponentHooks.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "agl/AglRenderTarget.h"
#include "ape/spline/ApeSpline.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/GameMath.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/Tween.h"

#include <cmath>

namespace sly {
namespace components {

namespace {

constexpr float kPi = 3.1415f;
constexpr uint32_t kType_AlterEgo = 0x800;   // type word 0 bit 11

const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};    // console global 0x01164B40
const ape::Vec3 kAxisX = {1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B50
const ape::Vec3 kAxisY = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
const ape::Vec3 kAxisZ = {0.0f, 0.0f, 1.0f, 0.0f};   // 0x01164B70 (assumed +Z like elsewhere)

// The character the follower treats specially (its head bones look at the
// player, it is pulled by the attractor and never reports the end).
// NOTE: definition name hash; the name is not known.
constexpr uint32_t kSpecialDefHash = 0xAA3315A3u;
// Its head bones (name hashes; NOTE: names not known). Only the first is
// turned, the second must exist.
constexpr uint32_t kHeadBone = 0x00010E11u;
constexpr uint32_t kHeadBone2 = 0x001F31A2u;
// Script event sent to an alter ego owner that runs past the end.
constexpr uint32_t kEvent_SplineEnd = 0x1ED8944Bu;

// Facing axis ids (SetAxis): 0x58 / 0x59 are +x / +y, 0x5CB..0x5CD -x, -y
// and -z; anything else faces +z.
ape::Vec3 AxisVector(uint32_t axis)
{
    switch (axis) {
    case 0x58: return kAxisX;
    case 0x59: return kAxisY;
    case 0x5CB: return {-kAxisX.x, -kAxisX.y, -kAxisX.z, 0.0f};
    case 0x5CC: return {-kAxisY.x, -kAxisY.y, -kAxisY.z, 0.0f};
    case 0x5CD: return {-kAxisZ.x, -kAxisZ.y, -kAxisZ.z, 0.0f};
    default: return kAxisZ;
    }
}

ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
float Length(const ape::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Shortest rotation turning direction `from` into direction `to` (both
// normalised here). Opposite directions turn half way round an axis
// perpendicular to `from`. NOTE: the engine's helper 0x0074D4B8 (not
// ported in this module).
ape::Quat RotationArc(const ape::Vec3& from, const ape::Vec3& to)
{
    const float fromLength = Length(from);
    const float toLength = Length(to);
    const ape::Vec3 a = {from.x / fromLength, from.y / fromLength, from.z / fromLength, 0.0f};
    const ape::Vec3 b = {to.x / toLength, to.y / toLength, to.z / toLength, 0.0f};
    const float w = 1.0f + Dot(a, b);
    ape::Quat q;
    if (std::fabs(w) > 0.001f) {
        q = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, w};
    } else if (a.x > a.y) {
        const float length = std::sqrt(a.x * a.x + a.z * a.z);
        if (length < 0.0001f)
            return {0.0f, 0.0f, 0.0f, 1.0f};
        q = {-a.z / length, 0.0f, a.x / length, 0.0f};
    } else {
        const float length = std::sqrt(a.y * a.y + a.z * a.z);
        if (length < 0.0001f)
            return {0.0f, 0.0f, 0.0f, 1.0f};
        q = {0.0f, a.z / length, -a.y / length, 0.0f};
    }
    ape::QuatNormalize(q, q);
    return q;
}

bool IsSpecialCharacter(const entity::Entity* entity)
{
    return entity->def && entity->def->nameHash == kSpecialDefHash;
}

// Turns `part` a tenth of the way towards the world rotation `wanted`,
// rolled so that its x axis stays level with the z axis, and stores the
// result as its local transform (relative to its parent).
void TurnPartToward(ape::world::ApeObj* part, const ape::Quat& wanted)
{
    ape::Quat current;
    ape::QuatFromMatrix34(current, part->GetWorld());
    ape::Quat turned;
    ape::QuatBlend(turned, current, wanted, 0.1f);
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, turned, kZero);
    const ape::Quat level = RotationArc(frame.xAxis, kAxisZ);
    ape::Quat world;
    ape::QuatMul(world, level, turned);

    ape::Quat parentRotation;
    ape::QuatFromMatrix34(parentRotation, part->GetParent()->GetWorld());
    ape::Quat toParent;
    ape::QuatInverse(toParent, parentRotation);
    ape::Quat local;
    ape::QuatMul(local, toParent, world);
    ape::QuatNormalize(local, local);
    ape::Matrix34 transform;
    ape::Matrix34FromQuat(transform, local, part->GetLocal().translation);
    part->SetLocalTransform(transform);
}

} // namespace

// @func 0x00255CA8 SplineFollowerComponent::SplineFollowerComponent
// NOTE: the console builds the control base from a temporary copy of the
// description, whose destruction takes the description's name out of the
// component template table; the port does not copy it.
SplineFollowerComponent::SplineFollowerComponent(const entity::ComponentDesc* desc) : ControlComponent(desc) {}

// @func 0x00280780 SplineFollowerComponent::~SplineFollowerComponent
// @func 0x002808B4 SplineFollowerComponent::~SplineFollowerComponent (deleting)
SplineFollowerComponent::~SplineFollowerComponent()
{
    DequeueWorldCallback(0, reinterpret_cast<void*>(&WorldCallback), this, owner);
}

// @func 0x00280A08 SplineFollowerComponent::OnOwnerSpawned
void SplineFollowerComponent::OnOwnerSpawned(entity::Entity* newOwner)
{
    (void)newOwner;
}

// @func 0x00280AD0 SplineFollowerComponent::Update
void SplineFollowerComponent::Update(float dt)
{
    if (static_cast<entity::ScriptedEntity*>(owner)->IsDead())
        return;
    QueueWorldCallback(0, reinterpret_cast<void*>(&WorldCallback), this, owner);
    entity::AlterEgoEntity* alterEgo =
        (owner->typeBits[0] & kType_AlterEgo) ? static_cast<entity::AlterEgoEntity*>(owner) : nullptr;

    // The start rotation, spun about z.
    ape::Quat rotation = startRotation;
    ape::Vec3 position = owner->transform.translation;
    AdvanceSpin(dt);
    if (spin != 0.0f) {
        ape::Quat turn;
        ape::QuatFromAxisAngle(turn, kAxisZ, spin * 2.0f * kPi);
        ape::QuatMul(rotation, turn, startRotation);
    }

    if (!spline) {
        // Without a spline the pending offset is applied once.
        position = {position.x + offset.x, position.y + offset.y, position.z + offset.z, position.pad};
        offset = kZero;
    } else {
        float t = StepParam(dt, alterEgo);
        if (flags & kFlag_Ease)
            t = EaseInOutQuad(t);

        if (flags & kFlag_ScreenAnchored) {
            // The spline is carried along so that its start stays where it
            // was on screen.
            const float screen[2] = {startOnScreen.x, startOnScreen.y};
            const ape::Vec3 anchor = ScreenToWorldPoint(screen, g_game->mainView->camera.translation.z);
            ape::Vec3 start{};
            spline->EvaluatePosition(0.0f, start, false);
            const ape::Vec3 shift = Sub(anchor, start);
            spline->EvaluatePosition(t, position, false);
            position.x += offset.x + shift.x;
            position.y += offset.y + shift.y;
            position.z += offset.z + shift.z;
        } else {
            spline->EvaluatePosition(t, position, false);
            if (flags & kFlag_29) {
                if (flags & kFlag_Finished)
                    owner->flags2 |= entity::kEnt2_NoUpdate;
                if (flags & kFlag_MirrorY) {
                    ape::Vec3 start{};
                    spline->EvaluatePosition(0.0f, start, false);
                    position.y = start.y - (position.y - start.y);
                }
                if (flags & kFlag_MirrorX) {
                    ape::Vec3 start{};
                    spline->EvaluatePosition(0.0f, start, false);
                    position.x = start.x - (position.x - start.x);
                }
            }
            position.x += offset.x;
            position.y += offset.y;
            position.z += offset.z;
            if (flags & kFlag_29)
                Attract(position, t, dt);
            // NOTE: the spin advances a second time on this path and the
            // rotation becomes the spin alone (the start rotation is dropped).
            AdvanceSpin(dt);
            ape::QuatFromAxisAngle(rotation, kAxisZ, spin * 2.0f * kPi);
        }

        if (flags & kFlag_AlignToTangent) {
            ape::Vec3 tangent{};
            spline->EvaluateTangent(t, tangent, false);
            if (Dot(tangent, tangent) != 0.0f) {
                // Forward eases a tenth of the way towards the tangent.
                ape::Vec3 forward{};
                ape::Vec3Lerp(0.1f, forward, owner->transform.zAxis, tangent);
                rotation = RotationArc(kAxisZ, forward);
            }
        }
    }

    if (entity::Entity* target = NearestPlayer())
        FaceTarget(target, position, rotation, dt);

    // NOTE: the owner is first moved with its old rotation, then given the
    // full new transform (two SetTransform calls, kept for overrides).
    ape::Matrix34 pose;
    ape::Matrix34FromQuat(pose, rotation, position);
    ape::Matrix34 moved;
    ape::Matrix34FromRotationTranslation(moved, owner->transform, position);
    owner->SetTransform(moved);
    owner->SetTransform(pose);
}

void SplineFollowerComponent::AdvanceSpin(float dt)
{
    spin += spinRate * dt;
    if (spin > 1.0f)
        spin -= 1.0f;
}

float SplineFollowerComponent::StepParam(float dt, entity::AlterEgoEntity* alterEgo)
{
    // The segment holding the parameter (searched from the last one).
    const ape::ApeSpline& path = spline->GetSplineDef()->m_spline;
    const uint32_t count = path.GetNumPoints();
    if (count < 2)
        return param;   // NOTE: guard; the console assumes a real spline
    if (segment > count - 2)
        segment = count - 2;   // NOTE: guard after a spline switch (not on the console)
    while (segment < count - 1 && path.GetPoint(segment).param <= param)
        ++segment;
    while (segment != 0 && path.GetPoint(segment).param >= param)
        --segment;
    const ape::SplinePoint& a = path.GetPoint(segment);
    const ape::SplinePoint& b = path.GetPoint(segment + 1);

    // `speed` is in world units: the parameter moves by the segment's share.
    const float direction = ((flags & kFlag_PingPong) && (flags & kFlag_Reverse)) ? -1.0f : 1.0f;
    param += (b.param - a.param) * speed * dt * direction / Length(Sub(a.position, b.position));

    if (!(flags & kFlag_PingPong)) {
        if (param > 1.0f && alterEgo)
            alterEgo->SendScriptEvent(kEvent_SplineEnd);
        if (param > 1.0f) {
            param = 1.0f;
            if (!IsSpecialCharacter(owner))
                flags |= kFlag_Finished;
        }
        if (param < 0.0f)
            param = 0.0f;
    } else if (!(flags & kFlag_Reverse)) {
        if (param > 1.0f) {
            param = 1.0f - (param - 1.0f);
            flags |= kFlag_Reverse;
        }
        if (param < 0.0f)
            param = 0.0f;
    } else {
        if (param > 1.0f)
            param = 1.0f;
        if (param < 0.0f) {
            param = -param;
            flags &= ~kFlag_Reverse;
        }
    }
    return param;
}

void SplineFollowerComponent::Attract(ape::Vec3& position, float t, float dt)
{
    position.z = -offset.z;
    if (!IsSpecialCharacter(owner) || !attractor || t <= 0.9f)
        return;
    const ape::Vec3& from = owner->transform.translation;
    const ape::Vec3 toward = Sub(attractor->transform.translation, from);
    if (Length(toward) <= 0.1f)
        return;
    // A damped spring in x and y.
    const float accelX = toward.x - attractVelocity.x * 0.5f;
    const float accelY = toward.y - attractVelocity.y * 0.5f;
    attractVelocity.x += accelX * dt;
    attractVelocity.y += accelY * dt;
    attractVelocity.z = 0.0f;
    position.x = from.x + attractVelocity.x * dt + accelX * dt * dt * 0.5f;
    position.y = from.y + attractVelocity.y * dt + accelY * dt * dt * 0.5f;
    position.z = -offset.z;
}

void SplineFollowerComponent::SwitchSpline(uint32_t splineName, const ape::Vec3& position)
{
    auto* next = static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(splineName, ape::world::kObjType_SplineInstance));
    if (!next)
        return;   // NOTE: the console looks the name up without a check
    spline = next;
    param = 0.0f;
    ape::Vec3 start{};
    spline->EvaluatePosition(0.0f, start, false);
    offset = Sub(position, start);
    flags = (flags & ~kFlag_ScreenAnchored) | kFlag_TookSplineX | kFlag_TookSplineY;
}

void SplineFollowerComponent::FaceTarget(entity::Entity* target, const ape::Vec3& position, ape::Quat& rotation,
                                         float dt)
{
    const ape::Vec3 targetPosition = target->transform.translation;
    const ape::Vec3 targetOnScreen = WorldToScreenPoint(targetPosition);
    const ape::Vec3 ownOnScreen = WorldToScreenPoint(position);
    // A player lining up with the owner on screen sends it down another
    // spline (once).
    if (splineOnAlignY && !(flags & kFlag_TookSplineY) && std::fabs(targetOnScreen.y - ownOnScreen.y) <= 0.05f)
        SwitchSpline(splineOnAlignY, position);
    if (splineOnAlignX && !(flags & kFlag_TookSplineX) && std::fabs(targetOnScreen.x - ownOnScreen.x) <= 0.05f)
        SwitchSpline(splineOnAlignX, position);

    // Chasing: once the player comes within range the offset moves towards
    // them, as long as they stay in sight.
    if (chaseRange != 0.0f) {
        const bool visible = HasLineOfSight(owner, target, &SightPassesThrough);
        if (visible || chaseRange != kChaseEngaged) {
            ape::Vec3 toward = Sub(targetPosition, position);
            if (Length(toward) < chaseRange) {
                chaseRange = kChaseEngaged;
                ape::Vec3Normalize(toward);
                const float step = chaseSpeed * dt;
                offset.x += toward.x * step;
                offset.y += toward.y * step;
                offset.z += toward.z * step;
            }
        }
    }

    // The facing weight grows while targeting and fades out otherwise.
    const bool targeting = (flags & kFlag_DoTarget) != 0;
    if (targeting) {
        facingWeight += dt;
        if (facingWeight > 1.0f)
            facingWeight = 1.0f;
    } else {
        facingWeight -= dt;
        if (facingWeight <= 0.0f) {
            facingWeight = 0.0f;
            return;
        }
    }
    ape::Vec3 toTarget = Sub(targetPosition, position);
    aimDirection = toTarget;
    if (Length(toTarget) <= 0.1f)
        return;
    ape::Vec3Normalize(toTarget);

    const ape::Vec3 faceAxis = AxisVector(axis);
    ape::Quat turn = RotationArc(faceAxis, toTarget);
    ape::Quat blended;
    ape::QuatBlend(blended, rotation, turn, facingWeight);
    ape::world::ApeObj* object = owner->object;
    if (targeting) {
        // A target behind the facing axis is not turned to.
        ape::Vec3 currentAxis = faceAxis;
        ape::Matrix34RotateVectorInPlace(currentAxis, object->GetWorld());
        if (Dot(toTarget, currentAxis) < 0.1f)
            ape::QuatFromMatrix34(turn, object->GetWorld());
    }
    ape::world::ApeObj* facingPart = FacingPart();
    if (!facingPart) {
        ape::QuatNormalize(rotation, blended);
        return;
    }
    // A separate part turns instead of the owner (the world callback keeps
    // turning it while the weight fades).
    if (targeting)
        TurnPartToward(facingPart, turn);
}

ape::world::ApeObj* SplineFollowerComponent::FacingPart() const
{
    ape::world::ApeObj* object = owner->object;
    if (part == 0)
        return nullptr;
    ape::world::ApeObj* found = FindByDefAnimHash(object, part);
    if (!found || found == object || !found->GetParent())
        return nullptr;
    return found;
}

entity::Entity* SplineFollowerComponent::NearestPlayer() const
{
    entity::Entity* first = g_game->PlayerCharacter(0);
    entity::Entity* second = g_game->PlayerCharacter(1);
    if (!second)
        return first;
    if (!first)
        return second;   // NOTE: the console assumes player 0 has a character
    const ape::Vec3& here = owner->transform.translation;
    const float firstDistance = Length(Sub(here, first->transform.translation));
    const float secondDistance = Length(Sub(here, second->transform.translation));
    return firstDistance > secondDistance ? second : first;
}

// @func 0x00763EF8 SplineFollowerComponent::Flag24
bool SplineFollowerComponent::Flag24() const
{
    return (flags & kFlag_Finished) != 0;
}

// @func 0x00282408 SplineFollowerComponent::SetSpline
void SplineFollowerComponent::SetSpline(uint32_t splineName)
{
    spline = static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(splineName, ape::world::kObjType_SplineInstance));
    param = 0.0f;
    if (!spline)
        return;
    const ape::Vec3 position = owner->transform.translation;
    ape::Vec3 start{};
    spline->EvaluatePosition(0.0f, start, false);
    segment = 0;
    offset = {position.x - start.x, position.y - start.y, position.z - start.z, offset.pad};
}

// @func 0x00282090 SplineFollowerComponent::Configure
void SplineFollowerComponent::Configure(const SplineFollowerSettings& settings)
{
    // Three draws of the game generator (the console inlines them): the
    // stored value and two intermediate values, then the state moves on.
    const auto rotl = [](uint32_t v, int bits) { return v << bits | v >> (32 - bits); };
    ape::RandomState& random = ape::g_gameRandom;
    const uint32_t step1 = (rotl(random.seed, 4) + rotl(random.seed, 16)) ^ 0x87654321u;
    const uint32_t step2 = (rotl(step1, 20) + step1) ^ 0x87654321u;
    const uint32_t step3 = (rotl(step2, 20) + step2) ^ 0x87654321u;
    const float draw0 = float(random.value) / 65535.0f;
    const float draw1 = float(step1 & 0xFFFF) / 65535.0f;
    const float draw2 = float(step2 & 0xFFFF) / 65535.0f;
    random.value = step3 & 0xFFFF;
    random.seed = rotl(step3, 16);
    speed = settings.speedMin + (settings.speedMax - settings.speedMin) * draw0;
    spinRate = settings.spinRateMin + (settings.spinRateMax - settings.spinRateMin) * draw1;
    // NOTE: written over the spline offset's y (SetSpline recomputes it).
    offset.y = settings.value64Min + (settings.value64Max - settings.value64Min) * draw2;

    flags = settings.flag31 ? (flags | kFlag_AlignToTangent) : (flags & ~kFlag_AlignToTangent);
    spline = static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(settings.spline, ape::world::kObjType_SplineInstance));
    param = 0.0f;
    segment = 0;
    spin = 0.0f;
    const bool screenAnchored = (settings.screenAnchored & 1) != 0;
    flags = screenAnchored ? (flags | kFlag_ScreenAnchored) : (flags & ~kFlag_ScreenAnchored);
    if (screenAnchored && spline) {
        spline->UpdateWorld(false, false);
        ape::Vec3 start{};
        spline->EvaluatePosition(0.0f, start, false);
        startOnScreen = WorldToScreenPoint(start);
    }
    flags = screenAnchored ? (flags | kFlag_Ease) : (flags & ~kFlag_Ease);
    flags = settings.flag27 ? (flags | kFlag_27) : (flags & ~kFlag_27);
    flags &= ~kFlag_Reverse;
    chaseRange = settings.chaseRange;
    chaseSpeed = settings.chaseSpeed;
    splineOnAlignY = settings.splineOnAlignY;
    splineOnAlignX = settings.splineOnAlignX;
    flags = settings.flag23 ? (flags | kFlag_PingPong) : (flags & ~kFlag_PingPong);

    ape::world::ApeObj* start = ape::world::FindInstance(settings.startInstance, ape::world::kObjType_None);
    if (!start)
        start = ape::world::FindObject(settings.startInstance, ape::world::kObjType_PointInstance);
    if (start) {
        owner->SetTransform(start->GetWorld());
        ape::QuatFromMatrix34(startRotation, start->GetWorld());
    }
    constexpr uint32_t kType_AlterEgo = 0x800;   // type word 0 bit 11
    if (settings.playScriptA4 && (owner->typeBits[0] & kType_AlterEgo))
        static_cast<entity::AlterEgoEntity*>(owner)->PlayScript1A4(settings.scriptA4);
    if (settings.playScriptA0 && (owner->typeBits[0] & kType_AlterEgo))
        static_cast<entity::AlterEgoEntity*>(owner)->PlayScript1A0(settings.scriptA0);
}

void SplineFollowerComponent::SetAxis(uint32_t newAxis, uint32_t newPart, bool doTarget)
{
    axis = newAxis;
    part = newPart;
    flags = doTarget ? (flags | kFlag_DoTarget) : (flags & ~kFlag_DoTarget);
}

void SplineFollowerComponent::SetFreeMotion(float value, float rate)
{
    chaseSpeed = value;
    chaseRange = rate;
}

// @func 0x00283618 SplineFollowerComponent::WorldCallback
void SplineFollowerComponent::WorldCallback(void*, SplineFollowerComponent* follower)
{
    // NOTE: the console passes the frame time with the call; the port's
    // callbacks take no time, so the game's frame time is read here.
    follower->PlaceOwner(g_game->FrameTime());
}

// @func 0x00282638 SplineFollowerComponent::PlaceOwner
void SplineFollowerComponent::PlaceOwner(float dt)
{
    ape::world::ApeObj* object = owner->object;
    if (object->GetSkeleton()) {
        LookAtNearestPlayer();
        return;
    }
    const bool targeting = (flags & kFlag_DoTarget) != 0;
    if (!targeting) {
        facingWeight -= dt;
        if (facingWeight <= 0.0f) {
            facingWeight = 0.0f;
            object->MarkDirty();
            return;
        }
    }
    ape::Vec3 direction = aimDirection;
    const float length = Length(direction);
    if (length <= 0.1f) {
        object->MarkDirty();
        return;
    }
    direction = {direction.x / length, direction.y / length, direction.z / length, 0.0f};

    const ape::Vec3 faceAxis = AxisVector(axis);
    ape::Quat turn = RotationArc(faceAxis, direction);
    if (targeting) {
        // Targets well behind the facing axis are not turned to.
        ape::Vec3 currentAxis = faceAxis;
        ape::Matrix34RotateVectorInPlace(currentAxis, object->GetWorld());
        if (Dot(direction, currentAxis) < 0.3f)
            ape::QuatFromMatrix34(turn, object->GetWorld());
    }
    // NOTE: the console also blends the turn by the facing weight here but
    // only the part uses the result of this callback.
    if (ape::world::ApeObj* facingPart = FacingPart())
        TurnPartToward(facingPart, turn);
    object->MarkDirty();
}

void SplineFollowerComponent::LookAtNearestPlayer()
{
    ape::world::ApeSkeletonBone* head = owner->GetBoneByName(kHeadBone);
    ape::world::ApeSkeletonBone* head2 = owner->GetBoneByName(kHeadBone2);
    if (!head || !head2 || !IsSpecialCharacter(owner))
        return;
    entity::Entity* target = NearestPlayer();
    if (!target)
        return;   // NOTE: the console assumes player 0 has a character
    ape::Matrix34& local = *head->local;
    const float keepX = local.translation.x;
    const float keepY = local.translation.y;

    // The head tilts towards the player in the x/y plane.
    ape::Vec3 toward = Sub(target->transform.translation, owner->transform.translation);
    toward.z = 0.0f;
    const float flatLength = Length(toward);
    if (flatLength > 0.01f)
        toward = {toward.x / flatLength, toward.y / flatLength, 0.0f, 0.0f};
    toward = {toward.x + kAxisZ.x, toward.y + kAxisZ.y, toward.z + kAxisZ.z, 0.0f};
    const float tiltLength = Length(toward);
    toward = {toward.x / tiltLength, toward.y / tiltLength, toward.z / tiltLength, 0.0f};
    const ape::Quat tilt = RotationArc(kAxisZ, toward);
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, tilt, kZero);
    local.xAxis = {frame.xAxis.x, frame.xAxis.y, frame.xAxis.z, local.xAxis.pad};
    local.yAxis = {frame.yAxis.x, frame.yAxis.y, frame.yAxis.z, local.yAxis.pad};
    local.zAxis = {frame.zAxis.x, frame.zAxis.y, frame.zAxis.z, local.zAxis.pad};
    local.translation = {keepX, keepY, 0.2f, local.translation.pad};

    ape::world::ApeObj* object = owner->object;
    if (!object)
        return;
    object->MarkDirty();
    if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton())
        skeleton->flags |= ape::world::kSkelFlag_Dirty;
}

// @func 0x002824E8 SplineFollowerComponent::SightPassesThrough
bool SplineFollowerComponent::SightPassesThrough(entity::Entity* entity)
{
    // Type bits 11, 13, 14 and 22-31 of the first word, 32 and 34-39 of the
    // second. NOTE: which entity types these are is not known.
    constexpr uint32_t kSeeThroughTypes0 = 0xFFC06800u;
    constexpr uint32_t kSeeThroughTypes1 = 0x000000FDu;
    return (entity->typeBits[0] & kSeeThroughTypes0) != 0 || (entity->typeBits[1] & kSeeThroughTypes1) != 0;
}

} // namespace components
} // namespace sly

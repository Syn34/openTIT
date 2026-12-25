// openTIT - <Weapon> component (see WeaponComponent.h).
#include "ape/world/ApeBase.h"
#include "sly/components/WeaponComponent.h"

#include "sly/components/ComponentHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/entity/EntityDef.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/sys/ApeGeometry.h"

#include <cmath>

namespace sly {
namespace components {

namespace {

constexpr uint32_t kProjectileDefFlag = 0x2000u;
const ape::Matrix34 kIdentity{
    {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
constexpr uint32_t kAttachableDefFlag = 0x80u;
constexpr uint32_t kGadgetLibrary = 0x7719A548u;
// Level states of the first point's script.
constexpr uint32_t kLevelStates[3] = {ape::NameHash("shootEffect0"), ape::NameHash("shootEffect1"), ape::NameHash("shootEffect2")};

// The object was drawn in the last frame (only render objects are drawn).
bool DrawnThisFrame(const ape::world::ApeObj* object)
{
    const uint32_t type = object->GetType();
    if (type < ape::world::kObjType_FirstInstance || type >= ape::world::kObjType_EndRenderable)
        return true;
    return static_cast<const ape::world::ApeRenderObj*>(object)->IsDrawnThisFrame();
}

// Rotation (x, y, z, w) of XYZ Euler angles in radians.
ape::Quat QuatFromEuler(const ape::Vec3& angles)
{
    const float cx = ape::FastCos(angles.x * 0.5f), sx = ape::FastSin(angles.x * 0.5f);
    const float cy = ape::FastCos(angles.y * 0.5f), sy = ape::FastSin(angles.y * 0.5f);
    const float cz = ape::FastCos(angles.z * 0.5f), sz = ape::FastSin(angles.z * 0.5f);
    ape::Quat q;
    q.x = sy * sz * cx + cy * cz * sx;
    q.y = cz * sy * cx + cy * sz * sx;
    q.z = cy * sz * cx - cz * sy * sx;
    q.w = cy * cz * cx - sy * sz * sx;
    return q;
}

// Turns `frame` about the world up axis so that its y axis is up and its
// z axis points the same way on the ground plane (the y axis stands in for
// a z axis that is nearly vertical).
void KeepUpright(ape::Matrix34& frame)
{
    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 forward = frame.zAxis;
    if (std::fabs(ape::Vec3Dot(forward, up)) > 0.99f)
        forward = frame.yAxis;
    ape::Vec3 x;
    ape::Vec3Cross(x, up, forward);
    ape::Vec3Normalize(x);
    ape::Vec3 z;
    ape::Vec3Cross(z, x, up);
    ape::Vec3Normalize(z);
    frame.xAxis = {x.x, x.y, x.z, 0.0f};
    frame.yAxis = up;
    frame.zAxis = {z.x, z.y, z.z, 0.0f};
}

ape::ApeAnimScript* FindDefaultScript(uint32_t name)
{
    ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
    return library ? library->FindScript(name) : nullptr;
}

} // namespace

// @func 0x0025DE10 WeaponComponent::WeaponComponent
WeaponComponent::WeaponComponent(const WeaponComponentDesc* desc)
    : EntityComponent(desc), shots(sizeof(entity::Entity*))
{
    pointCount = desc->firePointCount;
    for (uint32_t i = 0; i < WeaponComponentDesc::kMaxFirePoints; ++i)
        points[i] = desc->firePoints[i];
    intervalMin = desc->intervalMin;
    intervalMax = desc->intervalMax;
    scatterRange = desc->scatterRange;
    fireOrder = desc->fireOrder;
    attachedDef = desc->hash404;
    maxShots = uint32_t(desc->value408);
    onlyWhenDrawn = desc->flag40C;
    // Ready to fire at once.
    interval = ComputeInterval();
    timer = interval;

    for (uint32_t i = 0; i < pointCount; ++i) {
        const WeaponFirePoint& point = points[i];
        entity::EntityDef* projectile = entity::FindEntityDef(point.projDefName);
        if (projectile && (projectile->classBits & kProjectileDefFlag) == 0)
            projectile = nullptr;
        if (!projectile && point.projDefName != 0)
            ape::TempFormat("Weapon projectile def '%s' is not a projectile.", ape::TempHexString(point.projDefName));
        Weapon& weapon = weapons[weaponCount++];
        weapon.projectile = projectile;
        weapon.scriptA = FindDefaultScript(point.hash54);
        weapon.scriptB = FindDefaultScript(point.hash58);
        weapon.object = nullptr;
        weapon.bone = -1;
        if (owner) {
            weapon.object = entity::EntityFindObject(owner, point.hash50);
            if (!weapon.object)
                weapon.bone = owner->FindBone(point.hash50);
        }
        weapon.attachPoint = nullptr;
        weapon.speedOverride = 0.0f;
    }
    if (fireOrder == kOrder_Random && weaponCount != 0)
        nextWeapon = uint32_t(ape::RandomInt(ape::g_gameRandom, 0, int(weaponCount) - 1));
    if (owner && owner->object)
        ownerObject = owner->object;

    // The entity that follows the weapon (an attachable definition).
    if (attachedDef != 0) {
        entity::EntityDef* def = entity::FindEntityDef(attachedDef);
        if (def && (def->classBits & kAttachableDefFlag) != 0) {
            entity::EntityPlacement placement(nullptr, def);
            attached = entity::SpawnFromDef(def, placement);
        }
    }
}

// @func 0x00294540 WeaponComponent::~WeaponComponent
// @func 0x00294700 WeaponComponent::~WeaponComponent (deleting)
WeaponComponent::~WeaponComponent()
{
    if (target) {
        target->Release(false);
        target = nullptr;
    }
    for (entity::Entity* shot : shots)
        shot->Release(false);
    if (attached && (attached->flags & entity::kEnt_Alive))
        attached->Release(true);
    attached = nullptr;
}

// @func 0x00294748 WeaponComponent::OnOwnerSpawned
void WeaponComponent::OnOwnerSpawned(entity::Entity* newOwner)
{
    (void)newOwner;
    if (ownerGroup == 0 && owner)
        ownerGroup = owner->GetRenderId();
}

// @func 0x0025DD60 WeaponComponent::ComputeInterval
float WeaponComponent::ComputeInterval()
{
    const float low = intervalMinOverride > 0.0f ? intervalMinOverride : intervalMin;
    const float high = intervalMaxOverride > 0.0f ? intervalMaxOverride : intervalMax;
    return (high - low) * ape::RandomUnit(ape::g_gameRandom) + low;
}

// @func 0x00296328 WeaponComponent::Update
void WeaponComponent::Update(float dt)
{
    if (weaponCount == 0 || pointCount == 0)
        return;
    // Finished projectiles leave the count.
    for (uint32_t i = 0; i < shots.Count();) {
        entity::Entity* const shot = shots[i];
        if (shot->IsAlive() && !ProjectileFinished(shot)) {
            ++i;
            continue;
        }
        shots.RemoveAt(i);
        shot->Release(false);
    }
    timer = ape::Clamp(timer + dt, 0.0f, interval);
    if (interval <= 0.0f)
        timer = 0.0f;

    const bool hidden = onlyWhenDrawn && owner && owner->object && !DrawnThisFrame(owner->object);
    const bool wantsToFire = (flags & (kFlag_FireOnce | kFlag_Firing)) != 0;
    if (wantsToFire && interval > 0.0f && timer >= interval && !hidden &&
        (maxShots == 0 || shots.Count() < maxShots)) {
        if (fireOrder == kOrder_All) {
            for (uint32_t i = 0; i < weaponCount; ++i)
                Fire(i, nullptr);
        } else {
            Fire(nextWeapon, nullptr);
        }
        timer = 0.0f;
        flags &= ~uint32_t(kFlag_FireOnce);
        interval = ComputeInterval();
        if ((flags & kFlag_KeepTarget) == 0) {
            if (target) {
                target->Release(false);
                target = nullptr;
            }
            flags &= ~uint32_t(kFlag_KeepTarget);
        }
        if (fireOrder == kOrder_Sequential && weaponCount != 0)
            nextWeapon = (nextWeapon + 1) % weaponCount;
        else if (fireOrder == kOrder_Random)
            nextWeapon = uint32_t(ape::RandomInt(ape::g_gameRandom, 0, int(weaponCount) - 1));
    }
    if (attached)
        attached->SetTransform(AttachedTransform());
}

// @func 0x00296758 WeaponComponent::SetTarget
void WeaponComponent::SetTarget(entity::Entity* newTarget, bool keep)
{
    if (target == newTarget)
        return;
    if (target)
        target->Release(false);
    target = newTarget;
    if (!newTarget) {
        flags &= ~uint32_t(kFlag_KeepTarget);
    } else {
        flags = (flags & ~uint32_t(kFlag_KeepTarget)) | (keep ? uint32_t(kFlag_KeepTarget) : 0u);
        newTarget->AddRef();
    }
}

// @func 0x00296810 WeaponComponent::FireAt
void WeaponComponent::FireAt(entity::Entity* at, uint32_t point)
{
    Fire(point, at);
}

// @func 0x00296840 WeaponComponent::SetVariant
void WeaponComponent::SetVariant(int32_t variant)
{
    for (uint32_t i = 0; i < weaponCount; ++i) {
        WeaponFirePoint& point = points[i];
        if (point.range84[0] != 0.0f || point.range84[1] != 0.0f)
            point.value8C = variant;
    }
}

// @func 0x00296898 WeaponComponent::Variant
int32_t WeaponComponent::Variant() const
{
    for (uint32_t i = 0; i < weaponCount; ++i) {
        const WeaponFirePoint& point = points[i];
        if (point.range84[0] != 0.0f || point.range84[1] != 0.0f)
            return point.value8C;
    }
    return 0;
}

// @func 0x002971BC WeaponComponent::SetLevel
// NOTE: the console runs the state change on a throwaway instance of the
// first point's script.
void WeaponComponent::SetLevel(uint32_t level)
{
    flags = (flags & ~(0xFFu << kLevelShift)) | ((level & 0xFFu) << kLevelShift);
    auto* script = new ape::ApeAnimScriptInstance(weapons[0].scriptA);
    if (level < 3)
        script->SetStateAndUpdate(kLevelStates[level]);
    delete script;
}

// @func 0x002972C0 WeaponComponent::RefreshAttachPoints
void WeaponComponent::RefreshAttachPoints()
{
    for (uint32_t i = 0; i < weaponCount; ++i) {
        Weapon& weapon = weapons[i];
        if (!weapon.object && weapon.bone == -1 && !weapon.attachPoint)
            weapon.attachPoint = owner->Slot70(points[i].hash50);
    }
}

// @func 0x002973B8 WeaponComponent::SetPointScript
void WeaponComponent::SetPointScript(uint32_t scriptName, uint32_t point)
{
    ape::ApeAnimScript* script = nullptr;
    if (scriptName != 0) {
        script = FindDefaultScript(scriptName);
        if (!script) {
            if (ape::ApeAnimScriptLibrary* gadgets = ape::ApeAnimScriptLibrary::Get(kGadgetLibrary))
                script = gadgets->FindScript(scriptName);
        }
    }
    weapons[point].scriptB = script;
}

// @func 0x00250AF0 WeaponComponent::AimFrame
bool WeaponComponent::AimFrame(ape::Matrix34& out, uint32_t point, entity::Entity* at) const
{
    if (!at)
        at = target;
    if (flags & kFlag_FireAlways) {
        if (owner)
            out = owner->transform;
        out.translation = aimPoint;
        return false;
    }
    if (!at)
        return false;
    out = at->transform;
    out.translation = at->GetAimPoint();
    const WeaponFirePoint& setup = points[point];
    // Lead the target on the ground plane, at most value78 metres.
    if (setup.leadTime > 0.0f && setup.value78 > 0.0f) {
        const ape::Vec3 velocity = at->GetVelocity();
        ape::Vec3 lead{velocity.x * setup.leadTime, 0.0f, velocity.z * setup.leadTime, 0.0f};
        const float lengthSq = lead.x * lead.x + lead.z * lead.z;
        if (setup.value78 * setup.value78 < lengthSq) {
            const float scale = setup.value78 / std::sqrt(lengthSq);
            lead = {lead.x * scale, 0.0f, lead.z * scale, 0.0f};
        }
        out.translation = {out.translation.x + lead.x, out.translation.y, out.translation.z + lead.z, 0.0f};
    }
    // Onto the ground below: a ray from value7C above to value80 below.
    if (setup.flag30) {
        const ape::Vec3 from{out.translation.x, out.translation.y + setup.value7C, out.translation.z, 0.0f};
        const ape::Vec3 to{out.translation.x, out.translation.y + setup.value80, out.translation.z, 0.0f};
        constexpr uint32_t kGroundRayFilter = 5;   // collision layer 5
        physics::RayHit hit;
        if (physics::CastRayClosest(from, to, kGroundRayFilter, hit))
            out.translation.y = from.y + (to.y - from.y) * hit.fraction;
    }
    return true;
}

// @func 0x00755890 WeaponComponent::SetAimPoint
void WeaponComponent::SetAimPoint(const ape::Vec3* point)
{
    if (!point) {
        flags &= ~uint32_t(kFlag_FireAlways);
        return;
    }
    flags |= kFlag_FireAlways;
    aimPoint = {point->x, point->y, point->z, aimPoint.pad};
}

// @func 0x007558E0 WeaponComponent::NextMuzzleFrame
ape::Matrix34 WeaponComponent::NextMuzzleFrame() const
{
    ape::Matrix34 aim = ape::world::kWorldIdentity;
    Shot shot;
    shot.frame = ape::world::kWorldIdentity;
    shot.aim = &aim;
    MuzzleFrame(shot, nextWeapon, nullptr);
    return shot.frame;
}

// @func 0x00294DD0 WeaponComponent::PlayPointScript
void WeaponComponent::PlayPointScript(ape::Matrix34& aim, bool& aimReady, uint32_t point, ape::ApeAnimScript* script,
                                      ape::world::ApeObj* object, entity::Entity* at)
{
    if (!script)
        return;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    auto bindObject = [instance](uint32_t name, ape::world::ApeObj* value) {
        ape::ApeAnimScriptVar* var = instance->FindVar(name);
        if (var && var->GetType() == ape::AnimScriptVarType::Object)
            static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(value);
        return var;
    };
    if (ownerObject)
        bindObject(0x0027469Eu, ownerObject);
    if (owner) {
        if (ape::ApeAnimScriptVar* var = bindObject(ape::NameHash("owner"), owner->object)) {
            if (var->GetType() == ape::AnimScriptVarType::Object)
                static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetAnimController(owner->animController);
        }
    }
    bindObject(ape::NameHash("projFireFromPart"), object);
    if (at) {
        ape::ApeAnimScriptVar* var = instance->FindVar(ape::NameHash("LaunchTarget"));
        if (var && var->GetType() == ape::AnimScriptVarType::Matrix) {
            if (!aimReady) {
                AimFrame(aim, point, at);
                aimReady = true;
            }
            static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(aim);
        }
    }
    if (ape::ApeAnimScriptVar* var = instance->FindVar(ape::NameHash("HasTarget"))) {
        if (var->GetType() == ape::AnimScriptVarType::Int)
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(at != nullptr ? 1 : 0);
    }
    const uint32_t level = (flags >> kLevelShift) & 0xFFu;
    if (level != 0) {
        ape::ApeAnimScriptVar* var = instance->FindVar(ape::NameHash("ShootEffect"));
        if (var && var->GetType() == ape::AnimScriptVarType::Int)
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(int32_t(level));
    }
    instance->SetRemoveWhenFinished(true);
    ape::ApeAnimScriptInstance::Register(instance);
}

void WeaponComponent::TrackShot(entity::Entity* shot)
{
    if (!shot)
        return;
    ProjectileSetTag(shot, projectileTag);
    if (maxShots == 0)
        return;
    // NOTE: the console keeps no reference: a shot that is gone before the next look at it stays counted for as
    // long as its memory seems to be a live one, and enough of them stop the weapon for good.
    shot->AddRef();
    shots.PushBack(shot);
}

// @func 0x00295268 WeaponComponent::Fire
void WeaponComponent::Fire(uint32_t point, entity::Entity* at)
{
    const Weapon& weapon = weapons[point];
    const WeaponFirePoint& setup = points[point];
    if (preShotCallback)
        preShotCallback(owner);
    if (!at)
        at = target;

    ape::Matrix34 aim{};
    bool aimReady = false;
    PlayPointScript(aim, aimReady, point, weapon.scriptA, weapon.object, at);
    PlayPointScript(aim, aimReady, point, weapon.scriptB, weapon.object, at);
    Shot shot;
    shot.frame = kIdentity;
    shot.aim = &aim;
    shot.aimReady = aimReady;
    MuzzleFrame(shot, point, nullptr);
    aimReady = shot.aimReady;
    const ape::Matrix34 muzzle = shot.frame;
    const ape::Vec3 direction = muzzle.zAxis;
    const int32_t spread = setup.value8C;

    // One shot, or a fan of `spread` shots turned about the up axis from the
    // first angle to the second.
    auto fan = [&](entity::Entity* homingTarget) {
        for (int32_t i = 0; i < spread; ++i) {
            const float t = spread > 1 ? float(i) / float(spread - 1) : 0.0f;
            const float angle = (t * setup.range84[1] + (1.0f - t) * setup.range84[0]) * 0.017453292f;
            // NOTE: the console builds the quaternion from the full angle
            // (so the turn is twice the configured one).
            const ape::Quat turn{0.0f, ape::FastSin(angle), 0.0f, ape::FastCos(angle)};
            ape::Matrix34 rotation;
            ape::Matrix34FromQuat(rotation, turn, {0.0f, 0.0f, 0.0f, 0.0f});
            ape::Matrix34 frame;
            ape::Matrix34MulRotationKeepTranslation(frame, rotation, muzzle);
            TrackShot(SpawnHomingProjectile(shot.speed, weapon.projectile, owner, frame, frame.zAxis, ownerGroup,
                                            homingTarget, nullptr));
        }
    };

    const bool liveTarget = at && at->IsAlive();
    if (!(flags & kFlag_FireAlways) && !liveTarget) {
        // No one to aim at: a dead target is let go, the shot goes straight.
        if (target && !target->IsAlive()) {
            target->Release(false);
            target = nullptr;
            flags &= ~uint32_t(kFlag_KeepTarget);
        }
        if (!setup.requireTarget && weapon.projectile) {
            if (spread == 0) {
                const ape::Matrix34 follow = AttachedTransform();
                entity::Entity* fired = SpawnHomingProjectile(shot.speed, weapon.projectile, owner, muzzle, direction,
                                                             ownerGroup, nullptr, attached ? nullptr : &follow);
                TrackShot(fired);
            } else {
                fan(nullptr);
            }
        }
    } else if (weapon.projectile) {
        switch (setup.launchType) {
        case 1:
        case 2:
            TrackShot(SpawnLaunchedProjectile(setup.launchType, this, point, at, muzzle, shot.speed));
            break;
        case 3:
            if (spread == 0)
                TrackShot(SpawnHomingProjectile(shot.speed, weapon.projectile, owner, muzzle, direction, ownerGroup, at,
                                                nullptr));
            else
                fan(at);
            break;
        default: {
            // A plain shot: from the muzzle at the aim point.
            ape::Matrix34 frame{};
            AimFrame(frame, point, at);
            ape::Vec3 way = muzzle.zAxis;
            if (flags & kFlag_AimAtTarget)
                way = {frame.translation.x - muzzle.translation.x, frame.translation.y - muzzle.translation.y,
                       frame.translation.z - muzzle.translation.z, 0.0f};
            const float lengthSq = ape::Vec3LengthSq(way);
            if (lengthSq >= 1e-05f) {
                const float inverse = 1.0f / std::sqrt(lengthSq);
                way = {way.x * inverse, way.y * inverse, way.z * inverse, 0.0f};
            }
            TrackShot(SpawnHomingProjectile(shot.speed, weapon.projectile, owner, muzzle, way, ownerGroup, at, &frame));
            break;
        }
        }
    }
    if (shotCallback)
        shotCallback(owner);
}

// @func 0x00250F40 WeaponComponent::MuzzleFrame
void WeaponComponent::MuzzleFrame(Shot& shot, uint32_t point, const ape::Vec3* origin) const
{
    const Weapon& weapon = weapons[point];
    const WeaponFirePoint& setup = points[point];

    // Where the point fires from.
    ape::Matrix34 source;
    if (setup.flag31) {
        // Along the aim frame (worked out here unless a script did).
        if (!shot.aimReady) {
            AimFrame(*shot.aim, point, nullptr);
            shot.aimReady = true;
        }
        source = *shot.aim;
    } else if (weapon.object) {
        source = weapon.object->GetWorld();
    } else if (weapon.bone != -1) {
        source = owner->BoneTransform(weapon.bone, true, true);
    } else if (weapon.attachPoint) {
        source = AttachPointTransform(weapon.attachPoint);
    } else if (ownerObject) {
        source = ownerObject->GetWorld();
    } else {
        source = owner->transform;
    }
    if (setup.flattenMatrix)
        KeepUpright(source);
    if (origin)
        source.translation = {origin->x, origin->y, origin->z, source.translation.pad};

    // The point's own rotation, blended towards the second one as the owner
    // speeds up to value30.
    ape::Vec3 angles = setup.rot10;
    if (setup.value30 > 0.0f) {
        const float t = ape::Clamp(ape::Vec3Length(owner->GetVelocity()) / setup.value30, 0.0f, 1.0f);
        angles = {(1.0f - t) * angles.x + t * setup.rot20.x, (1.0f - t) * angles.y + t * setup.rot20.y,
                  (1.0f - t) * angles.z + t * setup.rot20.z, 0.0f};
    }
    ape::Matrix34 local;
    ape::Matrix34FromQuat(local, QuatFromEuler(angles), setup.offset);
    ape::world::Matrix34Mul(shot.frame, local, source);

    // Random scatter within +-scatterRange about each axis.
    if (ape::Vec3LengthSq(scatterRange) != 0.0f) {
        ape::Vec3 scatter;
        scatter.x = ape::RandomRange(-scatterRange.x, scatterRange.x, ape::g_gameRandom);
        scatter.y = ape::RandomRange(-scatterRange.y, scatterRange.y, ape::g_gameRandom);
        scatter.z = ape::RandomRange(-scatterRange.z, scatterRange.z, ape::g_gameRandom);
        scatter.pad = 0.0f;
        ape::Matrix34 turn;
        ape::Matrix34FromQuat(turn, QuatFromEuler(scatter), {0.0f, 0.0f, 0.0f, 0.0f});
        ape::Matrix34PreMultiply(shot.frame, turn);
    }

    // Launch speed: the weapon's override, the point's, else the projectile's.
    shot.speed = 0.0f;
    float speed = weapon.speedOverride > 0.0f ? weapon.speedOverride : setup.speedOverride;
    if (speed >= 0.0f)
        shot.speed = speed;
    else if (weapon.projectile)
        shot.speed = static_cast<const entity::PhysicalEntityDef*>(weapon.projectile)->field_DC;
    ape::Matrix34NormalizeAxes(shot.frame);
}

// @func 0x002947F8 WeaponComponent::AttachedTransform
ape::Matrix34 WeaponComponent::AttachedTransform() const
{
    // Up to 40 m along the active point's muzzle.
    constexpr float kSightRange = 40.0f;
    constexpr int kMaxHits = 4;
    ape::Matrix34 aim{};
    Shot shot;
    shot.frame = kIdentity;
    shot.aim = &aim;
    MuzzleFrame(shot, nextWeapon, nullptr);
    const ape::Vec3 start = shot.frame.translation;
    const ape::Vec3 end{start.x + kSightRange * shot.frame.zAxis.x, start.y + kSightRange * shot.frame.zAxis.y,
                        start.z + kSightRange * shot.frame.zAxis.z, 0.0f};

    // The first hit that is not the owner, skipping the non-blocking
    // collision layers (5, 6 and 16 on).
    // NOTE: the console takes the hits in the all-hits collector's order.
    physics::RayHit hits[kMaxHits];
    const int count = physics::CastRayAll(start, end, hits, kMaxHits);
    float fraction = -1.0f;
    for (int i = 0; i < count; ++i) {
        const uint32_t layer = hits[i].collisionLayer;
        if (layer >= 16 || layer == 5 || layer == 6)
            continue;
        if (hits[i].entity && hits[i].entity == owner)
            continue;
        fraction = hits[i].fraction;
        break;
    }

    ape::Matrix34 out = kIdentity;
    if (fraction > 0.0f)
        out.translation = {start.x + (end.x - start.x) * fraction, start.y + (end.y - start.y) * fraction,
                           start.z + (end.z - start.z) * fraction, 0.0f};
    else
        out.translation = end;
    return out;
}

// The shared body of LaunchDirection / ShotDirection (`shotRules` picks the
// latter's fallbacks).
bool WeaponComponent::SolveShotDirection(ape::Vec3& out, entity::Entity* at, uint32_t point, bool shotRules) const
{
    const WeaponFirePoint& setup = points[point];
    ape::Matrix34 aim = kIdentity;
    Shot shot;
    shot.frame = kIdentity;
    shot.aim = &aim;
    shot.speed = 0.0f;
    shot.aimReady = false;
    MuzzleFrame(shot, point, nullptr);
    if (!at)
        at = target;
    const ape::Matrix34& muzzle = shot.frame;
    if (!(flags & kFlag_FireAlways) && !(at && (at->flags & entity::kEnt_Alive))) {
        if (!shotRules)
            return false;
        out = muzzle.zAxis;
        return true;
    }

    auto makeLaunch = [&](entity::ProjectileLaunch& launch) {
        launch.def = weapons[point].projectile;
        launch.owner = owner;
        launch.muzzle = muzzle;
        launch.target = at;
        launch.targetOffset = {0.0f, 0.0f, 0.0f, 0.0f};
        launch.group = ownerGroup;
    };
    switch (setup.launchType) {
    case 1: {   // aimed: the elevation is the override, else the point's
        if (!weapons[point].projectile)
            return false;
        entity::ProjectileLaunch launch;
        makeLaunch(launch);
        launch.angleOrSpeed = field_4D4 > 0.0f ? field_4D4 : setup.aimed.launchAngle;
        launch.maxRange = setup.aimed.maxRange;
        launch.leadTarget = setup.aimed.predictPos;
        entity::LaunchSolution solution;
        if (!entity::SolveAimedLaunch(solution, launch))
            return false;
        out = solution.direction;
        return true;
    }
    case 2: {   // direct, at the muzzle speed
        if (!weapons[point].projectile)
            return false;
        entity::ProjectileLaunch launch;
        makeLaunch(launch);
        launch.angleOrSpeed = shot.speed;
        launch.leadTarget = setup.direct.predictPos;
        launch.highArc = setup.direct.flag1;
        return entity::SolveDirectLaunch(out, launch);
    }
    case 3:
        return false;
    default: {   // towards the aim frame
        // NOTE: the console reads the aim from a separate frame that only
        // AimFrame fills; when the muzzle already worked the aim out it
        // reads that frame unset. The port uses the shared aim frame.
        if (!shot.aimReady)
            AimFrame(aim, point, at);
        ape::Vec3 direction = {aim.translation.x - muzzle.translation.x, aim.translation.y - muzzle.translation.y,
                               aim.translation.z - muzzle.translation.z, 0.0f};
        const float lengthSq = ape::Vec3LengthSq(direction);
        if (lengthSq >= 1e-05f) {
            const float inverse = 1.0f / std::sqrt(lengthSq);
            direction = {direction.x * inverse, direction.y * inverse, direction.z * inverse, 0.0f};
        }
        out = direction;
        if (shotRules && !(flags & kFlag_AimAtTarget))
            out = muzzle.zAxis;
        return true;
    }
    }
}

// @func 0x00296910 WeaponComponent::LaunchDirection
bool WeaponComponent::LaunchDirection(ape::Vec3& out, entity::Entity* at) const
{
    return SolveShotDirection(out, at, nextWeapon, false);
}

// @func 0x00296D48 WeaponComponent::ShotDirection
bool WeaponComponent::ShotDirection(ape::Vec3& out, entity::Entity* at, uint32_t point) const
{
    return SolveShotDirection(out, at, point, true);
}

} // namespace components
} // namespace sly

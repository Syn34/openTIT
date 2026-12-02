// openTIT - <Weapon> component (see WeaponComponent.h).
#include "sly/components/WeaponComponent.h"

#include "sly/components/ComponentHooks.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/entity/EntityDef.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"

#include <cmath>

namespace sly {
namespace components {

namespace {

constexpr uint32_t kProjectileDefFlag = 0x2000u;
constexpr uint32_t kAttachableDefFlag = 0x80u;
constexpr uint32_t kGadgetLibrary = 0x7719A548u;
// Level states of the first point's script.
constexpr uint32_t kLevelStates[3] = {0x5611CBE0u, 0x5611CBE1u, 0x5611CBE2u};

// The object was drawn in the last frame (only render objects are drawn).
bool DrawnThisFrame(const ape::world::ApeObj* object)
{
    const uint32_t type = object->GetType();
    if (type < ape::world::kObjType_FirstInstance || type >= ape::world::kObjType_EndRenderable)
        return true;
    return static_cast<const ape::world::ApeRenderObj*>(object)->IsDrawnThisFrame();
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
        if (ProjectileFinished(shots[i]))
            shots.RemoveAt(i);
        else
            ++i;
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
        if (fireOrder == kOrder_Sequential)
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
        float fraction = 0.0f;
        // NOTE: the console casts against the whole world (0x0092E2E8); the
        // use of the hit is in an undecoded block, taken here to be the aim.
        if (levels::ai::PhysicsRayCastStatic(from, to, fraction))
            out.translation.y = from.y + (to.y - from.y) * fraction;
    }
    return true;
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
        if (ape::ApeAnimScriptVar* var = bindObject(0x0481FA93u, owner->object)) {
            if (var->GetType() == ape::AnimScriptVarType::Object)
                static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetField24(0);   // NOTE: the console stores the owner's animation controller
        }
    }
    bindObject(0x957356B0u, object);
    if (at) {
        ape::ApeAnimScriptVar* var = instance->FindVar(0x03CBAB04u);
        if (var && var->GetType() == ape::AnimScriptVarType::Matrix) {
            if (!aimReady) {
                AimFrame(aim, point, at);
                aimReady = true;
            }
            static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(aim);
        }
    }
    if (ape::ApeAnimScriptVar* var = instance->FindVar(0xCD22388Bu)) {
        if (var->GetType() == ape::AnimScriptVarType::Int)
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(at != nullptr ? 1 : 0);
    }
    const uint32_t level = (flags >> kLevelShift) & 0xFFu;
    if (level != 0) {
        ape::ApeAnimScriptVar* var = instance->FindVar(0x9FADFE50u);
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
    if (maxShots != 0)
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
    ape::Matrix34 muzzle{};
    SkinWeaponMuzzle(this, muzzle, point);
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
            TrackShot(SpawnHomingProjectile(0.0f, weapon.projectile, owner, frame, frame.zAxis, ownerGroup,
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
                entity::Entity* shot = SpawnHomingProjectile(0.0f, weapon.projectile, owner, muzzle, direction,
                                                             ownerGroup, nullptr, attached ? nullptr : &follow);
                TrackShot(shot);
            } else {
                fan(nullptr);
            }
        }
    } else if (weapon.projectile) {
        switch (setup.launchType) {
        case 1:
        case 2:
            TrackShot(SpawnLaunchedProjectile(setup.launchType, this, point, at));
            break;
        case 3:
            if (spread == 0)
                TrackShot(SpawnHomingProjectile(0.0f, weapon.projectile, owner, muzzle, direction, ownerGroup, at,
                                                nullptr));
            else
                fan(at);
            break;
        default: {
            // Aimed at the target's frame.
            ape::Matrix34 frame{};
            AimFrame(frame, point, at);
            TrackShot(SpawnHomingProjectile(0.0f, weapon.projectile, owner, muzzle, frame.zAxis, ownerGroup, at,
                                            &frame));
            break;
        }
        }
    }
    if (shotCallback)
        shotCallback(owner);
}

// TODO(0x002947F8 WeaponComponent::AttachedTransform): undecodable vector
// code; the owner's frame stands in.
ape::Matrix34 WeaponComponent::AttachedTransform() const
{
    return owner ? owner->transform : ape::Matrix34{};
}

} // namespace components
} // namespace sly

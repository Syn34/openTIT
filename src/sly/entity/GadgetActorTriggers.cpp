// openTIT - Sound actors that carry trigger volumes: DamageVolumeActor (damage
// triggers) and WindVolumeActor (wind triggers). Each of the six volumes of
// the definition (or, for B16DB0, of the placement) with a non-zero size gets
// a phantom and a trigger entity named "<actor>_trgNN"; the volumes sit on a
// bone or world object of the actor, or on the actor itself.
#include "sly/entity/ActorEntities.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/GameMath.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/TriggerEnv.h"

#include <cfloat>
#include <cmath>

namespace sly {
namespace entity {

namespace {

constexpr float kSizeEpsilon = 1e-5f;

ape::Vec3 TransformPoint(const ape::Matrix34& m, const ape::Vec3& p)
{
    ape::Vec3 out;
    out.x = p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x;
    out.y = p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y;
    out.z = p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z;
    out.pad = 0.0f;
    return out;
}

// A volume is only built when its half extents are not all zero.
bool HasSize(const ape::Vec3& halfExtents)
{
    return std::fabs(halfExtents.x) >= kSizeEpsilon || std::fabs(halfExtents.y) >= kSizeEpsilon ||
           std::fabs(halfExtents.z) >= kSizeEpsilon;
}

// Transform of a volume: the attach point (object, bone or the actor), moved
// to the volume's offset and turned by its orientation.
template <class Volume>
ape::Matrix34 AttachedVolumeTransform(const Entity& actor, const Volume& volume, ape::world::ApeObj* object, int bone)
{
    ape::Matrix34 local;
    ape::Matrix34FromQuat(local, volume.rotation, ape::Vec3{});
    ape::Matrix34 out;
    if (object)
        out = object->GetWorld();
    else if (bone != -1)
        out = actor.BoneTransform(bone, true, true);
    else
        out = actor.transform;
    out.translation = TransformPoint(out, volume.offsetPos);
    ape::Matrix34PreMultiply(out, local);
    ape::Matrix34NormalizeAxes(out);
    return out;
}

// Finds the bone (or, failing that, the world object) a volume sits on.
template <class Record>
void ResolveAttachPoint(Entity& actor, uint32_t name, Record& record)
{
    record.attachObject = nullptr;
    record.attachBone = -1;
    if (name == 0)
        return;
    record.attachBone = actor.FindBone(name);
    if (record.attachBone != -1)
        return;
    record.attachObject = EntityFindObject(&actor, name);
    if (!record.attachObject)
        (void)ape::TempHexString(name);   // the release build's warning prints nothing
}

// The trigger volume of a box: axis-aligned around the transformed corners,
// or a box shape at the transform.
objects::TriggerVolume* CreateVolume(const ape::Vec3& halfExtents, const ape::Matrix34& transform, bool aabb)
{
    if (!aabb)
        return CreateBoxTriggerVolume(halfExtents, transform);
    ape::Aabb box;
    box.min = { FLT_MAX, FLT_MAX, FLT_MAX, 0.0f };
    box.max = { -FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f };
    for (int corner = 0; corner < 8; ++corner) {
        const ape::Vec3 local = { (corner & 1) ? -halfExtents.x : halfExtents.x,
                                  (corner & 2) ? -halfExtents.y : halfExtents.y,
                                  (corner & 4) ? -halfExtents.z : halfExtents.z, 0.0f };
        const ape::Vec3 p = TransformPoint(transform, local);
        box.min.x = std::fmin(box.min.x, p.x);
        box.min.y = std::fmin(box.min.y, p.y);
        box.min.z = std::fmin(box.min.z, p.z);
        box.max.x = std::fmax(box.max.x, p.x);
        box.max.y = std::fmax(box.max.y, p.y);
        box.max.z = std::fmax(box.max.z, p.z);
    }
    return CreateAabbTriggerVolume(box);
}

// Moves every trigger whose `follows(index)` holds to its volume's transform.
template <class Actor, class Follows>
void PlaceTriggers(Actor& actor, Follows follows)
{
    for (int i = 0; i < 6; ++i) {
        Entity* trigger = actor.tracked[i].entity;
        if (follows(i) && trigger)
            trigger->SetTransform(actor.VolumeTransform(i));
    }
}

} // namespace

// -- DamageVolumeActor ------------------------------------------------------------------

// @func 0x001C6528 DamageVolumeActorDef::Spawn
Entity* DamageVolumeActorDef::Spawn(EntityPlacement* placement)
{
    objects::DamageVolumeActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x80000u;
    for (int i = 0; i < 7; ++i)
        desc.slotTimes[i] = slotSounds[i].duration;
    desc.activationSpln = activationSpln;
    desc.activationTrigger = activationTrigger;
    desc.detectRadius = detectRadius;
    desc.activationRadius = activationRadius;
    if (options & (1u << 22))
        desc.flags_2E0 |= 1u << 30;
    desc.typeBits[1] |= 0x400000u;
    placement->FillInstanceDesc(desc);
    auto* actor = new DamageVolumeActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001C5A80 DamageVolumeActor::DamageVolumeActor
DamageVolumeActor::DamageVolumeActor(const objects::DamageVolumeActorInstanceDesc& desc)
    : GadgetActor(desc), attachedName(desc.activationTrigger), splineName(desc.activationSpln),
      rangeSqA(desc.detectRadius >= 0.0f ? desc.detectRadius * desc.detectRadius : -1.0f),
      holdTime(desc.activationRadius >= 0.0f ? desc.activationRadius * desc.activationRadius : -1.0f)
{
    const auto* d = static_cast<const DamageVolumeActorDef*>(desc.def);
    occupancyFlags &= 0x03FFFFFFu;
    if (desc.flags_2E0 & (1u << 30))
        occupancyFlags |= kOccupancy_Bit26;

    // The placement's volumes replace the definition's when it gave any.
    const bool placed = (desc.flags_2E0 & (1u << 31)) != 0;
    auto volumeAt = [&](int i) -> const objects::DamageVolumeActorRecord& { return desc.records.records[i]; };
    for (int i = 0; i < DamageVolumeActorDef::kVolumeCount; ++i) {
        Tracked& record = tracked[i];
        record.phantom = nullptr;
        record.entity = nullptr;
        if (placed) {
            record.followAttach = volumeAt(i).isKeyframed;
            ResolveAttachPoint(*this, volumeAt(i).name, record);
        } else {
            record.followAttach = d->volumes[i].isKeyframed;
            ResolveAttachPoint(*this, d->volumes[i].partName, record);
        }
    }
    if ((d->options & ((1u << 30) | (1u << 29))) && splineName != 0)
        occupancyFlags |= kOccupancy_LookupPending;

    for (int i = 0; i < DamageVolumeActorDef::kVolumeCount; ++i) {
        const ape::Vec3& halfExtents = placed ? volumeAt(i).halfSize : d->volumes[i].halfSize;
        const bool aabb = placed ? volumeAt(i).isAabb : d->volumes[i].isAabb;
        const uint32_t reactType = placed ? volumeAt(i).reactType : d->volumes[i].reactType;
        if (!HasSize(halfExtents))
            continue;
        const ape::Matrix34 transform = VolumeTransform(i);
        Tracked& record = tracked[i];
        record.phantom = CreateVolume(halfExtents, transform, aabb);
        if (!record.phantom)
            continue;

        objects::DamageTriggerInstanceDesc triggerDesc(ape::TempFormat("%s_trg%02d", desc.name, i), nullptr);
        triggerDesc.typeBits[0] |= objects::kDefClass_DamageTrigger | 0x00400000u;
        triggerDesc.volume = record.phantom;
        triggerDesc.aabbVolume = aabb;
        triggerDesc.ownsVolume = false;
        triggerDesc.startEnabled = false;
        triggerDesc.playersOnly = false;
        triggerDesc.allEvents = false;
        triggerDesc.navObstacle = false;
        triggerDesc.rotation = d->angles;
        triggerDesc.reactType = reactType;
        triggerDesc.amount = d->damageAmount;
        triggerDesc.value2 = 0.0f;
        triggerDesc.knockback = d->knockbackImpulse;
        triggerDesc.flags[0] = (d->options & (1u << 26)) != 0;
        triggerDesc.flags[1] = (d->options & (1u << 25)) != 0;
        triggerDesc.flags[2] = false;
        triggerDesc.flags[3] = (d->options & (1u << 24)) != 0;
        triggerDesc.flags[4] = (d->options & (1u << 23)) != 0;
        objects::VolumeAddProperty(record.phantom, objects::kVolumeProp_ColFlags, (d->options >> 16) & 0x3Fu);

        auto* trigger = new objects::DamageTrigger(triggerDesc);
        record.entity = trigger;
        trigger->OnSpawn();
        objects::VolumeAddToWorld(record.phantom);
        trigger->SetTransform(transform);
        trigger->SetEnabled(false);
    }
}

// @func 0x001C5738 DamageVolumeActor::VolumeTransform
// NOTE: always the definition's volume, even when the placement supplied the volumes.
ape::Matrix34 DamageVolumeActor::VolumeTransform(int index) const
{
    const auto* d = static_cast<const DamageVolumeActorDef*>(def);
    const Tracked& record = tracked[index];
    return AttachedVolumeTransform(*this, d->volumes[index], record.attachObject, record.attachBone);
}

// @func 0x001C7C5C DamageVolumeActor::SetTransform
void DamageVolumeActor::SetTransform(const ape::Matrix34& m)
{
    ActorEntity::SetTransform(m);
    const auto* d = static_cast<const DamageVolumeActorDef*>(def);
    PlaceTriggers(*this, [d](int i) { return d->volumes[i].isKeyframed; });
}

// @func 0x001C7268 DamageVolumeActor::UpdatePlayerRange
void DamageVolumeActor::UpdatePlayerRange()
{
    if (!(holdTime > 0.0f))
        return;
    occupancyFlags &= ~kOccupancy_Bit29;
    for (int i = 0; i < PlayerCount(); ++i) {
        const Entity* player = PlayerEntity(i);
        if (!player)
            continue;
        const float dx = player->transform.translation.x - transform.translation.x;
        const float dy = player->transform.translation.y - transform.translation.y;
        const float dz = player->transform.translation.z - transform.translation.z;
        if (dx * dx + dy * dy + dz * dz <= holdTime) {
            occupancyFlags |= kOccupancy_Bit29;
            return;
        }
    }
}

// @func 0x001C78C8 DamageVolumeActor::Update
bool DamageVolumeActor::Update(float dt)
{
    if (!GadgetActor::Update(dt))
        return false;
    if (occupancyFlags & kOccupancy_LookupPending) {
        // The spline: the script's object variable of that name, a spline
        // instance under the world object, or a level spline.
        if (animScript)
            if (void* fromScript = ScriptVarSplineInstance(animScript, splineName))
                spline = fromScript;
        if (!spline)
            spline = FindSplineInHierarchy(object, splineName);
        if (!spline)
            spline = objects::FindSplineDef(splineName);
        occupancyFlags &= ~kOccupancy_LookupPending;
    }
    if (!(occupancyFlags & kOccupancy_AttachedLookedUp)) {
        // Only entities of type bit 22 can be attached.
        Entity* found = FindEntity(attachedName);
        attached = (found && (found->typeBits[0] & 0x400000)) ? found : nullptr;
        if (attached)
            attached->AddRef();
        occupancyFlags |= kOccupancy_AttachedLookedUp;
    }
    // NOTE: entity flag bit 9 (+0xAC), see WindVolumeActor::Update.
    if (flags & 0x00000200u)
        PlaceTriggers(*this, [this](int i) { return tracked[i].followAttach; });
    UpdateOccupancy();
    return true;
}

// @func 0x001C7348 DamageVolumeActor::UpdateOccupancy
// Bit 29 (occupied): with an attached trigger, someone inside it (the
// sequence resumes when that starts); else a player within the second
// range, or (with a spline) a player on that spline as a rail of kind 2-15
// together with definition options 29 (occupied on the rail) / 28 (off it),
// which also reset or restore the state timer. Bit 28: a player within the
// first range while unoccupied; its changes drive the script states.
void DamageVolumeActor::UpdateOccupancy()
{
    constexpr uint32_t kScript_Entered = 0x811462A2u;       // NOTE: names unknown
    constexpr uint32_t kScript_Left = 0xDCF3647Cu;
    constexpr uint32_t kScript_FreedNear = 0x6A8ADB82u;
    constexpr uint32_t kScript_FreedAway = 0xEE0D84CBu;
    const auto* d = static_cast<const DamageVolumeActorDef*>(def);
    if (!d)
        return;
    const bool wasOccupied = (occupancyFlags & kOccupancy_Bit29) != 0;
    if (attached) {
        const bool occupied = TriggerOccupantCount(attached) != 0;
        occupancyFlags = (occupancyFlags & ~kOccupancy_Bit29) | (occupied ? kOccupancy_Bit29 : 0u);
        if (!wasOccupied && occupied)
            ResumeSequence();
    } else if (!spline) {
        UpdatePlayerRange();
    } else {
        bool onRail = false;
        for (int i = 0; i < PlayerCount() && !onRail; ++i) {
            Entity* player = PlayerEntity(i);
            if (!player || !player->IsAlive() || !player->HasTypeBit(3))
                continue;
            if (EntityGetState(player, 0) != 3)
                continue;
            uint32_t kind = 0;
            if (static_cast<Character*>(player)->AttachedSpline(nullptr, nullptr, &kind) == spline &&
                kind >= 2 && kind <= 15)
                onRail = true;
        }
        if (!(occupancyFlags & kOccupancy_Bit29))
            UpdatePlayerRange();
        const int state = EntityGetState(this, 0);
        const bool optOnRail = (d->options & (1u << 29)) != 0;
        const bool optOffRail = (d->options & (1u << 28)) != 0;
        if (!(occupancyFlags & kOccupancy_Bit29)) {
            if ((optOnRail && onRail) || (optOffRail && !onRail)) {
                EntitySetStateTime(this, 0, 0.0f);
                occupancyFlags |= kOccupancy_Bit29;
            }
        } else if ((optOnRail && !onRail) || (optOffRail && onRail)) {
            if (state == 4)
                EntitySetStateTime(this, 0, d->triggerDelay);
            occupancyFlags &= ~kOccupancy_Bit29;
        }
    }

    if ((occupancyFlags & kOccupancy_Bit29) || !(rangeSqA > 0.0f))
        return;
    const bool wasNear = (occupancyFlags & kOccupancy_Bit28) != 0;
    occupancyFlags &= ~kOccupancy_Bit28;
    for (int i = 0; i < PlayerCount(); ++i) {
        const Entity* player = PlayerEntity(i);
        if (!player)
            continue;
        const float dx = player->transform.translation.x - transform.translation.x;
        const float dy = player->transform.translation.y - transform.translation.y;
        const float dz = player->transform.translation.z - transform.translation.z;
        if (dx * dx + dy * dy + dz * dz <= rangeSqA) {
            occupancyFlags |= kOccupancy_Bit28;
            break;
        }
    }
    const bool near = (occupancyFlags & kOccupancy_Bit28) != 0;
    if (!animScript)
        return;
    if (wasOccupied)
        animScript->SetStateAndUpdate(near ? kScript_FreedNear : kScript_FreedAway);
    else if (near != wasNear)
        animScript->SetStateAndUpdate(near ? kScript_Entered : kScript_Left);
}

// -- WindVolumeActor ------------------------------------------------------------------

// @func 0x001C96B8 WindVolumeActorDef::Spawn
Entity* WindVolumeActorDef::Spawn(EntityPlacement* placement)
{
    objects::GadgetActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[1] |= 0x80000u;
    for (int i = 0; i < 7; ++i)
        desc.slotTimes[i] = slotSounds[i].duration;
    desc.typeBits[1] |= 0x800000u;
    placement->FillInstanceDesc(desc);
    auto* actor = new WindVolumeActor(desc);
    actor->OnSpawn();
    return actor;
}

// @func 0x001C8DB8 WindVolumeActor::WindVolumeActor
// NOTE: the console builds the AABB phantoms with the definition's
// collision filter (+0x190, always 22); the port's volume factory picks the
// trigger default.
WindVolumeActor::WindVolumeActor(const objects::GadgetActorInstanceDesc& desc) : GadgetActor(desc)
{
    const auto* d = static_cast<const WindVolumeActorDef*>(desc.def);
    for (int i = 0; i < WindVolumeActorDef::kVolumeCount; ++i) {
        tracked[i].phantom = nullptr;
        tracked[i].entity = nullptr;
        ResolveAttachPoint(*this, d->volumes[i].partName, tracked[i]);
    }

    // A wind trigger for every volume with a size, disabled until the
    // actor's states turn it on.
    for (int i = 0; i < WindVolumeActorDef::kVolumeCount; ++i) {
        const WindVolumeActorDef::Volume& volume = d->volumes[i];
        if (!HasSize(volume.halfSize))
            continue;
        const ape::Matrix34 transform = VolumeTransform(i);
        Tracked& record = tracked[i];
        record.phantom = CreateVolume(volume.halfSize, transform, volume.isAabb);
        if (!record.phantom)
            continue;

        objects::WindTriggerInstanceDesc triggerDesc(ape::TempFormat("%s_trg%02d", desc.name, i), nullptr);
        triggerDesc.typeBits[0] |= 0x00400000u;
        triggerDesc.typeBits[1] |= 0x2u;   // wind trigger type bit
        triggerDesc.volume = record.phantom;
        triggerDesc.aabbVolume = volume.isAabb;
        triggerDesc.ownsVolume = false;
        triggerDesc.startEnabled = false;
        triggerDesc.playersOnly = false;
        triggerDesc.allEvents = false;
        triggerDesc.navObstacle = false;
        triggerDesc.field_9C = 0;
        triggerDesc.windType = volume.field_44;
        triggerDesc.field_A4 = volume.field_50;
        triggerDesc.rampUp = volume.rampUp;
        triggerDesc.rampDown = volume.rampDown;
        triggerDesc.resistance = volume.resistance;

        auto* trigger = new objects::WindTrigger(triggerDesc);
        record.entity = trigger;
        trigger->OnSpawn();
        objects::VolumeAddToWorld(record.phantom);
        trigger->SetTransform(transform);
        trigger->SetEnabled(false);
    }
}

// @func 0x001C8A74 WindVolumeActor::VolumeTransform
ape::Matrix34 WindVolumeActor::VolumeTransform(int index) const
{
    const auto* d = static_cast<const WindVolumeActorDef*>(def);
    const Tracked& record = tracked[index];
    return AttachedVolumeTransform(*this, d->volumes[index], record.attachObject, record.attachBone);
}

// @func 0x001C9C18 WindVolumeActor::SetTransform
void WindVolumeActor::SetTransform(const ape::Matrix34& m)
{
    ActorEntity::SetTransform(m);
    const auto* d = static_cast<const WindVolumeActorDef*>(def);
    PlaceTriggers(*this, [d](int i) { return d->volumes[i].isKeyframed; });
}

// @func 0x001C9A28 WindVolumeActor::Update
bool WindVolumeActor::Update(float dt)
{
    if (!GadgetActor::Update(dt))
        return false;
    // NOTE: entity flag bit 9 (+0xAC) is set while the actor is carried by
    // something else; its volumes then follow every frame.
    if (flags & 0x00000200u) {
        const auto* d = static_cast<const WindVolumeActorDef*>(def);
        PlaceTriggers(*this, [d](int i) { return d->volumes[i].isKeyframed; });
    }
    return true;
}

} // namespace entity
} // namespace sly

// openTIT - The gadget turret sound actor (SoundActorB17270, see
// ActorEntities.h): weapon swap, update, range checks and aiming.
#include "sly/entity/ActorEntities.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/ActorHooks.h"

#include "sly/components/CombatComponent.h"
#include "sly/components/TargetingComponent.h"
#include "sly/components/WeaponComponent.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/PhysicsHooks.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kTypeBit_Trigger = 22;
constexpr uint32_t kTypeBit_Scripted = 1;
constexpr uint32_t kEvent_TurretSpotted = 3;   // NOTE: the event built by 0x00464F88
const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}

// `world` expressed in the space of the orthonormal frame `parent`.
ape::Matrix34 RelativeTo(const ape::Matrix34& parent, const ape::Matrix34& world)
{
    ape::Matrix34 out;
    ape::Matrix34InvRotateVector(out.xAxis, world.xAxis, parent);
    ape::Matrix34InvRotateVector(out.yAxis, world.yAxis, parent);
    ape::Matrix34InvRotateVector(out.zAxis, world.zAxis, parent);
    ape::Matrix34InvTransformPoint(out.translation, world.translation, parent);
    return out;
}

// Gives a placed object the local transform that puts it at `world`.
void PlaceObject(ape::world::ApeObj* object, const ape::Matrix34& world)
{
    if (ape::world::ApeObj* parent = object->GetParent())
        object->m_local = RelativeTo(parent->GetWorld(), world);
    else
        object->m_local = world;
    object->MarkDirty();
}
} // namespace

// @func 0x001CC60C SoundActorB17270::SwapWeapon
bool SoundActorB17270::SwapWeapon(uint32_t componentName, float speed, float intervalMin, float intervalMax,
                                  float field4D4, bool forceReset)
{
    const bool swapped = Entity::SwapWeapon(componentName, speed, intervalMin, intervalMax, field4D4, forceReset);
    weapon = EntitySkin(this);
    return swapped;
}

// @func 0x001CC660 SoundActorB17270::Update
bool SoundActorB17270::Update(float dt)
{
    if (!SoundActor::Update(dt))
        return false;
    if (!def)
        return true;
    if (!(flags354 & 0x80)) {
        Entity* found = FindEntity(field_2F4);
        linked = found && found->HasTypeBit(kTypeBit_Trigger) ? found : nullptr;
        if (linked)
            linked->AddRef();
        flags354 |= 0x80;
    }
    // Players among the first kind of targets are told about the turret.
    if (EntityComponent* component = EntityComponent01(this)) {
        const auto* targeting = static_cast<const components::TargetingComponent*>(component);
        for (uint32_t kind = 0; kind < 2; ++kind) {
            Entity* target = targeting->NextTarget(kind, nullptr);
            if (target && target->HasTypeBit(kTypeBit_Scripted) && kind == 0 && (target->classBits & 1))
                GameWorldPostEntityEvent(uint8_t(target->flags >> 24), kEvent_TurretSpotted, this);
        }
    }
    return true;
}

// @func 0x001CCF40 SoundActorB17270::CheckRanges
void SoundActorB17270::CheckRanges(bool* inRange, bool* close) const
{
    if (!def)
        return;
    *inRange = rangeSq <= 0.0f;
    *close = rangeSq2 <= 0.0f;
    if (targets.Count() != 0) {
        *inRange = true;
        *close = true;
        return;
    }
    if (linked) {
        const bool occupied = TriggerOccupantCount(linked) != 0;
        *inRange = occupied;
        *close = occupied;
        return;
    }
    for (int i = 0; i < PlayerCount(); ++i) {
        const Entity* player = PlayerEntity(i);
        if (!player)
            continue;
        const ape::Vec3& p = player->transform.translation;
        const float dx = p.x - aimFrame.translation.x;
        const float dy = p.y - aimFrame.translation.y;
        const float dz = p.z - aimFrame.translation.z;
        const float distanceSq = dz * dz + dx * dx + dy * dy;
        if (distanceSq <= rangeSq) {
            *inRange = true;
            if (distanceSq <= rangeSq2)
                *close = true;
            return;
        }
    }
}

// @func 0x001CE094 SoundActorB17270::UpdateEngagement
void SoundActorB17270::UpdateEngagement()
{
    const int state = EntityGetState(this, 0);
    const bool wasInRange = field_355;
    const bool wasClose = engaged;
    // While engaged the firing states (2-4) run to their end first.
    if (wasClose && (state == 2 || state == 3 || state == 4))
        return;
    CheckRanges(&field_355, &engaged);
    const bool entered = !wasInRange && field_355;
    const bool left = wasInRange && !field_355;
    const bool closed = !wasClose && engaged;
    const bool opened = wasClose && !engaged;
    if (entered || left) {
        PlaySlot(entered ? 2 : 6, false);
        EntitySetState(this, 1, 1);
        EntitySetState(this, 2, 0);
    } else if (field_355 && (closed || opened)) {
        PlaySlot(closed ? 2 : 6, false);
    }
}

// @func 0x001CD8C0 SoundActorB17270::SetCurrentAim
void SoundActorB17270::SetCurrentAim(const ape::Vec3& direction)
{
    ape::Vec3 aim = {direction.x, (turretFlags & 0x80) ? 0.0f : direction.y, direction.z, 0.0f};
    const bool zero = std::fabs(aim.x) < 1e-5f && std::fabs(aim.y) < 1e-5f && std::fabs(aim.z) < 1e-5f;
    aim = zero ? ape::Vec3{aimFrame.zAxis.x, aimFrame.zAxis.y, aimFrame.zAxis.z, 0.0f} : Normalized(aim);

    // The aim frame looks along the aim; the base keeps the world up axis
    // and takes the aim's heading.
    const ape::Vec3 side = Normalized(Cross(kUp, aim));
    aimFrame.xAxis = {side.x, side.y, side.z, aimFrame.xAxis.pad};
    const ape::Vec3 up = Cross(aim, side);
    aimFrame.yAxis = {up.x, up.y, up.z, aimFrame.yAxis.pad};
    aimFrame.zAxis = {aim.x, aim.y, aim.z, aimFrame.zAxis.pad};
    baseTransform.xAxis = {side.x, side.y, side.z, baseTransform.xAxis.pad};
    baseTransform.yAxis = {kUp.x, kUp.y, kUp.z, baseTransform.yAxis.pad};
    const ape::Vec3 forward = Cross(side, kUp);
    baseTransform.zAxis = {forward.x, forward.y, forward.z, baseTransform.zAxis.pad};
    currentAim = {aim.x, aim.y, aim.z, currentAim.pad};
}

// @func 0x001CE92C SoundActorB17270::GetAimPoint
ape::Vec3 SoundActorB17270::GetAimPoint()
{
    const auto* turretDef = static_cast<const SoundActorB17270Def*>(def);
    if (!turretDef)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    if (aimBoneIndex != -1)
        return BoneTransform(aimBoneIndex, true, true).translation;
    if (aimBoneObject)
        return aimBoneObject->GetWorld().translation;
    auto apply = [](const ape::Matrix34& m, const ape::Vec3& p) {
        return ape::Vec3{p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x,
                         p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y,
                         p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z, 0.0f};
    };
    ape::Vec3 offset = {turretDef->aimOffset.x, turretDef->aimOffset.y, turretDef->aimOffset.z, 0.0f};
    if (parts && parts->Count() != 0 && (*parts)[0].body) {
        void* body = (*parts)[0].body;
        const ape::Matrix34 frame = RigidBodyTransform(body);
        ape::Vec3 centerLocal;
        ape::Matrix34InvTransformPoint(centerLocal, RigidBodyCenterOfMass(body), frame);
        offset = {offset.x + centerLocal.x, offset.y + centerLocal.y, offset.z + centerLocal.z, 0.0f};
        return apply(frame, offset);
    }
    return apply(transform, offset);
}

// @func 0x001CE2A8 SoundActorB17270::PostUpdate
bool SoundActorB17270::PostUpdate(float dt)
{
    if (!ActorEntity::PostUpdate(dt))
        return false;
    const auto* turretDef = static_cast<const SoundActorB17270Def*>(def);
    if (!turretDef || (flags & 0x40u) || (flags & 0x20u))
        return true;

    if (EntityGetState(this, 1) != 2)
        UpdateEngagement();
    if (field_355)
        ChooseTarget();
    else if (turretFlags & 0x40)
        wantedAim = {restAim.x, restAim.y, restAim.z, wantedAim.pad};

    // Turn about the axis between the current and the wanted aim.
    const bool atGoal = std::fabs(currentAim.x - wantedAim.x) < 1e-5f &&
                        std::fabs(currentAim.y - wantedAim.y) < 1e-5f &&
                        std::fabs(currentAim.z - wantedAim.z) < 1e-5f;
    if (!atGoal) {
        const ape::Vec3 axis = Cross(currentAim, wantedAim);
        const ape::Vec3 unit = Normalized(axis);
        const float half = turretDef->field_1D4 * dt * 0.5f;
        const float s = ape::FastSin(half);
        const ape::Quat turn = {unit.x * s, unit.y * s, unit.z * s, ape::FastCos(half)};
        const ape::Quat inverse = {-turn.x, -turn.y, -turn.z, turn.w};
        const ape::Quat aim = {currentAim.x, currentAim.y, currentAim.z, 0.0f};
        ape::Quat half1, turned;
        ape::QuatMul(half1, turn, aim);
        ape::QuatMul(turned, half1, inverse);
        // Which side of the wanted aim the current aim lies on.
        auto pastGoal = [&]() {
            const ape::Vec3 c = Cross(currentAim, axis);
            return c.x * wantedAim.x + c.y * wantedAim.y + c.z * wantedAim.z > 0.0f;
        };
        const bool before = pastGoal();
        SetCurrentAim({turned.x, turned.y, turned.z, 0.0f});
        if (pastGoal() != before)
            SetCurrentAim(wantedAim);
    }

    switch (EntityGetState(this, 1)) {
    case 1:
        UpdateTurning();
        break;
    case 2:
        UpdateFiring(dt);
        break;
    default:
        break;
    }
    PoseAimParts();
    if (engaged && EntityGetState(this, 1) == 0 && coolDown > 0.0f)
        coolDown = std::max(coolDown - dt, 0.0f);

    // The weapon and the combat component only fire while engaged.
    // NOTE: the type-3 component is taken to be the combat component.
    auto* gun = static_cast<components::WeaponComponent*>(weapon);
    auto* combat = static_cast<components::CombatComponent*>(component03);
    if (EntityGetState(this, 1) == 2 || !field_355 || !engaged) {
        if (gun)
            gun->flags &= ~components::WeaponComponent::kFlag_FireOnce;
        if (combat) {
            combat->field_88[0] = 0;
            combat->field_28 &= ~0x81FE0000u;
        }
    } else if ((flags357 & 0x80) && EntityGetState(this, 0) == 4) {
        if (shotCount < 2 && shotDelay >= 0.0f)
            flags357 &= ~0x80;
        if (gun)
            gun->flags |= components::WeaponComponent::kFlag_FireOnce;
        if (combat) {
            // The combat state block (DataBlockA): attack mode 1 at the
            // target's distance (word +0x0C of the block).
            combat->state = (combat->state & 0x1FFFFFFFu) | 0x20000000u;
            const float distance = targetDistanceSq > 0.0f ? std::sqrt(targetDistanceSq) : 0.0f;
            std::memcpy(&combat->field_24, &distance, sizeof distance);
        }
    }
    return true;
}

// @func 0x001CC860 SoundActorB17270::PoseAimParts
void SoundActorB17270::PoseAimParts()
{
    if (!object_344 && !object_348) {
        if (aimBone || aimObject)
            GameWorldQueueCallback(1, &SoundActorB17270::PoseAimPartCallback, this, this);
        else
            SetLocalTransform(aimFrame);
        return;
    }
    if (object_348 && object_344 != object_348) {
        if (object_344)
            PlaceObject(object_344, baseTransform);
        else
            SetLocalTransform(baseTransform);
    }
    if (object_348)
        PlaceObject(object_348, aimFrame);
    else
        SetLocalTransform(aimFrame);
}

// @func 0x001CEF00 SoundActorB17270::PoseAimPart
// NOTE: the aim object branch is vector code the tools decode only in part;
// it is taken to place the object like the frame objects.
void SoundActorB17270::PoseAimPart()
{
    if (aimBone) {
        const ape::Matrix34 model = RelativeTo(object->GetWorld(), aimFrame);
        *aimBone->model = model;
        *aimBone->local = aimParentBone ? RelativeTo(*aimParentBone->model, model) : model;
        if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton()) {
            skeleton->flags |= ape::world::kSkelFlag_Dirty;
            skeleton->UpdateModel();
        }
    } else if (aimObject) {
        PlaceObject(aimObject, aimFrame);
    } else {
        return;
    }
    object->MarkDirty();
    object->UpdateWorld(false, false);
}

// @func 0x001CF5BC SoundActorB17270::PoseAimPartCallback
void SoundActorB17270::PoseAimPartCallback(void* owner, Entity* turret)
{
    (void)owner;
    static_cast<SoundActorB17270*>(turret)->PoseAimPart();
}

// @func 0x001CDB20 SoundActorB17270::ChooseTarget
void SoundActorB17270::ChooseTarget()
{
    const auto* turretDef = static_cast<const SoundActorB17270Def*>(def);
    constexpr uint32_t kEnt_Valid = 1u << 18;
    constexpr uint32_t kTypeBit_Player = 0;

    // Targets that are gone leave the list; the current index stays on the
    // same entity.
    size_t i = 0;
    while (i < targets.Count()) {
        Entity* target = targets[i];
        if (target->flags & kEnt_Valid) {
            ++i;
            continue;
        }
        target->Release(false);
        targets.RemoveAt(i);
        const int count = int(targets.Count());
        if (count >= 2 && field_328 >= int(i))
            field_328 = (field_328 + count - 1) % count;
    }

    Entity* chosen = nullptr;
    float bestDistanceSq = FLT_MAX;
    auto consider = [&](Entity* candidate) {
        if (!candidate || !candidate->HasTypeBit(kTypeBit_Player))
            return;
        const ape::Vec3& p = candidate->transform.translation;
        const float dx = p.x - aimFrame.translation.x;
        const float dy = p.y - aimFrame.translation.y;
        const float dz = p.z - aimFrame.translation.z;
        const float distanceSq = dz * dz + dx * dx + dy * dy;
        if (distanceSq < bestDistanceSq) {
            bestDistanceSq = distanceSq;
            chosen = candidate;
        }
    };
    const int count = int(targets.Count());
    if (count == 1) {
        chosen = targets[0];
        field_328 = 0;
    } else if (count == 0) {
        if (linked) {
            for (int k = 0; k < TriggerOccupantCount(linked); ++k)
                consider(TriggerOccupant(linked, k));
        } else if (turretDef->field_1E6) {
            for (int k = 0; k < PlayerCount(); ++k)
                consider(PlayerEntity(k));
        }
    } else {
        // After a shot the next target is picked.
        if (flags357 & 0x40) {
            if (turretDef->mode == 0)
                field_328 = (field_328 + 1) % count;
            else if (turretDef->mode == 1)
                field_328 = ape::RandomInt(ape::g_gameRandom, 0, count - 1);
            flags357 &= ~0x40;
        }
        if (field_328 >= 0 && field_328 < count)
            chosen = targets[size_t(field_328)];
    }

    if (weapon)
        SkinSetTarget(weapon, chosen);
    if (!chosen)
        return;
    targetDistanceSq = bestDistanceSq;
    const ape::Vec3 aimPoint = chosen->GetAimPoint();
    wantedAim = {aimPoint.x - aimFrame.translation.x, aimPoint.y - aimFrame.translation.y,
                 aimPoint.z - aimFrame.translation.z, wantedAim.pad};
    ape::Vec3 launch{};
    if (weapon && SkinLaunchDirection(weapon, launch))
        wantedAim = {launch.x, launch.y, launch.z, wantedAim.pad};
    if (turretFlags & 0x80)
        wantedAim.y = 0.0f;
    const float lengthSq = wantedAim.z * wantedAim.z + wantedAim.x * wantedAim.x + wantedAim.y * wantedAim.y;
    if (lengthSq >= 1e-5f) {
        const float inv = 1.0f / std::sqrt(lengthSq);
        wantedAim = {wantedAim.x * inv, wantedAim.y * inv, wantedAim.z * inv, wantedAim.pad};
    }
}

// @func 0x001CD510 SoundActorB17270::UpdateTurning
void SoundActorB17270::UpdateTurning()
{
    const auto* turretDef = static_cast<const SoundActorB17270Def*>(def);
    if (!turretDef)
        return;
    const int mode = EntityGetState(this, 0);
    if (mode != 2 && mode != 6)
        return;
    const ape::Vec3& goal = mode == 2 ? wantedAim : restAim;
    uint8_t* turnData = EntityStateData(this, 2);   // byte 0: the goal lies to the right
    switch (EntityGetState(this, 2)) {
    case 0: {
        const ape::Vec3 right = Cross(currentAim, kUp);
        EntitySetState(this, 2, 1);
        if (turnData)
            turnData[0] = (right.x * goal.x + right.y * goal.y + right.z * goal.z) > 0.0f;
        break;
    }
    case 1: {
        const float cosine = std::clamp(goal.x * currentAim.x + goal.y * currentAim.y + goal.z * currentAim.z,
                                        -1.0f, 1.0f);
        if (std::fabs(std::acos(cosine)) >= turretDef->field_1D8)
            break;
        if (animScript) {
            const bool right = turnData && turnData[0];
            if (mode == 2)
                animScript->SetState(right ? 0x22899369u : 0x9BD353EAu);
            else
                animScript->SetState(right ? 0x0E76F670u : 0xCCB9F403u);
        }
        EntitySetState(this, 2, 2);
        break;
    }
    case 2:
        if (animScript && !animScript->IsFinished(false))
            break;
        if (mode == 2)
            coolDown = field_2F8;
        EntitySetState(this, 1, 0);
        break;
    default:
        break;
    }
}

// @func 0x001CD0A8 SoundActorB17270::UpdateFiring
void SoundActorB17270::UpdateFiring(float dt)
{
    if (!def)
        return;
    if (phaseTimer > 0.0f)
        phaseTimer = std::max(phaseTimer - dt, 0.0f);

    // A phase of `time` seconds: the slot timer shows it to the script.
    auto startPhase = [this](float time, uint32_t scriptState, int nextState) {
        phaseTimer = time;
        if (animScript) {
            if (slotTimer)
                slotTimer->SetFloat(time);
            animScript->SetStateAndUpdate(scriptState);
        }
        EntitySetState(this, 2, nextState);
    };

    switch (EntityGetState(this, 2)) {
    case 0:
        startPhase(field_31C, ape::NameHash("onStun"), 1);
        break;
    case 1:
        if (phaseTimer <= 0.0f)
            startPhase(field_320, ape::NameHash("OnStunIdle"), 2);
        break;
    case 2:
        if (phaseTimer > 0.0f)
            break;
        CheckRanges(&field_355, &engaged);
        if (!field_355 && !engaged) {
            if (animScript)
                animScript->SetStateAndUpdate(ape::NameHash("onStunRecoverDormant"));
            EntitySetState(this, 2, 5);
        } else {
            startPhase(field_324, ape::NameHash("OnStunPost"), 3);
        }
        break;
    case 3:
        if (phaseTimer > 0.0f)
            break;
        CheckRanges(&field_355, &engaged);
        if (animScript)
            animScript->SetStateAndUpdate(engaged ? ape::NameHash("onStunRecoverAttack") : 0x0C96F25Fu);
        EntitySetState(this, 2, 4);
        break;
    case 4:
    case 5:
        if (!animScript || !animScript->IsFinished(false))
            break;
        if (EntityGetState(this, 2) == 5) {
            PlaySlot(1, false);
        } else {
            CheckRanges(&field_355, &engaged);
            if (engaged) {
                coolDown = field_2FC;
                PlaySlot(5, false);
            }
        }
        EntitySetState(this, 1, 0);
        break;
    default:
        break;
    }
}

} // namespace entity
} // namespace sly

// openTIT - <Combat> component (0x0025FE94, 0x00274AC0-0x00274C94).
#include "sly/components/CombatComponent.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/TargetingComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/FxComponent.h"
#include "sly/components/SimplePhysics.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/game/AudioSystem.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/ComponentHooks.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/AudioVoices.h"
#include "ape/core/ApeString.h"
#include "sly/entity/EntityDef.h"
#include "sly/components/ComponentTuning.h"
#include "sly/levels/ai/AIController.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"

#include <algorithm>
#include <cfloat>
#include <vector>

namespace sly {
namespace components {

namespace {
constexpr uint32_t kCharacterTypeBit = 0x8u;
} // namespace

// @func 0x0025FE94 CombatComponent::CombatComponent
// Names that are given but not registered only print a warning ("Combat
// Attack def '%s' not found." / "Combat Reaction def '%s' not found.").
CombatComponent::CombatComponent(const CombatComponentDesc* desc)
    : EntityComponent(desc)
    , value44(desc->value2C)
{
    for (int i = 0; i < kAttackCount; ++i)
        attacks[i] = *CombatAttacks().Find(desc->hashes[i]);
    auto& descReactions = const_cast<ape::ApeTSortedMap<uint32_t>&>(desc->reactions);
    for (uint16_t i = 0; i < descReactions.Count(); ++i) {
        const auto& entry = descReactions.Data()[i];
        reactions.Add(entry.key, *CombatReactions().Find(entry.value));
    }
}

// @func 0x00276978 CombatComponent::AttackSlot
uint8_t CombatComponent::AttackSlot(uint32_t kind) const
{
    static const uint8_t kSlots[8] = {0xFF, 0, 1, 0, 2, 0, 1, 0};
    static const uint8_t kMode2Slots[8] = {0xFF, 3, 4, 3, 5, 3, 4, 3};
    constexpr int kMovement_Mode2 = 2;
    if (owner && (owner->typeBits[0] & kCharacterTypeBit)) {
        entity::EntityComponent* physics = owner->GetComponent00();
        if (physics && entity::PhysicsCompMovementMode(physics) == kMovement_Mode2)
            return kMode2Slots[kind];
    }
    return kSlots[kind];
}



// @func 0x00274AC0 CombatComponent::~CombatComponent
// @func 0x00274C94 CombatComponent::~CombatComponent (deleting)
CombatComponent::~CombatComponent()
{
    if (script) {
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
    audio::StopVoice(voice, true);
}

// @func 0x00274EB0 CombatComponent::PlayScript
ape::ApeAnimScriptInstance* CombatComponent::PlayScript(ape::ApeAnimScript* combatScript, bool restart)
{
    constexpr uint32_t kScriptState_End = ape::NameHash("End");
    if (script && (combatScript || restart)) {
        script->SetState(kScriptState_End);
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
    if (!combatScript)
        return script;
    script = owner->StartScript(combatScript, 0, true);
    if (!script)
        return nullptr;
    constexpr uint32_t kVar_CollisionGroup = ape::NameHash("SystemGroup");  // NOTE: variable name not known
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_CollisionGroup);
    if (var && var->GetType() == ape::AnimScriptVarType::Int) {
        if (entity::EntityComponent* physics = owner->GetComponent00())
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(int32_t(PhysicsComponentFilterInfo(physics) >> 16));
    }
    script->SetRemoveWhenFinished(false);
    script->Update(0.0167f);
    return script;
}

namespace {
// A hit volume leaves its world and the component's reference goes.
void DropHitVolume(HitVolume* volume)
{
    if (physics::World* world = volume->GetWorld())
        world->Remove(volume);
    volume->RemoveReference();
}

constexpr int32_t kCombatMode_HitVolumes = 0x1;        // EntityComp.Combat.Mode bit 0
constexpr int32_t kCombatMode_PlayerLineOfSight = 0x2; // bit 1
constexpr int32_t kCombatMode_AiLineOfSight = 0x4;     // bit 2
constexpr uint64_t kClass_Player = 1;
// CombatAttack::flags bits read by the hit volumes.
constexpr uint32_t kAttackFlag_ThroughWalls = 0x20;     // bit 5: no line-of-sight test
constexpr uint32_t kAttackFlag_RepeatHits = 0x100;      // bit 8
constexpr uint32_t kAttackFlag_OwnLayer = 0x2000;       // bit 13
// Collision layers of attacks and of the attacker's centre ray.
constexpr uint32_t kLayer_PlayerAttack = 10, kLayer_EnemyAttack = 11;
constexpr uint32_t kLayer_Player = 8, kLayer_Enemy = 9;

void SetHitVolumeCount(uint32_t& word, int count)
{
    word = (word & ~(0xFu << 7)) | (uint32_t(count) << 7);
}
} // namespace

// The last volume moves into the freed slot.
// @func 0x0027B530 CombatComponent::RemoveHitVolume
void CombatComponent::RemoveHitVolume(uint32_t part)
{
    const int count = HitVolumeCount();
    for (int i = 0; i < count; ++i) {
        if (hitVolumes[i]->part != part)
            continue;
        DropHitVolume(hitVolumes[i]);
        const int last = count - 1;
        SetHitVolumeCount(field_28, last);
        hitVolumes[i] = hitVolumes[last];
        hitVolumes[last] = nullptr;
        return;
    }
}

// @func 0x00275030 CombatComponent::RemoveAllHitVolumes
void CombatComponent::RemoveAllHitVolumes()
{
    while (int count = HitVolumeCount()) {
        DropHitVolume(hitVolumes[0]);
        const int last = count - 1;
        SetHitVolumeCount(field_28, last);
        hitVolumes[0] = hitVolumes[last];
        hitVolumes[last] = nullptr;
    }
}

// @func 0x00278830 CombatComponent::AddHitVolume
void CombatComponent::AddHitVolume(const CombatAttack::VolumeShape& shape, const HitVolumeDamage& damage,
                                   const ape::Matrix34& offset, uint32_t part, HitVolumeFilter filter,
                                   void* filterData)
{
    if (!(g_combatMode.Get() & kCombatMode_HitVolumes) || HitVolumeCount() >= kMaxHitVolumes)
        return;
    if (shape.extent[0] == 0.0f && shape.extent[1] == 0.0f && shape.extent[2] == 0.0f)
        return;
    physics::World* world = physics::CurrentWorld();
    if (!world)
        return;

    // A locator of the owner's definition places the volume on its bone;
    // otherwise `part` names the bone.
    ape::Matrix34 local = offset;
    int bone = -1;
    const ape::world::ApeLocator* locator = nullptr;
    if (owner->object) {
        if (const ape::world::ApeDef* def = owner->object->GetDef(); def && def->m_locators)
            locator = def->m_locators->Find(part);
    }
    if (locator) {
        ape::Matrix34PostMultiply(local, locator->transform);
        bone = locator->bone;
    } else {
        bone = owner->FindBone(part);
    }
    ape::Matrix34 frame = owner->BoneTransform(bone, true, true);
    ape::Vec3 point;
    ape::Matrix34TransformPoint(point, local.translation, frame);
    frame.translation = point;
    ape::Matrix34 rotation = local;
    rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::Matrix34PreMultiply(frame, rotation);

    const bool player = (owner->classBits & kClass_Player) != 0;
    entity::EntityComponent* physics = owner->GetComponent00();
    const uint32_t ownerFilter = physics ? static_cast<PhysicsComponent*>(physics)->filterInfo
                                         : (player ? kLayer_Player : kLayer_Enemy);
    const CombatAttack* attack = damage.attack;
    uint32_t layer = (attack && (attack->flags & kAttackFlag_OwnLayer)) ? (ownerFilter & 0x1Fu)
                                                                         : (player ? kLayer_PlayerAttack : kLayer_EnemyAttack);
    if (!player && owner->listener) {
        if (auto* controller = dynamic_cast<levels::ai::AIController*>(owner->listener))
            layer = uint32_t(controller->AttackCollisionLayer());
    }

    bool repeatHits = false, lineOfSight = false;
    uint8_t attackType = 0;
    if (attack) {
        repeatHits = (attack->flags & kAttackFlag_RepeatHits) != 0;
        if (!(attack->flags & kAttackFlag_ThroughWalls))
            lineOfSight = (g_combatMode.Get() & (player ? kCombatMode_PlayerLineOfSight : kCombatMode_AiLineOfSight)) != 0;
        attackType = uint8_t((attack->flags >> 26) & 0xF);
    }

    auto* volume = new HitVolume(this, shape, frame);
    volume->SetFilterInfo((ownerFilter & 0xFFFF0000u) | (layer & 0x1Fu));
    volume->repeatHits = repeatHits;
    volume->needsLineOfSight = lineOfSight;
    volume->attackType = attackType;
    volume->filter = filter;
    volume->filterData = filterData;
    volume->part = part;
    volume->bone = int16_t(bone);
    volume->localOffset = local;
    volume->owner = owner;
    volume->damage = damage;

    hitVolumes[HitVolumeCount()] = volume;
    SetHitVolumeCount(field_28, HitVolumeCount() + 1);
    world->Add(volume);

    for (entity::Entity*& hit : hitEntities)
        hit = nullptr;
}

// @func 0x00278000 CombatComponent::UpdateHitVolumes
bool CombatComponent::UpdateHitVolumes(float dt, const ape::Matrix34* offset, const CombatAttack::VolumeShape* shape)
{
    const int count = HitVolumeCount();
    if (count == 0)
        return false;
    if (shape) {
        for (int i = 0; i < count; ++i) {
            HitVolume* volume = hitVolumes[i];
            const CombatAttack::VolumeShape& now = volume->volumeShape;
            if (now.shape == shape->shape && now.extent[0] == shape->extent[0] &&
                now.extent[1] == shape->extent[1] && now.extent[2] == shape->extent[2])
                continue;
            volume->SetShape(MakeHitVolumeShape(*shape));
            volume->volumeShape = *shape;
        }
    }

    // The attacker's centre (the line-of-sight rays start there): the
    // physics component's support point, or the owner's position.
    ape::Vec3 centre = owner->transform.translation;
    if (entity::EntityComponent* component = owner->GetComponent00()) {
        auto* physics = static_cast<PhysicsComponent*>(component);
        centre = physics->position;
        if (physics->body) {
            const float height = physics->CollisionSize().y;
            centre.x += physics->supportOffset.x * height;
            centre.y += physics->supportOffset.y * height;
            centre.z += physics->supportOffset.z * height;
        }
    }
    const uint32_t rayLayer = (owner->classBits & kClass_Player) ? kLayer_Player : kLayer_Enemy;

    bool touched = false;
    std::vector<physics::ShapeCastResult> results;
    HitVolumeContacts contacts;
    for (int i = 0; i < count; ++i) {
        HitVolume* volume = hitVolumes[i];
        if (offset)
            volume->localOffset = *offset;

        // The offset's rotation on the bone's unscaled axes, at the offset
        // point on the bone.
        ape::Matrix34 bone = volume->owner->BoneTransform(volume->bone, true, false);
        ape::Vec3 point;
        ape::Matrix34TransformPoint(point, volume->localOffset.translation, bone);
        bone.translation = point;
        ape::Matrix34 frame;
        ape::Vec3 scale;
        ape::Matrix34Decompose(bone, frame, scale);
        ape::Matrix34 rotation = volume->localOffset;
        rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PreMultiply(frame, rotation);

        // What the volume touches where it stands, then it moves on.
        contacts.volume = volume;
        contacts.hitEntity = false;
        contacts.from = volume->Transform();
        contacts.to = frame;
        contacts.attackerCentre = centre;
        contacts.filterInfo = (volume->FilterInfo() & 0xFFFF0000u) | rayLayer;
        contacts.dt = dt;
        const ape::Vec3 at = volume->Transform().translation;
        volume->LinearCastAll(at, at, results, true);
        for (const physics::ShapeCastResult& contact : results)
            contacts.AddContact(contact);
        volume->SetTransform(frame);
        touched = touched || !contacts.hits.empty();
        contacts.Reset();
    }
    return touched;
}

// @func 0x002766A8 CombatComponent::ResetState
void CombatComponent::ResetState()
{
    // Hit reactions whose FX mode (slow time, freeze, ...) ends with them.
    // NOTE: the reaction type names are not known.
    constexpr uint32_t kFxReactions[] = {ape::NameHash("Electric"), ape::NameHash("Fire"), 0x00011A6Bu, ape::NameHash("Poison")};
    constexpr uint32_t kState_Reacting = 0x40000000u;   // field_28 bit 30
    constexpr uint32_t kState_Attacking = 0x80000000u;  // field_28 bit 31
    constexpr uint32_t kComp_Fx = 0x17;

    const auto* reaction = static_cast<const CombatReaction*>(field_88[1]);
    if ((field_28 & kState_Reacting) && reaction) {
        if (entity::EntityComponent* fx = owner->GetComponent(kComp_Fx, nullptr)) {
            for (uint32_t type : kFxReactions) {
                if (reaction->type == type) {
                    static_cast<FxComponent*>(fx)->SetMode(0);
                    break;
                }
            }
        }
    }
    RemoveAllHitVolumes();

    if (auto* anim = static_cast<AnimComponent*>(owner->GetCharacterComponent())) {
        if (field_28 & kState_Attacking)
            anim->StopLayer(static_cast<const CombatAttack*>(field_88[0])->layer);
        while (anim->soundCount > 0) {
            audio::StopVoice(anim->sounds[0].voice, true);
            --anim->soundCount;
            anim->sounds[0] = anim->sounds[anim->soundCount];
            anim->sounds[anim->soundCount] = AnimComponent::AttachedSound{};
        }
    }
    PlayScript(nullptr, true);

    // Combat state: everything but the hit volume count (bits 7-10) and the
    // low bits goes; bit 16 is set again.
    field_28 = (field_28 & ~(0xFFFE0000u | 0xF800u | 0x60u)) | 0x10000u;
    state &= 0x001FFFFFu;
    queuedAttack = nullptr;
    pendingReaction = nullptr;
    field_24 = 0.0f;
    phaseTime = 0.0f;
    phaseMark = 0.0f;
    phaseEnd = 0.0f;
    freezeTimer = 0.0f;
    field_88[0] = nullptr;
    field_88[1] = nullptr;
}

// @func 0x00279158 CombatComponent::FindFinishableTarget
entity::Entity* CombatComponent::FindFinishableTarget() const
{
    constexpr uint32_t kTypeBit_Character = 3;
    constexpr uint32_t kTypeBit_AimPoint = 0;   // entities with their own aim point
    constexpr float kDefaultRadius = 0.5f;
    const auto* attack = static_cast<const CombatAttack*>(field_88[0]);
    if (!attack)
        return nullptr;
    const auto* targeting = static_cast<const TargetingComponent*>(entity::EntityComponent01(owner));
    if (!targeting)
        return nullptr;
    auto team = [](const entity::Entity* e) { return (e->flags >> 22) & 3u; };
    for (entity::Entity* target = targeting->NextTarget(0, nullptr); target; target = targeting->NextTarget(0, target)) {
        if (!target->HasTypeBit(kTypeBit_Character) || team(target) == team(owner))
            continue;
        const ape::Vec3 point = target->HasTypeBit(kTypeBit_AimPoint) ? target->GetAimPoint()
                                                                      : target->transform.translation;
        float radius = kDefaultRadius;
        if (entity::EntityComponent* physics = target->GetComponent00())
            radius = static_cast<PhysicsComponent*>(physics)->CollisionSize().x;
        if (attack->HitVolumeTouches(radius, owner->transform, point) <= 0)
            continue;
        if (static_cast<const entity::ScriptedEntity*>(target)->health > attack->damageMin)
            continue;
        if (!target->listener || ListenerHitLocked(target->listener))
            continue;
        return target;
    }
    return nullptr;
}

// @func 0x002727E0 CombatAttack::MeasureBounds
void CombatAttack::MeasureBounds(const CombatComponent& combat, const VolumeShape& shape)
{
    if (boundsState >= uint32_t(g_combatRangeBBoxCache.Get()))
        return;
    const ape::Matrix34 ownerFrame = combat.owner->transform;
    auto grow = [this](const ape::Vec3& lo, const ape::Vec3& hi) {
        boundsMin.x = std::min(boundsMin.x, lo.x);
        boundsMin.y = std::min(boundsMin.y, lo.y);
        boundsMin.z = std::min(boundsMin.z, lo.z);
        boundsMax.x = std::max(boundsMax.x, hi.x);
        boundsMax.y = std::max(boundsMax.y, hi.y);
        boundsMax.z = std::max(boundsMax.z, hi.z);
    };
    // Rotates a vector of the volume's frame into the owner's space.
    auto toOwner = [&ownerFrame](const ape::Matrix34& frame, const ape::Vec3& v) {
        ape::Vec3 out{};
        out.x = frame.xAxis.x * v.x + frame.yAxis.x * v.y + frame.zAxis.x * v.z;
        out.y = frame.xAxis.y * v.x + frame.yAxis.y * v.y + frame.zAxis.y * v.z;
        out.z = frame.xAxis.z * v.x + frame.yAxis.z * v.y + frame.zAxis.z * v.z;
        ape::Matrix34InvRotateVectorInPlace(out, ownerFrame);
        return out;
    };

    for (int i = 0; i < combat.HitVolumeCount(); ++i) {
        const HitVolume* volume = combat.hitVolumes[i];
        // The volume's frame: its offset's point on the bone, the offset's
        // rotation on the bone's axes.
        ape::Matrix34 frame = combat.owner->BoneTransform(volume->bone, true, false);
        ape::Vec3 point;
        ape::Matrix34TransformPoint(point, volume->localOffset.translation, frame);
        ape::Matrix34 rotation = volume->localOffset;
        rotation.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PreMultiply(frame, rotation);
        frame.translation = point;
        ape::Vec3 centre;
        ape::Matrix34InvTransformPoint(centre, point, ownerFrame);

        const float r = shape.extent[0];
        switch (shape.shape) {
        case kShape_Sphere:
            grow({centre.x - r, centre.y - r, centre.z - r, 0.0f}, {centre.x + r, centre.y + r, centre.z + r, 0.0f});
            break;
        case kShape_Capsule: {
            const float half = std::max((shape.extent[1] - r) * 0.5f, 0.001f);
            const ape::Vec3 axis = toOwner(frame, {0.0f, half, 0.0f, 0.0f});
            const ape::Vec3 a = {centre.x - axis.x, centre.y - axis.y, centre.z - axis.z, 0.0f};
            const ape::Vec3 b = {centre.x + axis.x, centre.y + axis.y, centre.z + axis.z, 0.0f};
            grow({a.x - r, a.y - r, a.z - r, 0.0f}, {a.x + r, a.y + r, a.z + r, 0.0f});
            grow({b.x - r, b.y - r, b.z - r, 0.0f}, {b.x + r, b.y + r, b.z + r, 0.0f});
            break;
        }
        case kShape_Box:
            // The eight corners (sign table 0x01067F20, built on first use).
            for (int corner = 0; corner < 8; ++corner) {
                const float sx = (corner & 4) ? 1.0f : -1.0f;
                const float sy = (corner & 2) ? 1.0f : -1.0f;
                const float sz = (corner & 1) ? 1.0f : -1.0f;
                const ape::Vec3 d = toOwner(frame, {sx * shape.extent[0], sy * shape.extent[1], sz * shape.extent[2], 0.0f});
                const ape::Vec3 p = {centre.x + d.x, centre.y + d.y, centre.z + d.z, 0.0f};
                grow(p, p);
            }
            break;
        default:
            break;
        }
    }
}

// @func 0x00279414 CombatComponent::Rumble
void CombatComponent::Rumble(float strength, float duration) const
{
    constexpr uint32_t kType_Character = 0x08;
    constexpr uint64_t kClass_Player = 1;
    if (!owner || !(owner->typeBits[0] & kType_Character) || !(owner->classBits & kClass_Player))
        return;
    const uint8_t pad = g_game->players[owner->PlayerSlot()].padIndex;
    if (pad < kLocalPlayerCount)   // NOTE: the console indexes the pad table unchecked
        GetAppRuntime().players[pad].Rumble(strength, duration);
}

namespace {
// Hit reactions that put the owner into an FX mode while they run.
// NOTE: the reaction type names are not known; the modes say what they are.
constexpr uint32_t kReact_Electric = ape::NameHash("Electric");
constexpr uint32_t kReact_Fire     = ape::NameHash("Fire");
constexpr uint32_t kReact_Ice      = 0x00011A6Bu;
constexpr uint32_t kReact_Poison   = ape::NameHash("Poison");
// Fallback death reaction of the owner's own table. NOTE: name not known.
constexpr uint32_t kReact_DefaultDeath = ape::NameHash("Death");

// Combat script states.
constexpr uint32_t kScript_Start     = ape::NameHash("ChargeStart");  // the attack starts
constexpr uint32_t kScript_StartLoop = ape::NameHash("ChargeLoop");  // the start animation is over, charging
constexpr uint32_t kScript_Windup    = ape::NameHash("WindUp");
constexpr uint32_t kScript_Active    = ape::NameHash("ACTIVE");
constexpr uint32_t kScript_Recover   = ape::NameHash("FollowThrough");
constexpr uint32_t kScript_HitEnd    = 0x08207E72u;   // the active phase ended on a hit

// Weapons that change what a melee hit does (definition name hashes).
// NOTE: the weapon names are not known.
constexpr uint32_t kWeapon_Electric = ape::NameHash("ColeAmp");  // hits shock (damage bit 11)
constexpr uint32_t kWeapon_400      = ape::NameHash("RatchetWrench");  // damage bit 10

constexpr uint32_t kComp_Fx = 0x17;
constexpr uint32_t kTypeBit_Character = 3;
// Owner flags (+0xAC) that keep the combat update from running: 0x20
// (Entity::SetFlag20) and 0x40 (Entity::SetActiveVisual).
constexpr uint32_t kOwnerFlags_NoCombat = 0x20u | 0x40u;
constexpr int kMovement_Air = 2;
constexpr int kMovement_Wall = 6;

constexpr float kFrame = 1.0f / 60.0f;

// Rounds a phase length down to whole frames (unbounded lengths stay).
float QuantizeToFrames(float time)
{
    if (!(time < FLT_MAX))
        return FLT_MAX;
    return float(int64_t(time / kFrame)) * kFrame;
}

ape::Vec3 Lerp(const ape::Vec3& a, const ape::Vec3& b, float t)
{
    ape::Vec3 out = a;
    out.x = a.x + (b.x - a.x) * t;
    out.y = a.y + (b.y - a.y) * t;
    out.z = a.z + (b.z - a.z) * t;
    return out;
}

// Length of the animation on `layer` at its current speed.
float LayerLength(const AnimComponent* anim, uint32_t layer)
{
    return anim->LayerDuration(layer) * (1.0f / anim->LayerSpeed(layer));
}
// The owner is in a state that keeps combat from running.
// @func 0x00760810 CombatOwnerBlocked
bool CombatOwnerBlocked(const entity::Entity* owner)
{
    return (owner->flags & kOwnerFlags_NoCombat) != 0;
}
} // namespace

// @func 0x002794F0 CombatComponent::Update
void CombatComponent::Update(float dt)
{
    entity::Entity* const self = owner;
    auto* const character = (self && self->HasTypeBit(kTypeBit_Character))
                                ? static_cast<entity::Character*>(self) : nullptr;
    entity::EntityComponent* const physics = self->GetComponent00();
    auto* const anim = static_cast<AnimComponent*>(self->GetCharacterComponent());
    if (CombatOwnerBlocked(self))
        return;

    auto attack = [this]() { return static_cast<CombatAttack*>(field_88[0]); };
    auto setAttack = [this](CombatAttack* a) { field_88[0] = a; };
    auto reaction = [this]() { return static_cast<CombatReaction*>(field_88[1]); };
    auto setBit = [this](uint32_t bit, bool on) { field_28 = on ? (field_28 | bit) : (field_28 & ~bit); };
    auto ownReaction = [this](uint32_t type) { return *reactions.Find(type); };
    auto isFxReaction = [](uint32_t type) {
        return type == kReact_Electric || type == kReact_Fire || type == kReact_Ice || type == kReact_Poison;
    };
    auto stopLayer = [anim](uint32_t layer) {
        if (layer)
            anim->StopLayer(layer);
    };
    // Plays an attack animation on the attack's layer; a negative `length`
    // is replaced by the animation's own length once it plays.
    auto playAttackAnim = [this, anim, &attack](uint32_t clip, float duration, bool loop, float* length) {
        const uint32_t layer = attack()->layer;
        if (!clip || !anim->PlayAnim(1.0f, 0.25f, controlValue, duration, clip, layer, loop, -1))
            return false;
        if (length && *length < 0.0f)
            *length = LayerLength(anim, layer);
        return true;
    };
    // The player record paying for the owner's attacks, if it is a player.
    auto payingPlayer = [character]() -> GamePlayer* {
        if (!character || !(character->classBits & kClass_Player))
            return nullptr;
        return &g_game->players[character->PlayerSlot()];
    };

    // A new frame: not attacking until the phases say so, free to act.
    field_28 = (field_28 & ~(kWord_Attacking | 0xF000u)) | kWord_Free;
    phaseTime += dt;
    freezeTimer += dt;

    // -- a pending hit starts its reaction ----------------------------------------
    if ((state & kState_HitPending) &&
        (!(field_28 & kWord_Reacting) || phaseTime >= reaction()->Time(2))) {
        CombatReaction* next = pendingReaction;
        if (!next && (field_28 & kWord_Reacting))
            next = *CombatReactions().Find(reaction()->reactionNext);
        if (!next)
            next = ownReaction(0);
        if (next && (state & kState_Fatal)) {
            CombatReaction* death = *CombatReactions().Find(next->reactionDeath);
            if (!death)
                death = ownReaction(kReact_DefaultDeath);
            if (death)
                next = death;
        }
        if (next) {
            RemoveAllHitVolumes();
            audio::StopVoice(voice, true);
            field_88[1] = next;
            const int movement = physics ? entity::PhysicsCompMovementMode(physics) : 0;
            field_28 |= kWord_Reacting;
            setBit(kWord_ReactAir, movement == kMovement_Air);
            phaseTime = 0.0f;
            phaseMark = next->Time(1);
            phaseEnd = next->Time(0);
            if (next->field_6C)
                anim->StopLayer(next->field_6C);
            const int animIndex = movement == kMovement_Air ? 1 : movement == kMovement_Wall ? 2 : 0;
            const uint32_t clip = next->Anim(animIndex);
            if (character)
                character->EndScript19C();
            const bool played = anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, -1);
            if (!played && clip)
                ape::TempFormat("Reaction '%s': failed to play anim %s", next->name, ape::TempHexString(clip));
            if (phaseEnd < 0.0f)
                phaseEnd = played ? LayerLength(anim, 0) : 0.0f;
            Rumble(1.0f, 0.5f);
            PlayScript(next->script, true);
            if (auto* fx = static_cast<FxComponent*>(self->GetComponent(kComp_Fx, nullptr))) {
                uint32_t mode = FxComponent::kMode_None;
                switch (next->type) {
                case kReact_Electric: mode = FxComponent::kMode_Electricity; break;
                case kReact_Fire:     mode = FxComponent::kMode_Fire; break;
                case kReact_Ice:      mode = FxComponent::kMode_Ice; break;
                case kReact_Poison:   mode = (state & kState_Fatal) ? FxComponent::kMode_Poison : 0u; break;
                default: break;
                }
                if (mode != FxComponent::kMode_None) {
                    fx->SetMode(mode);
                    fx->timeout = -1.0f;
                }
            }
        }
        state &= ~(kState_HitPending | kState_Fatal);
    }

    // -- the reaction runs ------------------------------------------------------
    if (field_28 & kWord_Reacting) {
        if (phaseTime >= phaseEnd) {
            // Over: the FX mode it drove ends (unless the owner died), its
            // loop animation plays and the default reaction is current.
            field_28 &= ~(kWord_Reacting | kWord_ReactAir);
            auto* fx = static_cast<FxComponent*>(self->GetComponent(kComp_Fx, nullptr));
            const bool alive = !character || static_cast<entity::ScriptedEntity*>(character)->health > 0.0f;
            if (fx && alive && isFxReaction(reaction()->type))
                fx->SetMode(FxComponent::kMode_None);
            if (const uint32_t loop = reaction()->Anim(3))
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, loop, 0, true, -1);
            field_88[1] = ownReaction(0);
        } else {
            if ((field_28 & kWord_ReactAir) && (state & kState_Cancel)) {
                // Touched ground: the landing reaction takes over.
                if (CombatReaction* land = *CombatReactions().Find(reaction()->reactionLand)) {
                    field_88[1] = land;
                    field_28 &= ~kWord_ReactAir;
                    if (land->field_6C)
                        anim->StopLayer(land->field_6C);
                    anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, land->Anim(0), 0, false, -1);
                    PlayScript(land->script, false);
                }
            }
            setBit(kWord_Free, phaseTime >= phaseMark);
            if (phaseTime < reaction()->Time(2))
                field_28 |= kWord_12;
        }
        // The request made meanwhile is kept for later.
        if (QueuedKind() == 0)
            SetQueuedKind(RequestedKind());
    }
    if ((field_28 & kWord_Reacting) ||
        (character && static_cast<entity::ScriptedEntity*>(character)->health <= 0.0f)) {
        state &= ~kState_Cancel;
        return;
    }

    // -- cancel ---------------------------------------------------------------------
    if (state & kState_Cancel) {
        const uint32_t phase = Phase();
        if (phase != 0 && phase != 5) {
            RemoveAllHitVolumes();
            PlayScript(nullptr, true);
            SetPhase(0);
            phaseTime = 0.0f;
            setAttack(attack()->NextAttack(CombatAttack::kNext_Land));
            if (attack()) {
                state |= 1u << 29;
            } else {
                state = (state & 0x1FFFFFFFu) | (QueuedKind() << 29);
                phaseEnd = FLT_MAX;
            }
        }
    }

    // -- the attack phases (a phase change may run the next phase at once) -----
    bool done;
    do {
        done = true;
        field_28 &= ~kWord_13;
        // Once the request that started the attack was let go (the bit
        // stays set for the whole attack), the next request is queued.
        auto noteRequest = [this]() {
            if (RequestedKind() == 0)
                field_28 |= kWord_NoRequest;
            if ((field_28 & kWord_NoRequest) && QueuedKind() == 0)
                SetQueuedKind(RequestedKind());
        };
        switch (Phase()) {
        case 5: {   // combo window: a new request chains, else back to idle
            field_28 &= ~(kWord_NoRequest | (7u << 25) | kWord_Held);
            if (const uint32_t kind = RequestedKind()) {
                CombatAttack* next = attack()->NextAttack(AttackSlot(kind));
                if (!next)
                    next = Attack(AttackSlot(kind));
                if (next) {
                    setAttack(next);
                    SetPhase(0);
                    phaseTime = 0.0f;
                    phaseEnd = next->PhaseTime(0, 0);
                    done = false;
                }
            } else if (phaseTime >= phaseEnd) {
                SetPhase(0);
                setAttack(nullptr);
                done = false;
                phaseTime = 0.0f;
                phaseEnd = FLT_MAX;
            }
            field_28 |= kWord_Combo;
            setBit(kWord_Free, done);
            break;
        }

        case 4: {   // recovery: a queued attack chains once past the mark
            if (RequestedKind() == 0)
                field_28 |= kWord_NoRequest;
            if ((field_28 & kWord_NoRequest) && QueuedKind() == 0)
                SetQueuedKind(RequestedKind() | (attack()->autoNext & 3));
            // NOTE: when the queued kind has no attack, the console drops it
            // and skips the end-of-phase test this frame.
            bool chained = false;
            bool dropped = false;
            if (const uint32_t kind = QueuedKind(); kind && phaseTime >= phaseMark) {
                CombatAttack* next = attack()->NextAttack(AttackSlot(kind));
                if (!next)
                    next = Attack(AttackSlot(kind));
                if (next) {
                    setAttack(next);
                    phaseTime = 0.0f;
                    SetPhase(0);
                    phaseEnd = next->PhaseTime(0, 0);
                    done = false;
                    chained = true;
                } else {
                    SetQueuedKind(0);
                    dropped = true;
                }
            }
            if (!chained) {
                if (!dropped && phaseTime >= phaseEnd) {
                    SetPhase(5);
                    phaseTime = 0.0f;
                    phaseEnd = attack()->PhaseTime(5, 0);
                    done = false;
                    PlayScript(nullptr, true);
                } else {
                    if (attack()->Flag4A1B522D() && phaseTime < phaseMark)
                        field_28 |= kWord_12;
                    setBit(kWord_Free, phaseTime >= phaseMark);
                }
            }
            setBit(kWord_Combo, !(attack()->flags & CombatAttack::kFlag_D679B744));
            break;
        }

        case 3: {   // active: the hit volume grows and hits
            noteRequest();
            CombatAttack* const a = attack();
            const float t = phaseEnd > 1e-5f ? std::min(1.0f, phaseTime / phaseEnd) : 0.0f;
            const CombatAttack::VolumeShape shape =
                CombatAttack::MakeVolumeShape(a->shape, Lerp(a->ColSize(0), a->ColSize(1), t));
            ape::Matrix34 frame;
            ape::Matrix34FromQuat(frame, a->ColRotation(), Lerp(a->ColOffset(0), a->ColOffset(1), t));
            if (a->flags & CombatAttack::kFlag_559E77BA)
                hitEntities.Clear();
            bool endedByHit = false;
            if (UpdateHitVolumes(dt, &frame, &shape)) {
                // NOTE: the console leaves the whole update here when a hit
                // moved the attack out of the active phase.
                if (Phase() != 3)
                    return;
                if (a->flags & CombatAttack::kFlag_08207E72) {
                    phaseTime = phaseEnd;
                    endedByHit = true;
                }
            }
            a->MeasureBounds(*this, shape);
            if (phaseTime < phaseEnd) {
                if (a->Flag4A1B522D())
                    field_28 |= kWord_12;
                field_28 &= ~kWord_Free;
                setBit(kWord_14, a->Flag74E91E4E());
                break;
            }
            // Over: on to the recovery.
            RemoveAllHitVolumes();
            a->boundsState = uint8_t(std::min<int>(a->boundsState + 1, 3));
            field_28 &= ~kWord_Finishable;
            SetPhase(4);
            phaseTime -= phaseEnd;
            if (script) {
                if (endedByHit && script->FindScriptState(kScript_HitEnd))
                    script->SetState(kScript_HitEnd);
                else
                    script->SetState(kScript_Recover);
            }
            if (a->flags & CombatAttack::kFlag_501DA6AA)
                stopLayer(a->layer);
            float length = a->PhaseTime(4, 0);
            if (length == 0.0f) {
                phaseMark = 0.0f;
            } else {
                phaseEnd = length;
                phaseMark = a->PhaseTime(4, 1);
                length = 0.0f;
                if (a->animF && anim->PlayAnim(1.0f, 0.0f, 0.0f, phaseEnd, a->animF, a->layer, false, -1)) {
                    const float animLength = LayerLength(anim, a->layer);
                    if (phaseMark < 0.0f)
                        phaseMark = animLength;
                    if (phaseEnd < 0.0f)
                        phaseEnd = animLength;
                    anim->SetLayerTime(phaseTime, false, a->layer);
                    length = phaseEnd;
                }
            }
            phaseEnd = QuantizeToFrames(length);
            done = false;
            break;
        }

        case 2: {   // windup: then the hit volume comes up
            noteRequest();
            if (phaseTime < phaseEnd) {
                field_28 &= ~kWord_Free;
                setBit(kWord_14, attack()->Flag74E91E4E());
                break;
            }
            CombatAttack* const a = attack();
            phaseTime -= phaseEnd;
            SetPhase(3);
            if (script)
                script->SetState(kScript_Active);
            float length = a->PhaseTime(3, 0);
            if (length != 0.0f) {
                const bool loop = (a->flags & CombatAttack::kFlag_501DA6AA) != 0;
                phaseEnd = length;
                if (a->animA && anim->PlayAnim(1.0f, 0.25f, controlValue, loop ? -1.0f : length, a->animA,
                                               a->layer, loop, -1)) {
                    if (phaseEnd < 0.0f)
                        phaseEnd = loop ? FLT_MAX : LayerLength(anim, a->layer);
                    anim->SetLayerTime(phaseTime, false, a->layer);
                    length = phaseEnd;
                } else if (length < 0.0f) {
                    length = FLT_MAX;
                }
            }
            const bool lasts = length > 0.0f;
            phaseEnd = QuantizeToFrames(length);

            // The hit volume, at its start size on the attack's bone.
            const CombatAttack::VolumeShape shape = CombatAttack::MakeVolumeShape(a->shape, a->ColSize(0));
            ape::Matrix34 frame;
            ape::Matrix34FromQuat(frame, a->ColRotation(), a->ColOffset(0));
            HitVolumeDamage damage;
            damage.reaction = a->reactType;
            damage.damageTypes = a->damageTypes;
            damage.damage = a->Damage(1);
            damage.impulse = a->Impulse(1);
            damage.sideA = a->Flag621926AD();
            damage.sideB = !(field_28 & kWord_Held);
            damage.attack = a;
            damage.hitScript = a->hitScript;
            if (character) {
                if (entity::Entity* weapon = character->WeaponEntity()) {
                    const uint32_t weaponName = weapon->DefNameHash();
                    if (weaponName == kWeapon_Electric) {
                        damage.reaction = kReact_Electric;
                        damage.damageTypes |= 0x800;
                    } else if (weaponName == kWeapon_400) {
                        damage.damageTypes |= 0x400;
                    }
                }
            }
            AddHitVolume(shape, damage, frame, a->colBoneName);
            a->MeasureBounds(*this, shape);
            if (!lasts) {
                done = false;
                break;
            }
            field_28 &= ~kWord_Free;
            setBit(kWord_14, a->Flag74E91E4E());
            break;
        }

        case 1: {   // start: charge into the charged attack, or wind up
            CombatAttack* a = attack();
            if (phaseEnd >= 0.0f && phaseTime >= phaseEnd && a->NextAttack(CombatAttack::kNext_Charge)) {
                // Held long enough: the charged attack starts over.
                a = a->NextAttack(CombatAttack::kNext_Charge);
                if (character) {
                    if (const CombatAttack* upgrade = a->ResolveUpgrade(character))
                        a = const_cast<CombatAttack*>(upgrade);
                }
                setAttack(a);
                if (PlayScript(a->script, true))
                    script->SetState(kScript_Start);
                phaseTime = 0.0f;
                phaseEnd = a->PhaseTime(1, 0);
                field_28 &= ~kWord_StartLoop;
                phaseMark = a->PhaseTime(1, 1);
                if (phaseMark == 0.0f) {
                    if (a->animCL)
                        anim->StopLayer(a->layer);
                    field_28 |= kWord_StartLoop;
                } else {
                    playAttackAnim(a->animCS, phaseMark, false, &phaseMark);
                }
                done = false;
                break;
            }
            const bool windup = (phaseEnd >= 0.0f && phaseTime >= phaseEnd) ||
                                (HeldKind() == 0 && phaseTime >= phaseMark);
            if (windup) {
                phaseTime = 0.0f;
                SetPhase(2);
                if (character && a->Damage(1) > 0.0f) {
                    // The target is warned (standard enemies may dodge).
                    // NOTE: the console asks the character's virtual slot
                    // 94 for the targeting component.
                    if (auto* targeting = static_cast<const TargetingComponent*>(entity::EntityComponent01(character))) {
                        entity::Entity* target = targeting->NextTarget(0, nullptr);
                        if (target && target->listener) {
                            if (auto* controller = dynamic_cast<levels::ai::AIController*>(target->listener))
                                controller->OnAttacked(character);
                        }
                    }
                }
                if (script)
                    script->SetState(kScript_Windup);
                audio::StopVoice(voice, true);
                if (field_28 & kWord_StartLoop)
                    stopLayer(a->layer);
                stopLayer(a->field_40);
                phaseEnd = a->PhaseTime(2, 0);
                if (phaseEnd != 0.0f && !playAttackAnim(a->animW, phaseEnd, false, &phaseEnd))
                    phaseEnd = 0.0f;
                // A finisher: time slows down on a target the attack would
                // finish (not more often than FreezeTimeMin).
                if ((a->flags & CombatAttack::kFlag_EC86D714) && freezeTimer >= g_combatFreezeTimeMin.Get()) {
                    entity::Entity* target = FindFinishableTarget();
                    setBit(kWord_Finishable, target != nullptr);
                    if (target) {
                        g_game->SetTimeScale(1, g_combatFreezeScalar.Get(),
                                             phaseEnd + g_combatFreezeDuration.Get(), false);
                        freezeTimer = 0.0f;
                    }
                }
                done = false;
                break;
            }
            // Released before the start window: an attack with switch
            // EFF0622E is dropped.
            if ((a->flags & CombatAttack::kFlag_EFF0622E) && HeldKind() == 0 && phaseTime < phaseMark) {
                if (field_28 & kWord_StartLoop)
                    stopLayer(a->layer);
                setAttack(nullptr);
                SetPhase(0);
                phaseTime = 0.0f;
                phaseEnd = 0.0f;
                PlayScript(nullptr, true);
            }
            if (Phase() == 1 && character && character->IsAnimDone(attack()->layer, false) &&
                !(field_28 & kWord_StartLoop)) {
                // The start animation is over: the charge loop plays.
                a = attack();
                field_28 |= kWord_StartLoop;
                if (a->animCL)
                    anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, a->animCL, a->layer, true, -1);
                if (script)
                    script->SetState(kScript_StartLoop);
                if (audio::SoundNameHasDef(a->sound)) {
                    audio::StopVoice(voice, true);
                    voice = audio::PlaySound(a->sound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
                }
            }
            field_28 &= ~kWord_Free;
            field_28 |= kWord_Held;
            if (Phase() == 1) {
                const uint32_t bit = (field_28 & kWord_StartLoop) ? CombatAttack::kFlag_D305ED40
                                                                  : CombatAttack::kFlag_D305ED47;
                setBit(kWord_13, (attack()->flags & bit) != 0);
            }
            break;
        }

        case 0: {   // idle: start the requested (or automatic) attack
            CombatAttack* a = attack();
            phaseEnd = a ? a->PhaseTime(0, 0) : 0.0f;
            if (const uint32_t kind = RequestedKind()) {
                if (!a)
                    a = queuedAttack;
                if (!a) {
                    setAttack(nullptr);
                    a = Attack(AttackSlot(kind));
                }
                setAttack(a);
            } else if (const uint32_t held = HeldKind()) {
                // A held request starts attacks with switch 408701E0.
                CombatAttack* candidate = a ? a : queuedAttack;
                if (!candidate)
                    candidate = Attack(AttackSlot(held));
                a = attack();
                if (candidate && (candidate->flags & CombatAttack::kFlag_408701E0)) {
                    state = (state & 0x1FFFFFFFu) | (held << 29);
                    setAttack(candidate);
                    a = candidate;
                }
            }
            if (!a)
                break;
            // An automatic attack (TimeAuto) waits for its time.
            if (RequestedKind() == 0 && QueuedKind() == 0 && phaseTime < phaseEnd)
                break;
            CombatAttack* const sneak = a->NextAttack(CombatAttack::kNext_Sneak);
            if (sneak && character && character->IdleStateValue(true))
                a = sneak;
            if (character) {
                if (const CombatAttack* upgrade = a->ResolveUpgrade(character))
                    a = const_cast<CombatAttack*>(upgrade);
                if (GamePlayer* player = payingPlayer()) {
                    // The power cost comes off the meter; an attack the
                    // meter cannot pay does not start.
                    // NOTE: the console leaves the meter negative then.
                    const float left = player->meter - a->powerCost;
                    player->HoldMeter(left);
                    if (!(left >= 0.0f))
                        break;
                }
            }
            setAttack(a);
            SetPhase(1);
            queuedAttack = nullptr;
            setBit(kWord_NoRequest, RequestedKind() == 0);
            state &= 0x1FFFFFFFu;
            SetQueuedKind(0);
            field_28 &= ~(kWord_StartLoop | kWord_Finishable);
            hitEntities.Clear();
            controlValue = field_24;
            if (PlayScript(a->script, true))
                script->SetState(kScript_Start);
            phaseTime = 0.0f;
            phaseEnd = a->PhaseTime(1, 0);
            phaseMark = a->PhaseTime(1, 1);
            if (phaseMark == 0.0f) {
                if (a->animCL)
                    anim->StopLayer(a->layer);
            } else {
                playAttackAnim(a->animCS, phaseMark, false, &phaseMark);
            }
            // Attacking breaks the cloak.
            if (auto* fx = static_cast<FxComponent*>(self->GetComponent(kComp_Fx, nullptr))) {
                if (fx->CurrentMode() == FxComponent::kMode_Cloak)
                    fx->SetMode(FxComponent::kMode_None);
            }
            done = false;
            break;
        }

        default:
            break;
        }
    } while (!done);

    // Attacking in phases 1-4; a player's meter does not recharge meanwhile.
    const uint32_t phase = Phase();
    const bool attacking = phase > 0 && phase < 5;
    setBit(kWord_Attacking, attacking);
    if (attacking && attack()->powerCost > 0.0f) {
        if (GamePlayer* player = payingPlayer())
            player->HoldMeter(player->meter);
    }
    state &= ~kState_Cancel;
}

} // namespace components
} // namespace sly

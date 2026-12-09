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
#include "sly/components/ComponentTuning.h"
#include "sly/levels/ai/AIController.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"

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
ape::ApeAnimScriptInstance* CombatComponent::PlayScript(uint32_t scriptHash, bool restart)
{
    constexpr uint32_t kScriptState_End = 0x00010CBBu;   // "End"
    if (script && (scriptHash != 0 || restart)) {
        script->SetState(kScriptState_End);
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
    if (scriptHash == 0)
        return script;
    script = owner->StartScript(scriptHash, 0, true);
    if (!script)
        return nullptr;
    constexpr uint32_t kVar_CollisionGroup = 0x25431D90u;   // NOTE: variable name not known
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
        volume->LinearCastAll(at, at, results);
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
    constexpr uint32_t kFxReactions[] = {0x2DA0A51Du, 0x0020EE36u, 0x00011A6Bu, 0x8CFF6308u};
    constexpr uint32_t kState_Reacting = 0x20000000u;   // field_28 bit 29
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
    PlayScript(0, true);

    // Combat state: everything but the hit volume count (bits 7-10) and the
    // low bits goes; bit 16 is set again.
    field_28 = (field_28 & ~(0xFFFE0000u | 0xF800u | 0x60u)) | 0x10000u;
    state &= 0x001FFFFFu;
    field_1C = 0;
    field_20 = 0;
    field_24 = 0;
    field_2C[0] = 0;
    field_2C[1] = 0;
    field_2C[2] = 0;
    field_2C[3] = 0;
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

} // namespace components
} // namespace sly

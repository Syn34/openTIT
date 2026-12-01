// openTIT - <Receptacle> component (see ReceptacleComponent.h).
#include "sly/components/ReceptacleComponent.h"

#include "sly/entity/EntityDef.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMatrixOps.h"

#include <cmath>

namespace sly {
namespace components {

using entity::Entity;

namespace {
constexpr uint32_t kTypeScripted = 0x2u;    // entity type bit 1
constexpr uint32_t kTypeRigidBody = 0x20u;  // entity type bit 5
constexpr uint32_t kStateHeld = 0x10000000u;
constexpr uint32_t kState_Removed = 0x3E5C25CDu;   // NOTE: name unknown
constexpr float kNoLimit = 3.40282347e+38f;
constexpr uint32_t kState_Arrived = 0x268D69ADu;   // NOTE: name unknown
constexpr float kPi = 3.14159274f;
const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B40

// Spherical interpolation along the shorter way (0x0074C048).
ape::Vec4 QuatSlerp(float t, const ape::Vec4& from, const ape::Vec4& to)
{
    float cosine = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
    ape::Vec4 end = to;
    if (cosine < 0.0f) {
        cosine = -cosine;
        end = {-to.x, -to.y, -to.z, -to.w};
    }
    float a = 1.0f - t;
    float b = t;
    if (cosine < 0.9999f) {
        const float angle = std::acos(cosine);
        const float inverseSine = 1.0f / std::sin(angle);
        a = std::sin((1.0f - t) * angle) * inverseSine;
        b = std::sin(t * angle) * inverseSine;
    }
    return {from.x * a + end.x * b, from.y * a + end.y * b, from.z * a + end.z * b, from.w * a + end.w * b};
}
} // namespace

// @func 0x0025843C ReceptacleComponent::ReceptacleComponent
ReceptacleComponent::ReceptacleComponent(const ReceptacleComponentDesc* desc)
    : EntityComponent(desc), acceptedDefs(desc->acceptedDefs.Count())
{
    lockEntities = desc->lockEntities;
    for (const ReceptacleSlot& source : desc->slots) {
        ReceptacleSlotState slot;
        slot.name = source.name;
        slot.part = source.part;
        slot.bone = source.field08;
        slot.rotation = {source.rot.x, source.rot.y, source.rot.z, 0.0f};
        slot.offset = source.pos;
        // NOTE: the console copies the whole record, including the run-time
        // part, which the parser leaves at its defaults (nothing held, no
        // glide running).
        slot.startPosition = source.vec40;
        slot.startRotation = source.quat50;
        slot.field_70 = source.vec70;
        // A slot sits on the bone named `name`, else on the object `part`.
        if (slot.name != 0) {
            slot.bone = owner->FindBone(slot.name);
            if (slot.bone == -1)
                slot.object = entity::EntityFindObject(owner, slot.part);
        }
        slots.PushBack(slot);
    }
    for (uint32_t def : desc->acceptedDefs)
        acceptedDefs.PushBack(def);
}

// @func 0x002B8798 ReceptacleComponent::~ReceptacleComponent
// @func 0x002B88F0 ReceptacleComponent::~ReceptacleComponent (deleting)
ReceptacleComponent::~ReceptacleComponent() = default;

// @func 0x002B8A80 ReceptacleComponent::Update
// An entity put in flies on a ballistic arc (its launch velocity and the
// world's gravity, scaled by its gravity factor) while it turns to the
// slot's orientation (cosine ease over glideTime); on arrival it loses its
// speed limits, is attached to the slot, both scripts hear of it and a rigid
// body keeps its mass aside (massless while held).
void ReceptacleComponent::Update(float dt)
{
    for (int32_t i = 0; i < heldCount; ++i) {
        ReceptacleSlotState& slot = slots[i];
        if (slot.glideTimer >= slot.glideTime)
            continue;
        float timer = slot.glideTimer + dt;
        if (timer > slot.glideTime)
            timer = slot.glideTime;
        if (timer < 0.0f)
            timer = 0.0f;
        slot.glideTimer = timer;
        Entity* held = slot.held;
        if (!held)
            continue;   // NOTE: the console assumes the slot is occupied

        // NOTE: as in NextSlotPosition, w of the slot rotation is 0.
        ape::Matrix34 target{};
        if (held && held->object)
            target = owner->AttachTransform(slot.bone, slot.object, slot.rotation, slot.offset);
        ape::Vec4 targetRotation{};
        ape::QuatFromMatrix34(targetRotation, target);
        const float ease = (ape::FastCos(kPi - (timer / slot.glideTime) * kPi) + 1.0f) * 0.5f;
        const ape::Vec4 rotation = QuatSlerp(ease, slot.startRotation, targetRotation);
        const float gravityScale = held->GetGravityFactor() * 0.5f * timer * timer;
        const ape::Vec3 gravity = PhysicsWorldGravity();
        const ape::Vec3 position = {slot.startPosition.x + slot.field_70.x * timer + gravity.x * gravityScale,
                                    slot.startPosition.y + slot.field_70.y * timer + gravity.y * gravityScale,
                                    slot.startPosition.z + slot.field_70.z * timer + gravity.z * gravityScale, 0.0f};
        ape::Matrix34 pose{};
        ape::Matrix34FromQuat(pose, rotation, position);
        held->SetVelocity(kZero);
        held->SetTransform(pose);

        if (slot.glideTimer < slot.glideTime)
            continue;
        held->SetVelocity(kZero);
        if (void* body = held->GetRenderObject()) {
            entity::RigidBodySetHalf19A(body, 0.0f);
            RigidBodySetHalf19B(body, 0.0f);
        }
        AttachToSlot(slot, held);
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(held->GetAnimScript()))
            script->SetStateAndUpdate(kState_Arrived);
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript()))
            script->SetStateAndUpdate(kState_Arrived);
        held->SetFlag80(false, -1);
        held->SetTransform(pose);
        if (held->typeBits[0] & kTypeRigidBody) {
            slot.savedMass = RigidEntityMass(held);
            RigidEntitySetMass(held, 0.0f);
        }
    }
}

// The entity hangs from the slot's bone or part.
void ReceptacleComponent::AttachToSlot(const ReceptacleSlotState& slot, Entity* entity)
{
    entity::EntityChildLink link;
    link.offset = slot.offset;
    // NOTE: the console leaves w of the slot rotation undefined (0 here, as
    // in NextSlotPosition).
    link.rotation = {slot.rotation.x, slot.rotation.y, slot.rotation.z, 0.0f};
    link.partName = slot.part;
    link.flags = 0;
    link.child = entity;
    link.parentBone = -1;
    link.childBone = -1;
    entity::EntityAttachChild(owner, link);
}

bool ReceptacleComponent::AcceptsDef(const Entity* entity) const
{
    if (acceptedDefs.Count() == 0)
        return true;
    const uint32_t defName = entity->def ? entity->def->nameHash : 0;
    for (uint32_t accepted : acceptedDefs)
        if (accepted == defName)
            return true;
    return false;
}

// @func 0x002B91EC ReceptacleComponent::CanAccept
bool ReceptacleComponent::CanAccept(const Entity* entity) const
{
    if (!entity || !AcceptsDef(entity))
        return false;
    return heldCount < int32_t(slots.Count());
}

// @func 0x002B92A0 ReceptacleComponent::FreeSlot
int ReceptacleComponent::FreeSlot() const
{
    for (int i = 0; i < int(slots.Count()); ++i)
        if (!slots[i].held)
            return i;
    return -1;
}

// @func 0x002B92F8 ReceptacleComponent::NextSlotPosition
ape::Vec3 ReceptacleComponent::NextSlotPosition() const
{
    if (heldCount >= int32_t(slots.Count()))
        return {0.0f, 0.0f, 0.0f, 0.0f};
    // NOTE: like the console this indexes with -1 when no slot is free
    // although fewer entities are held than there are slots.
    const ReceptacleSlotState& slot = slots[size_t(FreeSlot())];
    // NOTE: the slot's rotation is handed over as a quaternion with an
    // undefined w (the console leaves a register there); 0 is used.
    const ape::Matrix34 at = owner->AttachTransform(slot.bone, slot.object, slot.rotation, slot.offset);
    return at.translation;
}

// @func 0x002B940C ReceptacleComponent::Holds
bool ReceptacleComponent::Holds(const Entity* entity) const
{
    for (int32_t i = 0; i < heldCount; ++i)
        if (slots[i].held == entity)
            return true;
    return false;
}

// @func 0x002B9454 ReceptacleComponent::Insert
// Takes the first free slot. Gliding in: the entity's start transform is
// recorded (Update moves it), it takes the owner's render id and flag 80.
// At once: its body loses its speed limits and it is attached to the slot.
bool ReceptacleComponent::Insert(Entity* entity, const ape::Vec3& target, float glideTime, bool immediate)
{
    for (int32_t i = 0; i < heldCount; ++i)
        if (slots[i].held == entity)
            return false;
    if (!entity || !AcceptsDef(entity) || heldCount >= int32_t(slots.Count()))
        return false;
    for (ReceptacleSlotState& slot : slots) {
        if (slot.held)
            continue;
        slot.held = entity;
        if (!immediate) {
            slot.glideTime = glideTime;
            slot.field_70 = target;
            slot.glideTimer = 0.0f;
            slot.startPosition = entity->Position();
            ape::QuatFromMatrix34(slot.startRotation, entity->transform);
            MarkHeld(entity, true);
            entity->SetRenderId(owner->GetRenderId());
            entity->SetFlag80(true, -1);
        } else {
            MarkHeld(entity, true);
            if (void* body = entity->GetRenderObject()) {
                entity::RigidBodySetHalf19A(body, 0.0f);
                RigidBodySetHalf19B(body, 0.0f);
            }
            AttachToSlot(slot, entity);
        }
        if (lockEntities)
            entity->classBits |= 0x10000u;
        ++heldCount;
        return true;
    }
    return false;
}

// Scripted entities in a slot carry state flag 28.
void ReceptacleComponent::MarkHeld(Entity* entity, bool held)
{
    if (!entity || (entity->typeBits[0] & kTypeScripted) == 0)
        return;
    auto* scripted = static_cast<entity::ScriptedEntity*>(entity);
    scripted->stateFlags = held ? (scripted->stateFlags | kStateHeld) : (scripted->stateFlags & ~kStateHeld);
}

// @func 0x002B99C0 ReceptacleComponent::Remove
// Frees the entity's slot: its body gets its speed limits back, both
// scripts hear of it, a rigid body gets its mass back and the owner lets go.
bool ReceptacleComponent::Remove(Entity* entity)
{
    for (int32_t i = 0; i < heldCount; ++i) {
        ReceptacleSlotState& slot = slots[i];
        if (!entity || slot.held != entity)
            continue;
        if (void* body = entity->GetRenderObject()) {
            entity::RigidBodySetHalf19A(body, kNoLimit);
            RigidBodySetHalf19B(body, kNoLimit);
        }
        slot.held = nullptr;
        --heldCount;
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript()))
            script->SetStateAndUpdate(kState_Removed);
        if (owner) {
            if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript()))
                script->SetStateAndUpdate(kState_Removed);
        }
        MarkHeld(entity, false);
        if (entity->typeBits[0] & kTypeRigidBody)
            RigidEntitySetMass(entity, slot.savedMass);
        owner->DetachChild(entity);
        return true;
    }
    return false;
}

} // namespace components
} // namespace sly

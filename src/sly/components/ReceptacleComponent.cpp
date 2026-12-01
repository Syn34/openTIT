// openTIT - <Receptacle> component (see ReceptacleComponent.h).
#include "sly/components/ReceptacleComponent.h"

#include "sly/entity/EntityDef.h"
#include "sly/components/ComponentHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMatrixOps.h"

namespace sly {
namespace components {

using entity::Entity;

namespace {
constexpr uint32_t kTypeScripted = 0x2u;    // entity type bit 1
constexpr uint32_t kTypeRigidBody = 0x20u;  // entity type bit 5
constexpr uint32_t kStateHeld = 0x10000000u;
constexpr uint32_t kState_Removed = 0x3E5C25CDu;   // NOTE: name unknown
constexpr float kNoLimit = 3.40282347e+38f;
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

// TODO(0x002B8A80 ReceptacleComponent::Update): eases each held entity
// from its start transform to its slot (cosine ease over glideTime), then
// attaches it to the owner and sets both scripts to state 0x268D69AD. The
// vector part could not be decoded yet.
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
    }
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
            entity::EntityChildLink link;
            link.offset = slot.offset;
            // NOTE: the console leaves w of the slot rotation undefined (0
            // here, as in NextSlotPosition).
            link.rotation = {slot.rotation.x, slot.rotation.y, slot.rotation.z, 0.0f};
            link.partName = slot.part;
            link.flags = 0;
            link.child = entity;
            link.parentBone = -1;
            link.childBone = -1;
            entity::EntityAttachChild(owner, link);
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

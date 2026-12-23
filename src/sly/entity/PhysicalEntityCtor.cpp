// openTIT - Physical entity construction and the plain physical spawn
// (0x000E9DD8, 0x000EAC88; see PhysicalEntity.h).
#include "sly/entity/PhysicalEntity.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/objects/EntityPlacements.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kListenerGroup_Physical = 0xABB250AEu;
// Script variable that receives the owner's world object. NOTE: name unknown.
constexpr uint32_t kVar_Owner = ape::NameHash("owner");
// Body properties every physical entity's bodies carry. NOTE: names unknown;
// the second holds the entity.
constexpr uint32_t kProp_A734004D = ape::NameHash("OwnerType");
constexpr uint32_t kProp_A734004D_Value = ape::NameHash("Entity");
constexpr uint32_t kProp_Owner = ape::NameHash("OwnerPtr");
constexpr uint16_t kStateFlag_8000 = 0x8000;
constexpr uint32_t kComp_OffscreenMarker = 0x1E;
} // namespace

// @func 0x000E9DD8 PhysicalEntity::PhysicalEntity
PhysicalEntity::PhysicalEntity(const objects::PhysicalInstanceDesc& desc)
    : ScriptedEntity(desc)
{
    field_1A0 = desc.settings.rotation;
    owner = desc.owner;
    carriedTransform = ape::world::kWorldIdentity;
    field_220 = desc.renderId;
    lifetime = desc.lifetime;
    field_268 = desc.field_FC;
    field_270 &= 0x3FFFF;

    const PhysicalEntityDef* physDef = Def();
    EntityJoinListenerGroup(this, kListenerGroup_Physical, true);
    flags2 |= kEnt2_InListenerGroup;

    if (physDef->templateBody) {
        const char* name = object ? object->GetName() : "<unknown>";
        body = PhysicalEntityCreateBody(physDef->templateBody, name);
        RigidBodySetTransform(body, transform);
        RigidBodySetLinearVelocity(body, desc.settings.field_00);
        RigidBodySetAngularVelocity(body, desc.settings.rotation);
        if (physDef->field_E0 >= 0.0f)
            RigidBodySetHalf19A(body, physDef->field_E0);
        RigidBodySetProperty(body, kProp_A734004D, kProp_A734004D_Value);
        RigidBodySetProperty(body, kProp_Owner, reinterpret_cast<uintptr_t>(this));
        RigidBodyAddContactListener(body, static_cast<EntityInterface17C*>(this));
        RigidBodyAddEntityListener(body, static_cast<EntityInterface180*>(this));
        if (physDef->gravityScale != 1.0f)
            action = PhysicalEntityCreateAction(body, this, 0);
        if (physDef->defFlags & PhysicalEntityDef::kDefFlag_SecondAction)
            action2 = PhysicalEntityCreateAction(body, this, 1);
        if (physDef->field_108 > 0.0f) {
            triggerBody = PhysicalEntityCreateTriggerBody(physDef->templateBody, physDef->field_108, name);
            RigidBodySetTransform(triggerBody, transform);
            RigidBodySetLinearVelocity(triggerBody, desc.settings.field_00);
            RigidBodySetAngularVelocity(triggerBody, desc.settings.rotation);
            RigidBodySetProperty(triggerBody, kProp_A734004D, kProp_A734004D_Value);
            RigidBodySetProperty(triggerBody, kProp_Owner, reinterpret_cast<uintptr_t>(this));
            RigidBodyAddContactListener(triggerBody, static_cast<EntityInterface17C*>(this));
            RigidBodyAddEntityListener(triggerBody, static_cast<EntityInterface180*>(this));
        }
    }

    SetPhysState(kPhys_Enter, 0);
    const bool wasSuspended = (flags & kEnt_Suspended) != 0;
    flags |= kEnt_08;
    if (wasSuspended) {
        flags &= ~uint32_t(kEnt_Suspended);
        OnResume();
    }
    stateFlags |= kStateFlag_8000;
    impactSound = audio::CreateSoundName(physDef->impactSoundName, 0);
    field_270 &= ~0x00100000u;

    if (owner) {
        owner->AddRef();
        if (animScript) {
            ape::ApeAnimScriptVar* var = animScript->FindVar(kVar_Owner);
            if (var && var->GetType() == ape::AnimScriptVarType::Object)
                static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(owner->object);
        }
    }

    if (physDef->carriedDefName) {
        EntityPlacement placement;
        carried = SpawnEntity(physDef->carriedDefName, placement);
    }
    marker = reinterpret_cast<components::OffscreenMarkerComponent*>(GetComponent(kComp_OffscreenMarker));
}

// @func 0x000EAC88 PhysicalEntityDef::Spawn
Entity* PhysicalEntityDef::Spawn(EntityPlacement* placement)
{
    objects::PhysicalInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= 0x2002u;
    placement->FillInstanceDesc(desc);
    auto* entity = new PlainPhysicalEntity(desc);
    entity->OnSpawn();
    return entity;
}

} // namespace entity
} // namespace sly

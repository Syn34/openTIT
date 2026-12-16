// openTIT - The laser field entity's small overrides (see LaserFieldEntity.h).
#include "sly/entity/LaserFieldEntity.h"
#include "sly/entity/PhysicsHooks.h"

#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

namespace {
// Field states (layer 0). NOTE: names guessed from the transitions.
constexpr int kField_Idle = 0;
constexpr int kField_Armed = 1;
constexpr int kField_Tripped = 2;
} // namespace

// @func 0x000C0F08 LaserFieldDef::~LaserFieldDef
// @func 0x000C0F68 LaserFieldDef::~LaserFieldDef (deleting)
LaserFieldDef::~LaserFieldDef()
{
    if (collisionShape)
        HavokRelease(collisionShape);
}

// @func 0x000C0FE8 LaserFieldDef::Spawn
Entity* LaserFieldDef::Spawn(EntityPlacement* placement)
{
    LaserFieldInstanceDesc desc(InstanceName(placement), this);
    placement->FillInstanceDesc(desc);
    auto* field = new LaserFieldEntity(desc);
    field->OnSpawn();
    return field;
}

LaserFieldInstanceDesc::LaserFieldInstanceDesc(const char* instanceName, LaserFieldDef* ownerDef)
    : ScriptedInstanceDesc(4, 0x80, instanceName, ownerDef, nullptr, "", ape::world::kWorldIdentity,
                           ape::world::kWorldUnitScale, ownerDef && ownerDef->field_104,
                           ownerDef && ownerDef->field_105, false, true, false, true, false, false, 0, 0xFF, 0)
{
    typeBits[0] |= kDefClass_LaserField;
    if (ownerDef) {
        arcHeight = ownerDef->field_F4;
        arcApex = ownerDef->field_F8;
        field_FC = ownerDef->field_FC;
    }
}

// @func 0x000B2E18 LaserFieldEntity::LaserFieldEntity
LaserFieldEntity::LaserFieldEntity(const LaserFieldInstanceDesc& desc)
    : ScriptedEntity(desc), start(desc.start), target(desc.target), flightTime(desc.flightTime),
      field_1B8(desc.field_FC)
{
    // The arc rises `arcHeight` above the point `arcApex` of the way along.
    ape::Vec3 dir{target.x - start.x, target.y - start.y, target.z - start.z, 0.0f};
    float length = 1.0f;
    const float lengthSq = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    if (lengthSq >= 1.0e-5f) {
        length = std::sqrt(lengthSq);
        dir = {dir.x / length, dir.y / length, dir.z / length, 0.0f};
    }
    const float along = length * desc.arcApex;
    control = {start.x + dir.x * along, start.y + dir.y * along + desc.arcHeight, start.z + dir.z * along, 0.0f};
    transform.translation = {start.x, start.y, start.z, transform.translation.pad};

    const auto* fieldDef = static_cast<const LaserFieldDef*>(def);
    if (fieldDef->collisionShape) {
        body = ActorPartCloneBody(fieldDef->collisionShape, object ? object->GetName() : "<unknown>",
                                  static_cast<Entity*>(this));
        if (body) {
            RigidBodySetTransform(body, transform);
            RigidBodyAddContactListener(body, static_cast<EntityInterface17C*>(this));
        }
    }
    EntitySetState(this, 0, kField_Idle);

    // Spin: each axis a random rate in the definition's range, either way.
    if (uint8_t* data = EntityStateData(this, 0)) {
        auto* spin = reinterpret_cast<float*>(data);
        const float lo[3] = {fieldDef->rotation.x, fieldDef->rotation.y, fieldDef->rotation.z};
        const float hi[3] = {fieldDef->field_E0.x, fieldDef->field_E0.y, fieldDef->field_E0.z};
        for (int i = 0; i < 3; ++i) {
            const float rate = (hi[i] - lo[i]) * ape::RandomUnit(ape::g_gameRandom) + lo[i];
            // NOTE: the console takes the sign from the low bit of the next generator step.
            spin[i] = ape::RandomUnit(ape::g_gameRandom) < 0.5f ? -rate : rate;
        }
    }
}

// @func 0x00744358 LaserFieldEntity::~LaserFieldEntity
// @func 0x00744394 LaserFieldEntity::~LaserFieldEntity (deleting)
// @func 0x00744468 LaserFieldEntity::~LaserFieldEntity (thunk, +0x17C)
// @func 0x007443FC LaserFieldEntity::~LaserFieldEntity (deleting thunk, +0x17C)
LaserFieldEntity::~LaserFieldEntity() = default;

// @func 0x000C21EC LaserFieldEntity::Interface17CSlot5
// @func 0x000C23D4 LaserFieldEntity::Interface17CSlot5 (thunk, +0x17C)
void LaserFieldEntity::Interface17CSlot5(const void* event)
{
    ContactEventDisable(event);
    if (!body)
        return;
    void* bodyA = ContactEventBody(event, 0);
    void* bodyB = ContactEventBody(event, 1);
    void* other = bodyA == body ? bodyB : (bodyB == body ? bodyA : nullptr);
    Entity* toucher = nullptr;
    if (other && RigidBodyOwnerType(other) == kBodyOwner_Entity)
        toucher = static_cast<Entity*>(RigidBodyOwner(other));
    if (!toucher || !static_cast<const LaserFieldDef*>(def)->playersTrip || !(toucher->classBits & 1))
        return;
    const int state = EntityGetState(this, 0);
    if (state == 0 || state == 1)
        EntitySetState(this, 0, 2);
}

// @func 0x000C1BD0 LaserFieldEntity::Update
bool LaserFieldEntity::Update(float dt)
{
    constexpr int kField_Dead = 3;
    constexpr uint32_t kScript_Landed = 0x1B3650FDu;   // NOTE: name from use

    if (!ScriptedEntity::Update(dt))
        return false;
    switch (GetState(0)) {
    case kField_Idle: {
        // In flight: a quadratic Bezier arc from start over control to target.
        const float u = std::clamp(flightTime > 0.0f ? EntityStateTime(this, 0) / flightTime : 1.0f, 0.0f, 1.0f);
        const float v = 1.0f - u;
        const float a = v * v, b = 2.0f * u * v, c = u * u;
        transform.translation.x = start.x * a + control.x * b + target.x * c;
        transform.translation.y = start.y * a + control.y * b + target.y * c;
        transform.translation.z = start.z * a + control.z * b + target.z * c;
        if (const auto* spin = reinterpret_cast<const float*>(EntityStateData(this, 0))) {
            ape::Quat turn;
            ape::QuatFromEuler(spin[0] * dt, spin[1] * dt, spin[2] * dt, turn);
            ape::Matrix34 rotation;
            ape::Matrix34FromQuat(rotation, turn, ape::world::kWorldZero);
            ape::Matrix34PreMultiply(transform, rotation);
            ape::Matrix34NormalizeAxes(transform);
        }
        SetTransform(transform);
        if (u >= 1.0f) {
            if (body) {
                RigidBodySetTransform(body, transform);
                RigidBodyAddToWorld(body, ~0u);
            }
            if (animScript)
                animScript->SetStateAndUpdate(kScript_Landed);
            SetState(0, kField_Armed);
        }
        return true;
    }
    case kField_Armed:
        if (field_1B8 > 0.0f && EntityStateTime(this, 0) >= field_1B8)
            SetState(0, kField_Tripped);
        return true;
    case kField_Tripped:
        Damage(maxHealth, nullptr, 0);
        SetState(0, kField_Dead);
        return true;
    case kField_Dead:
        return false;
    default:
        return true;
    }
}

// @func 0x000C19C8 LaserFieldEntity::Release
bool LaserFieldEntity::Release(bool kill)
{
    if (kill && body) {
        if (RigidBodyInWorld(body))
            RigidBodyRemoveFromWorld(body);
        // NOTE: the console drops one reference of every constraint of the body.
        for (int i = 0; i < RigidBodyConstraintCount(body); ++i)
            HavokRelease(RigidBodyConstraint(body, i));
        RigidBodyClearUserProperties(body);
        HavokRelease(body);
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x007444AC LaserFieldEntity::GetRenderObject
ape::world::ApeObj* LaserFieldEntity::GetRenderObject() { return static_cast<ape::world::ApeObj*>(body); }

// The four hit handlers share this body on the console (one copy each).
void LaserFieldEntity::Trip(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    const int state = EntityGetState(this, 0);
    if (state == kField_Idle || state == kField_Armed)
        EntitySetState(this, 0, kField_Tripped);
}

// @func 0x007444B4 LaserFieldEntity::OnHitCategory0
void LaserFieldEntity::OnHitCategory0(EntityHitRecord& hit) { (void)hit; }
// @func 0x0074455C LaserFieldEntity::OnHitCategory1
void LaserFieldEntity::OnHitCategory1(EntityHitRecord& hit) { Trip(hit); }
// @func 0x00744600 LaserFieldEntity::OnHitCategory2
void LaserFieldEntity::OnHitCategory2(EntityHitRecord& hit) { Trip(hit); }
// @func 0x007446A4 LaserFieldEntity::OnHitCategory3
void LaserFieldEntity::OnHitCategory3(EntityHitRecord& hit) { Trip(hit); }
// @func 0x007444B8 LaserFieldEntity::OnHitCategory4
void LaserFieldEntity::OnHitCategory4(EntityHitRecord& hit) { Trip(hit); }

} // namespace entity
} // namespace sly

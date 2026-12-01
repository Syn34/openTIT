// openTIT - Stubs for VehiclePhysics.h (no physics layer yet). The operations
// that the entity module's physics hooks already cover forward there.
#include "sly/objects/VehiclePhysics.h"

#include "sly/entity/PhysicsHooks.h"

namespace sly {
namespace objects {

namespace {
void* Raw(const PhysicsBody* body) { return const_cast<PhysicsBody*>(body); }
} // namespace

PhysicsBody* FindWorldBody(const char* name) { (void)name; return nullptr; }
PhysicsBody* CloneBody(const PhysicsBody* source, const char* name) { (void)source; (void)name; return nullptr; }

void ReleaseBody(PhysicsBody* body)
{
    if (!body)
        return;
    RemoveBodyFromWorld(body);
    entity::HavokRelease(body);
}

void BodyRemoveReference(PhysicsBody* body)
{
    if (body)
        entity::HavokRelease(body);
}

void PhysicsRemoveReference(void* object)
{
    if (object)
        entity::HavokRelease(object);
}

void RemoveBodyFromWorld(PhysicsBody* body)
{
    if (body && BodyInWorld(body))
        entity::RigidBodyRemoveFromWorld(body);
}

bool BodyInWorld(const PhysicsBody* body) { return entity::RigidBodyInWorld(Raw(body)); }
const char* BodyName(const PhysicsBody* body) { (void)body; return ""; }
BodyMotion BodyMotionType(const PhysicsBody* body)
{
    switch (entity::RigidBodyMotionType(Raw(body))) {
    case entity::kMotionType_Keyframed: return BodyMotion::Keyframed;
    case entity::kMotionType_Fixed: return BodyMotion::Fixed;
    default: return BodyMotion::Dynamic;
    }
}

ape::Matrix34 BodyTransform(const PhysicsBody* body) { return entity::RigidBodyTransform(Raw(body)); }
ape::Vec3 BodyCenterOfMass(const PhysicsBody* body) { return entity::RigidBodyCenterOfMass(Raw(body)); }
ape::Vec3 BodyLinearVelocity(const PhysicsBody* body) { return entity::RigidBodyLinearVelocity(Raw(body)); }
ape::Vec3 BodyAngularVelocity(const PhysicsBody* body) { (void)body; return {0.0f, 0.0f, 0.0f, 0.0f}; }
float BodyMass(const PhysicsBody* body) { (void)body; return 0.0f; }

void BodySetLinearVelocity(PhysicsBody* body, const ape::Vec3& velocity)
{
    entity::RigidBodySetLinearVelocity(body, velocity);
}
void BodySetAngularVelocity(PhysicsBody* body, const ape::Vec3& velocity) { (void)body; (void)velocity; }
void BodyApplyPointImpulse(PhysicsBody* body, const ape::Vec3& impulse, const ape::Vec3& point)
{
    (void)body; (void)impulse; (void)point;
}
void BodySetTransform(PhysicsBody* body, const ape::Matrix34& transform)
{
    entity::RigidBodySetTransform(body, transform);
}

void BodySetOwner(PhysicsBody* body, void* owner) { (void)body; (void)owner; }
void BodyAddContactListener(PhysicsBody* body, void* listener) { entity::RigidBodyAddContactListener(body, listener); }
void BodyRemoveContactListener(PhysicsBody* body, void* listener)
{
    entity::RigidBodyRemoveContactListener(body, listener);
}
void BodyAddEntityListener(PhysicsBody* body, void* listener) { (void)body; (void)listener; }
void AddBodyToWorld(PhysicsBody* body)
{
    entity::RigidBodyClearHalfA6(body);
    entity::RigidBodyAddToWorld(body, ~0u);
}

uint32_t BodyCollisionGroup(const PhysicsBody* body) { return entity::RigidBodyCollisionGroup(Raw(body)); }

void* CreateSpherePhantom(float radius, uint32_t filterInfo) { (void)radius; (void)filterInfo; return nullptr; }
void ReleasePhantom(void* phantom) { PhysicsRemoveReference(phantom); }

bool ContactNormal(const void* event, const PhysicsBody* from, ape::Vec3& normal)
{
    (void)event; (void)from;
    normal = {0.0f, 0.0f, 0.0f, 0.0f};
    return false;
}

PhysicsBody* ContactBody(const void* event, int index)
{
    return static_cast<PhysicsBody*>(entity::ContactEventBody(event, index));
}
uint32_t BodyCollisionLayer(const PhysicsBody* body) { return entity::RigidBodyFilterInfo(Raw(body)) & 0x1Fu; }
void ContactDisable(const void* event) { entity::ContactEventDisable(event); }
void ContactScaleResponse(const void* event, PhysicsBody* body, const ape::Vec4& factor)
{
    (void)event; (void)body; (void)factor;
}

PhysicsBody* AddedContactBody(const void* event, int index) { (void)event; (void)index; return nullptr; }
uint32_t AddedContactLayer(const void* event, int index) { (void)event; (void)index; return 0; }
ape::Vec3 AddedContactPosition(const void* event) { (void)event; return {0.0f, 0.0f, 0.0f, 0.0f}; }
ape::Vec3 AddedContactNormal(const void* event) { (void)event; return {0.0f, 0.0f, 0.0f, 0.0f}; }
float AddedContactProjectedVelocity(const void* event) { (void)event; return 0.0f; }
bool AddedContactWord08(const void* event) { (void)event; return false; }
void AddedContactReject(const void* event) { (void)event; }
bool AddedContactRejected(const void* event) { (void)event; return false; }
bool ContactRemovedNormal(const void* event, const PhysicsBody* from, ape::Vec3& normal)
{
    (void)event; (void)from;
    normal = {0.0f, 0.0f, 0.0f, 0.0f};
    return false;
}

entity::Entity* BodyOwnerEntity(const PhysicsBody* body)
{
    if (!body || entity::RigidBodyOwnerType(Raw(body)) != entity::kBodyOwner_Entity)
        return nullptr;
    return static_cast<entity::Entity*>(entity::RigidBodyOwner(Raw(body)));
}

void BodySetFixed(PhysicsBody* body) { entity::RigidBodySetMotionType(body, entity::kMotionType_Fixed); }

void ReleaseConstraint(void* constraint) { PhysicsRemoveReference(constraint); }

PhysicsBody* VehicleChassis(const RaycastVehicle* vehicle) { (void)vehicle; return nullptr; }
void VehicleClearDriverInput(RaycastVehicle* vehicle) { (void)vehicle; }
bool VehicleFlagB0(const RaycastVehicle* vehicle) { (void)vehicle; return false; }
int VehicleWheelCount(const RaycastVehicle* vehicle) { (void)vehicle; return -1; }
bool VehicleWheelInContact(const RaycastVehicle* vehicle, int index) { (void)vehicle; (void)index; return false; }
void ReleaseVehicle(RaycastVehicle* vehicle) { PhysicsRemoveReference(vehicle); }

PhysicsBody* CreateSphereBody(const char* name, const SphereBodyInfo& info) { (void)name; (void)info; return nullptr; }
void BodySetCollisionFilterInfo(PhysicsBody* body, uint32_t filterInfo) { (void)body; (void)filterInfo; }
void BodyApplyTorque(PhysicsBody* body, float dt, const ape::Vec3& torque) { (void)body; (void)dt; (void)torque; }
void BodySetAngularDamping(PhysicsBody* body, float damping) { (void)body; (void)damping; }
void BodySetMaxLinearSpeed(PhysicsBody* body, float speed)
{
    if (body)
        entity::RigidBodySetHalf19A(body, speed);
}
void BodyReleaseAttached(PhysicsBody* body) { (void)body; }
uint8_t BodySurfaceMaterial(const PhysicsBody* body) { (void)body; return 0; }

} // namespace objects
} // namespace sly

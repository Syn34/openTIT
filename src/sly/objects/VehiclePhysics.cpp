// openTIT - Stubs for VehiclePhysics.h (no physics layer yet). The operations
// that the entity module's physics hooks already cover forward there.
#include "sly/objects/VehiclePhysics.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/objects/VehicleKit.h"

#include "sly/entity/PhysicsHooks.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"

#include <cmath>
#include <vector>

namespace sly {
namespace objects {

namespace {
void* Raw(const PhysicsBody* body) { return const_cast<PhysicsBody*>(body); }
} // namespace

// Bodies are objects of the PC physics world (sly/physics/PhysicsWorld.h).
physics::Body* AsBody(const PhysicsBody* body)
{
    return body ? static_cast<physics::WorldObject*>(Raw(body))->AsBody() : nullptr;
}

PhysicsBody* FindWorldBody(const char* name)
{
    physics::World* world = physics::CurrentWorld();
    return world ? reinterpret_cast<PhysicsBody*>(static_cast<physics::WorldObject*>(world->FindNamedBody(name)))
                 : nullptr;
}
PhysicsBody* CloneBody(const PhysicsBody* source, const char* name)
{
    return static_cast<PhysicsBody*>(entity::RigidBodyClone(Raw(source), name));
}

bool GamePhysicsWorldExists() { return physics::CurrentWorld() != nullptr; }

// @func 0x0074CC8C WorldGravityVector
// NOTE: the console copies the physics world's gravity vector (+0x50).
ape::Vec3 WorldGravityVector()
{
    physics::World* world = physics::CurrentWorld();
    return {0.0f, world ? world->Gravity() : -9.81f, 0.0f, 0.0f};
}

uint32_t NewCollisionGroup() { return physics::EnsureWorld().NewCollisionGroup(); }

PhysicsBody* CreateChassisBody(const PhysicsBody* source, const ChassisBodyInfo& info)
{
    physics::Body* src = AsBody(source);
    if (!src)
        return nullptr;
    physics::BodyInfo cinfo = src->Info();
    cinfo.filterInfo = info.filterInfo;
    cinfo.motionType = physics::MotionType::Dynamic;
    cinfo.mass = info.mass;
    cinfo.friction = info.friction;
    cinfo.restitution = info.restitution;
    auto* body = new physics::Body(cinfo);
    body->SetLocalCenterOfMass(info.centerOfMass);
    body->SetName(src->Name());
    return reinterpret_cast<PhysicsBody*>(static_cast<physics::WorldObject*>(body));
}

PhysicsBody* CloneBodyFiltered(const PhysicsBody* source, uint32_t filterInfo)
{
    physics::Body* src = AsBody(source);
    if (!src)
        return nullptr;
    physics::BodyInfo cinfo = src->Info();
    cinfo.filterInfo = filterInfo;
    cinfo.motionType = physics::MotionType::Dynamic;
    auto* body = new physics::Body(cinfo);
    body->SetName(src->Name());
    return reinterpret_cast<PhysicsBody*>(static_cast<physics::WorldObject*>(body));
}

PhysicsBody* CloneBodyAsSphere(const PhysicsBody* source, float radius, const char* name)
{
    physics::Body* src = AsBody(source);
    if (!src)
        return nullptr;
    physics::BodyInfo cinfo = src->Info();
    cinfo.shape = physics::Shape::MakeSphere(radius);
    auto* body = new physics::Body(cinfo);
    body->SetName(name);
    return reinterpret_cast<PhysicsBody*>(static_cast<physics::WorldObject*>(body));
}

namespace {
PhysicsBody* CreatePrimitiveBody(const physics::Shape& shape, const PrimitiveBodyInfo& info)
{
    physics::BodyInfo cinfo;
    cinfo.shape = shape;
    cinfo.transform = info.transform;
    cinfo.mass = info.mass;
    cinfo.filterInfo = info.filterInfo;
    switch (info.motion) {
    case BodyMotion::Keyframed: cinfo.motionType = physics::MotionType::Keyframed; break;
    case BodyMotion::Fixed:     cinfo.motionType = physics::MotionType::Fixed; break;
    default:                    cinfo.motionType = physics::MotionType::Dynamic; break;
    }
    auto* body = new physics::Body(cinfo);
    if (info.name)
        body->SetName(info.name);
    return reinterpret_cast<PhysicsBody*>(static_cast<physics::WorldObject*>(body));
}
} // namespace

PhysicsBody* CreateBoxBody(const ape::Vec3& halfExtents, const PrimitiveBodyInfo& info)
{
    return CreatePrimitiveBody(physics::Shape::MakeBox(halfExtents), info);
}

PhysicsBody* CreateSphereBody(float radius, const PrimitiveBodyInfo& info)
{
    return CreatePrimitiveBody(physics::Shape::MakeSphere(radius), info);
}

PhysicsBody* CreateVehicleCharacterBody(const PhysicsBody* source, const VehicleCharacterBodyInfo& info,
                                        void** controller)
{
    if (controller)
        *controller = nullptr;
    physics::Body* src = AsBody(source);
    if (!src)
        return nullptr;
    physics::BodyInfo cinfo = src->Info();
    if (cinfo.motionType != physics::MotionType::Dynamic) {
        cinfo.motionType = physics::MotionType::Dynamic;
        cinfo.mass = 1.0f;
    }
    // One box from the bottom of the sphere to the top of the chassis box.
    const float bottom = std::fmin(info.sphereLift - info.sphereRadius, info.boxLift - info.boxHalfExtents.y);
    const float top = std::fmax(info.sphereLift + info.sphereRadius, info.boxLift + info.boxHalfExtents.y);
    const ape::Vec3 half{std::fmax(info.boxHalfExtents.x, info.sphereRadius), (top - bottom) * 0.5f,
                         std::fmax(info.boxHalfExtents.z, info.sphereRadius), 0.0f};
    cinfo.shape = physics::Shape::MakeBox(half);
    cinfo.shape.hasOffset = true;
    cinfo.shape.offset.translation = {0.0f, (top + bottom) * 0.5f, 0.0f, 0.0f};
    cinfo.transform = info.transform;
    cinfo.filterInfo = info.filterInfo;
    auto* body = new physics::Body(cinfo);
    if (info.name)
        body->SetName(info.name);
    if (controller) {
        body->AddReference();
        *controller = static_cast<physics::WorldObject*>(body);
    }
    return reinterpret_cast<PhysicsBody*>(static_cast<physics::WorldObject*>(body));
}

ape::Aabb BodyShapeLocalBounds(const PhysicsBody* body)
{
    physics::Body* b = AsBody(body);
    if (!b) {
        ape::Aabb box;
        ape::AabbFromPoint(box, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
        return box;
    }
    return b->GetShape().LocalBounds();
}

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
const char* BodyName(const PhysicsBody* body)
{
    const char* name = entity::HavokBodyName(Raw(body));
    return name ? name : "";
}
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
ape::Vec3 BodyAngularVelocity(const PhysicsBody* body)
{
    physics::Body* b = AsBody(body);
    return b ? b->AngularVelocity() : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}
float BodyWorldGravity(const PhysicsBody* body)
{
    physics::Body* b = AsBody(body);
    return (b && b->GetWorld()) ? b->GetWorld()->Gravity() : 0.0f;
}
float BodyMass(const PhysicsBody* body)
{
    physics::Body* b = AsBody(body);
    return b ? b->Mass() : 0.0f;
}

// @func 0x0077CEF8 BodySetLinearVelocity
void BodySetLinearVelocity(PhysicsBody* body, const ape::Vec3& velocity)
{
    entity::RigidBodySetLinearVelocity(body, velocity);
}
void BodySetAngularVelocity(PhysicsBody* body, const ape::Vec3& velocity) { entity::RigidBodySetAngularVelocity(body, velocity); }
void BodyApplyPointImpulse(PhysicsBody* body, const ape::Vec3& impulse, const ape::Vec3& point)
{
    if (physics::Body* b = AsBody(body))
        b->ApplyPointImpulse(impulse, point);
}
void BodySetTransform(PhysicsBody* body, const ape::Matrix34& transform)
{
    entity::RigidBodySetTransform(body, transform);
}

void BodyActivate(PhysicsBody* body)
{
    if (body)
        entity::RigidBodyActivate(body);
}

namespace {

// The vehicle keeps its levelling actions while they are out of the world,
// so the world gets a small forwarding action it may own.
struct ReorientAction;
class ReorientStep : public physics::Action {
public:
    explicit ReorientStep(ReorientAction* action) : m_action(action) {}
    void Apply(physics::World& world, float dt) override;
private:
    ReorientAction* m_action;
};

struct ReorientAction {
    PhysicsBody* body = nullptr;
    ape::Vec3 rotationAxis{};
    ape::Vec3 upAxis{};
    float strength = 0.0f;
    float damping = 0.0f;
    ReorientStep* step = nullptr;   // in the world while set
};

ape::Vec3 Cross3(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
float Dot3(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Turns the body about its rotation axis towards world up: an angular
// velocity change along that axis proportional to the misalignment, less
// the damped spin about it.
void ReorientStep::Apply(physics::World&, float dt)
{
    physics::Body* body = AsBody(m_action->body);
    if (!body || !body->IsDynamic())
        return;
    const ape::Matrix34& frame = body->Transform();
    const ape::Vec3 axis = physics::RotateVector(frame, m_action->rotationAxis);
    const ape::Vec3 currentUp = physics::RotateVector(frame, m_action->upAxis);
    const ape::Vec3 worldUp = {0.0f, 1.0f, 0.0f, 0.0f};
    const float misalignment = Dot3(Cross3(currentUp, worldUp), axis);
    ape::Vec3 spin = body->AngularVelocity();
    const float spinAbout = Dot3(spin, axis);
    const float change = (m_action->strength * misalignment - m_action->damping * spinAbout) * dt * 60.0f;
    spin.x += axis.x * change;
    spin.y += axis.y * change;
    spin.z += axis.z * change;
    body->SetAngularVelocity(spin);
}

} // namespace

// NOTE: hkpReorientAction's exact response is Havok code; the PC action
// applies an angular velocity change scaled for 60 Hz steps.
void* CreateReorientAction(PhysicsBody* body, const ape::Vec3& rotationAxis, const ape::Vec3& upAxis,
                           float strength, float damping)
{
    auto* action = new ReorientAction;
    action->body = body;
    action->rotationAxis = rotationAxis;
    action->upAxis = upAxis;
    action->strength = strength;
    action->damping = damping;
    return action;
}

bool PhysicsActionInWorld(const void* action)
{
    return action && static_cast<const ReorientAction*>(action)->step != nullptr;
}

void AddPhysicsAction(void* action)
{
    auto* reorient = static_cast<ReorientAction*>(action);
    if (!reorient || reorient->step)
        return;
    reorient->step = new ReorientStep(reorient);
    physics::EnsureWorld().AddAction(reorient->step);
}

void RemovePhysicsAction(void* action)
{
    auto* reorient = static_cast<ReorientAction*>(action);
    if (!reorient || !reorient->step)
        return;
    if (physics::World* world = physics::CurrentWorld())
        world->RemoveAction(reorient->step);   // the world deletes it
    reorient->step = nullptr;
}

void PhysicsActionSetStrength(void* action, float strength)
{
    if (action)
        static_cast<ReorientAction*>(action)->strength = strength;
}

void ReleasePhysicsAction(void* action)
{
    RemovePhysicsAction(action);
    delete static_cast<ReorientAction*>(action);
}

void BodySetOwner(PhysicsBody* body, void* owner)
{
    entity::RigidBodySetProperty(body, entity::kBodyOwnerTypeKey, entity::kBodyOwner_Entity);
    entity::RigidBodySetProperty(body, entity::kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(owner));
}
void BodyAddContactListener(PhysicsBody* body, void* listener) { entity::RigidBodyAddContactListener(body, listener); }
void BodyRemoveContactListener(PhysicsBody* body, void* listener)
{
    entity::RigidBodyRemoveContactListener(body, listener);
}
void BodyAddEntityListener(PhysicsBody* body, void* listener) { entity::RigidBodyAddEntityListener(body, listener); }
void AddBodyToWorld(PhysicsBody* body)
{
    entity::RigidBodyClearHalfA6(body);
    entity::RigidBodyAddToWorld(body, ~0u);
}

uint32_t BodyCollisionGroup(const PhysicsBody* body) { return entity::RigidBodyCollisionGroup(Raw(body)); }

void* CreateSpherePhantom(float radius, uint32_t filterInfo)
{
    auto* phantom = new physics::Phantom(physics::Shape::MakeSphere(radius), physics::IdentityFrame());
    phantom->SetFilterInfo(filterInfo);
    physics::EnsureWorld().Add(phantom);
    return static_cast<physics::WorldObject*>(phantom);
}
void ReleasePhantom(void* phantom)
{
    auto* object = static_cast<physics::WorldObject*>(phantom);
    if (object && object->GetWorld())
        object->GetWorld()->Remove(object);
    PhysicsRemoveReference(phantom);
}

bool ContactNormal(const void* event, const PhysicsBody* from, ape::Vec3& normal)
{
    normal = entity::ContactEventNormal(event);
    if (entity::ContactEventBody(event, 1) == Raw(from))
        normal = {-normal.x, -normal.y, -normal.z, 0.0f};
    return true;
}

PhysicsBody* ContactBody(const void* event, int index)
{
    return static_cast<PhysicsBody*>(entity::ContactEventBody(event, index));
}
uint32_t BodyCollisionLayer(const PhysicsBody* body) { return entity::RigidBodyFilterInfo(Raw(body)) & 0x1Fu; }
void ContactDisable(const void* event) { entity::ContactEventDisable(event); }
void ContactScaleResponse(const void* event, PhysicsBody* body, const ape::Vec4& factor)
{
    auto* point = static_cast<physics::ContactPointEvent*>(const_cast<void*>(event));
    if (!point)
        return;
    // NOTE: the PC response is linear and uses the x factor for every axis.
    for (int i = 0; i < 2; ++i)
        if (Raw(body) == static_cast<physics::WorldObject*>(point->bodies[i]))
            point->invMassScale[i] = factor.x;
}

PhysicsBody* AddedContactBody(const void* event, int index) { return ContactBody(event, index); }
uint32_t AddedContactLayer(const void* event, int index) { return BodyCollisionLayer(ContactBody(event, index)); }
ape::Vec3 AddedContactPosition(const void* event) { return entity::ContactEventPosition(event); }
ape::Vec3 AddedContactNormal(const void* event) { return entity::ContactEventNormal(event); }
float AddedContactProjectedVelocity(const void* event) { return entity::ContactEventProjectedVelocity(event); }
bool AddedContactWord08(const void* event) { (void)event; return false; }
void AddedContactReject(const void* event) { entity::ContactEventDisable(event); }
bool AddedContactRejected(const void* event) { return entity::ContactEventIsDisabled(event); }
bool ContactRemovedNormal(const void* event, const PhysicsBody* from, ape::Vec3& normal)
{
    const auto* point = static_cast<const physics::ContactPointEvent*>(event);
    normal = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!point)
        return false;
    // The event's normal runs from body 1 to body 0.
    const float sign = Raw(from) == static_cast<const physics::WorldObject*>(point->bodies[0]) ? -1.0f : 1.0f;
    normal = {point->normal.x * sign, point->normal.y * sign, point->normal.z * sign, 0.0f};
    return true;
}

entity::Entity* BodyOwnerEntity(const PhysicsBody* body)
{
    if (!body || entity::RigidBodyOwnerType(Raw(body)) != entity::kBodyOwner_Entity)
        return nullptr;
    return static_cast<entity::Entity*>(entity::RigidBodyOwner(Raw(body)));
}

void BodySetFixed(PhysicsBody* body) { entity::RigidBodySetMotionType(body, entity::kMotionType_Fixed); }

void ReleaseConstraint(void* constraint) { PhysicsRemoveReference(constraint); }

PhysicsBody* VehicleChassis(const RaycastVehicle* vehicle) { return vehicle ? vehicle->chassis : nullptr; }
void VehicleClearDriverInput(RaycastVehicle* vehicle)
{
    if (vehicle && vehicle->driverStatus)
        *vehicle->driverStatus = VehicleDriverStatus();
}
bool VehicleFlagB0(const RaycastVehicle* vehicle) { return vehicle && vehicle->flagB0; }
int VehicleWheelCount(const RaycastVehicle* vehicle)
{
    return (vehicle && vehicle->data) ? vehicle->data->numWheels : -1;
}
namespace {
// The simulation state of wheel `index` (VehicleSim.cpp); null before the
// first step or out of range.
const VehicleWheelState* WheelState(const RaycastVehicle* vehicle, int index)
{
    if (!vehicle || index < 0 || size_t(index) >= vehicle->wheelStates.size())
        return nullptr;
    return &vehicle->wheelStates[size_t(index)];
}
} // namespace

bool VehicleWheelInContact(const RaycastVehicle* vehicle, int index)
{
    const VehicleWheelState* w = WheelState(vehicle, index);
    return w && w->inContact;
}
// Havok's contact normal points into the ground: the negated surface normal.
ape::Vec3 VehicleWheelContactNormal(const RaycastVehicle* vehicle, int index)
{
    const VehicleWheelState* w = WheelState(vehicle, index);
    if (!w || !w->inContact)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    return {-w->contactNormal.x, -w->contactNormal.y, -w->contactNormal.z, 0.0f};
}
float VehicleWheelSkidEnergy(const RaycastVehicle* vehicle, int index)
{
    const VehicleWheelState* w = WheelState(vehicle, index);
    return w ? w->skidEnergy : 0.0f;
}
// The wheel centre sits along the suspension at its current length; the
// wheel turns by its steering angle about the chassis up axis and spins
// about its axle (the chassis right axis).
ape::Matrix34 VehicleWheelTransform(const RaycastVehicle* vehicle, int index)
{
    const PhysicsBody* chassis = VehicleChassis(vehicle);
    ape::Matrix34 frame;
    ape::Matrix34FromTranslation(frame, {0.0f, 0.0f, 0.0f, 0.0f});
    if (!chassis)
        return frame;
    frame = BodyTransform(chassis);
    const VehicleWheelState* w = WheelState(vehicle, index);
    if (!w)
        return frame;
    auto turn = [](const ape::Vec3& v, const ape::Vec3& axis, float angle) {
        const float c = std::cos(angle), s = std::sin(angle);
        const ape::Vec3 cross = Cross3(axis, v);
        const float along = Dot3(axis, v) * (1.0f - c);
        return ape::Vec3{v.x * c + cross.x * s + axis.x * along, v.y * c + cross.y * s + axis.y * along,
                         v.z * c + cross.z * s + axis.z * along, 0.0f};
    };
    const ape::Vec3 up = frame.yAxis;
    ape::Vec3 axes[3] = {frame.xAxis, frame.yAxis, frame.zAxis};
    for (ape::Vec3& axis : axes)
        axis = turn(axis, up, w->steeringAngle);
    const ape::Vec3 axle = axes[0];
    for (ape::Vec3& axis : axes)
        axis = turn(axis, axle, w->spinAngle);
    frame.xAxis = axes[0];
    frame.yAxis = axes[1];
    frame.zAxis = axes[2];
    frame.translation = {w->hardpoint.x + w->direction.x * w->suspensionLength,
                         w->hardpoint.y + w->direction.y * w->suspensionLength,
                         w->hardpoint.z + w->direction.z * w->suspensionLength, 0.0f};
    return frame;
}
float VehicleWheelSpinVelocity(const RaycastVehicle* vehicle, int index)
{
    const VehicleWheelState* w = WheelState(vehicle, index);
    return w ? w->spinVelocity : 0.0f;
}
float VehicleSpeedMph(const RaycastVehicle* vehicle)
{
    constexpr float kMetresPerSecondToMph = 1.0f / 0.44704f;
    const PhysicsBody* chassis = VehicleChassis(vehicle);
    if (!chassis)
        return 0.0f;
    const ape::Vec3 v = BodyLinearVelocity(chassis);
    const ape::Vec3 forward = BodyTransform(chassis).zAxis;
    return (v.x * forward.x + v.y * forward.y + v.z * forward.z) * kMetresPerSecondToMph;
}
float VehicleSteeringAngle(const RaycastVehicle* vehicle) { return vehicle ? vehicle->mainSteeringAngle : 0.0f; }
// Each wheel sliding harder than the minimum tyre mark energy adds its
// contact point to its strip (oldest points dropped past the strip length).
void VehicleUpdateTyremarks(RaycastVehicle* vehicle, float dt)
{
    (void)dt;
    if (!vehicle || !vehicle->tyremarks)
        return;
    VehicleTyremarks& marks = *vehicle->tyremarks;
    for (size_t i = 0; i < marks.strips.size() && i < vehicle->wheelStates.size(); ++i) {
        const VehicleWheelState& w = vehicle->wheelStates[i];
        if (!w.inContact || std::fabs(w.skidEnergy) < marks.minTyremarkEnergy || marks.pointsPerWheel <= 0)
            continue;
        std::vector<ape::Vec3>& strip = marks.strips[i];
        if (int(strip.size()) >= marks.pointsPerWheel)
            strip.erase(strip.begin());
        strip.push_back(w.contactPoint);
    }
}
void ReleaseVehicle(RaycastVehicle* vehicle)
{
    if (!vehicle)
        return;
    RemoveVehicleFromWorld(vehicle);
    ReleaseBody(vehicle->chassis);
    delete vehicle;
}

// Havok's formula: the wheels' rpm at the top speed (mph -> km/h -> m/s ->
// rpm) in the top gear must be the engine's maximum.
float PrimaryTransmissionRatio(float topSpeed, float wheelRadius, float maxRPM, float topGearRatio)
{
    constexpr float kMphToKmh = 1.605f;
    constexpr float kTwoPi = 6.2831855f;
    const float wheelRPM = topSpeed * kMphToKmh / 3.6f / wheelRadius * 60.0f / kTwoPi;
    return maxRPM / wheelRPM / topGearRatio;
}

VehicleTyremarks::VehicleTyremarks(const VehicleKitData& data, int points)
    : pointsPerWheel(points), strips(size_t(data.numWheels > 0 ? data.numWheels : 0))
{
    for (std::vector<ape::Vec3>& strip : strips)
        strip.reserve(size_t(points > 0 ? points : 0));
}

PhysicsBody* CreateSphereBody(const char* name, const SphereBodyInfo& info)
{
    physics::BodyInfo cinfo;
    cinfo.shape = physics::Shape::MakeSphere(info.radius);
    cinfo.mass = info.mass;
    cinfo.gravityFactor = info.gravityFactor;
    cinfo.friction = info.friction;
    cinfo.restitution = info.restitution;
    auto* body = new physics::Body(cinfo);
    body->SetMaxAngularVelocity(info.maxAngularSpeed);
    if (name)
        body->SetName(name);
    return reinterpret_cast<PhysicsBody*>(static_cast<physics::WorldObject*>(body));
}
void BodySetCollisionFilterInfo(PhysicsBody* body, uint32_t filterInfo)
{
    if (physics::Body* b = AsBody(body))
        b->SetFilterInfo(filterInfo);
}
// NOTE: the torque is applied as an angular velocity change with the shape
// taken as a unit-inertia solid (the PC bodies keep no inertia tensor).
void BodyApplyTorque(PhysicsBody* body, float dt, const ape::Vec3& torque)
{
    physics::Body* b = AsBody(body);
    if (!b || !b->IsDynamic())
        return;
    const float scale = dt / b->Mass();
    ape::Vec3 spin = b->AngularVelocity();
    spin.x += torque.x * scale;
    spin.y += torque.y * scale;
    spin.z += torque.z * scale;
    b->SetAngularVelocity(spin);
}
void BodySetAngularDamping(PhysicsBody* body, float damping)
{
    if (physics::Body* b = AsBody(body))
        b->SetAngularDamping(damping);
}
void BodySetMaxLinearSpeed(PhysicsBody* body, float speed)
{
    if (body)
        entity::RigidBodySetHalf19A(body, speed);
}
float BodyMaxLinearSpeed(const PhysicsBody* body)
{
    physics::Body* b = AsBody(body);
    return b ? b->MaxLinearVelocity() : 200.0f;
}
// The list is the entity's constraints (getNumConstraints / getConstraint):
// each constraint linking the body goes.
void BodyReleaseAttached(PhysicsBody* body)
{
    physics::Body* b = AsBody(body);
    physics::World* world = b ? b->GetWorld() : nullptr;
    if (!world)
        return;
    std::vector<physics::Constraint*> linked;
    for (physics::Constraint* constraint : world->Constraints())
        if (constraint->Involves(b))
            linked.push_back(constraint);
    for (physics::Constraint* constraint : linked)
        world->RemoveConstraint(constraint);
}
uint8_t BodySurfaceMaterial(const PhysicsBody* body)
{
    constexpr uint32_t kProp_SurfaceMaterial = 0x2CC3F147u;
    const physics::Body* b = AsBody(body);
    return b ? uint8_t(b->GetProperty(kProp_SurfaceMaterial, 0)) : 0;
}

// NOTE: the PC physics world has no character rigid body; the support is
// found with a ray down from the body's origin through the bottom of its
// shape. Surfaces steeper than 60 degrees (Havok's default maximum slope)
// only let the body slide.
SupportState BodySupportPoints(PhysicsBody* body, float dt, std::vector<SupportPoint>& points)
{
    constexpr float kProbeMargin = 0.1f;        // reach below the shape
    constexpr float kMaxSlopeCos = 0.5f;        // cos(60 degrees)
    constexpr int kMaxHits = 8;
    (void)dt;
    points.clear();
    physics::Body* b = AsBody(body);
    if (!b || !b->InWorld())
        return SupportState::Unsupported;

    const ape::Vec3 origin = b->Position();
    const float below = std::fmax(0.0f, -b->GetShape().LocalBounds().min.y);
    const float reach = below + kProbeMargin;
    const ape::Vec3 end = {origin.x, origin.y - reach, origin.z, 0.0f};
    physics::RayHit hits[kMaxHits];
    const int count = physics::CastRayAll(origin, end, hits, kMaxHits);
    const physics::RayHit* nearest = nullptr;
    for (int i = 0; i < count; ++i) {
        if (hits[i].body == static_cast<void*>(static_cast<physics::WorldObject*>(b)) || hits[i].normal.y <= 0.0f)
            continue;
        if (!nearest || hits[i].fraction < nearest->fraction)
            nearest = &hits[i];
    }
    if (!nearest)
        return SupportState::Unsupported;

    const float travelled = reach * nearest->fraction;
    SupportPoint point;
    point.position = {origin.x, origin.y - travelled, origin.z, 0.0f};
    point.normal = nearest->normal;
    point.distance = travelled - below;
    points.push_back(point);
    return nearest->normal.y >= kMaxSlopeCos ? SupportState::Supported : SupportState::Sliding;
}

GroundInfo BodyGround(PhysicsBody* body, const std::vector<SupportPoint>& points, SupportState state)
{
    (void)body;
    GroundInfo ground;
    ground.state = state;
    if (points.empty())
        return ground;
    ape::Vec3 sum = {0.0f, 0.0f, 0.0f, 0.0f};
    float distance = 0.0f;
    for (const SupportPoint& p : points) {
        sum = {sum.x + p.normal.x, sum.y + p.normal.y, sum.z + p.normal.z, 0.0f};
        distance += p.distance;
    }
    const float length = std::sqrt(sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
    if (length > 1e-6f)
        ground.normal = {sum.x / length, sum.y / length, sum.z / length, 0.0f};
    ground.distanceExcess = std::fmax(0.0f, distance / float(points.size()));
    return ground;
}

} // namespace objects
} // namespace sly

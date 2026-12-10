// openTIT - The PC simulation step of the raycast vehicle kit (VehicleKit.h).
//
// On the console the Havok vehicle kit (hkpVehicleInstance, an hkpUnaryAction
// in the world) steps each wheeled vehicle: wheel raycasts, the default
// suspension, engine, transmission, brakes, aerodynamics and velocity damper,
// and a friction solver between the wheels and the ground. That code is
// Havok's, not the game's; the port steps the same components with a plain
// model written for the PC physics world:
//   * one ray per wheel from the suspension hardpoint along the suspension
//     direction, as long as the suspension plus the wheel radius;
//   * a spring/damper per wheel (strength and dampings in units of chassis
//     mass per wheel, as the Havok parameters are);
//   * engine torque from a piecewise-linear torque curve over the rpm, sent
//     through the current gear and the primary ratio to the driven wheels;
//   * brake torque per wheel (handbrake on the connected wheels);
//   * a friction-limited impulse at each contact that removes the sideways
//     slip; whatever exceeds the limit is the wheel's skid energy.
// NOTE: none of this is decoded from the binary (no game addresses here);
// the forces are tuned to keep the Havok parameter meanings.
#include "sly/objects/VehicleKit.h"
#include "sly/objects/VehiclePhysics.h"

#include "sly/physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace objects {

physics::Body* AsBody(const PhysicsBody* body);   // VehiclePhysics.cpp

namespace {

ape::Vec3 V(float x, float y, float z) { return {x, y, z, 0.0f}; }
ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x + b.x, a.y + b.y, a.z + b.z); }
ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
ape::Vec3 Mul(const ape::Vec3& a, float s) { return V(a.x * s, a.y * s, a.z * s); }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
ape::Vec3 Unit(const ape::Vec3& v, const ape::Vec3& fallback)
{
    const float len = std::sqrt(Dot(v, v));
    return len > 1e-6f ? Mul(v, 1.0f / len) : fallback;
}
// v turned about the unit `axis` by `angle`.
ape::Vec3 Rotate(const ape::Vec3& v, const ape::Vec3& axis, float angle)
{
    const float c = std::cos(angle), s = std::sin(angle);
    return Add(Add(Mul(v, c), Mul(Cross(axis, v), s)), Mul(axis, Dot(axis, v) * (1.0f - c)));
}

constexpr float kRadPerSecToRpm = 60.0f / 6.2831855f;

// Torque factor of the engine at `rpm`: torqueFactorAtMinRPM at minRPM, 1 at
// optRPM, torqueFactorAtMaxRPM at maxRPM, linear in between.
float TorqueFactor(const VehicleEngine& e, float rpm)
{
    if (rpm <= e.optRPM) {
        const float span = e.optRPM - e.minRPM;
        const float t = span > 0.0f ? std::clamp((rpm - e.minRPM) / span, 0.0f, 1.0f) : 1.0f;
        return e.torqueFactorAtMinRPM + (1.0f - e.torqueFactorAtMinRPM) * t;
    }
    const float span = e.maxRPM - e.optRPM;
    const float t = span > 0.0f ? std::clamp((rpm - e.optRPM) / span, 0.0f, 1.0f) : 1.0f;
    return 1.0f + (e.torqueFactorAtMaxRPM - 1.0f) * t;
}

// Engine braking factor at `rpm` (same curve over the resistance factors).
float ResistanceFactor(const VehicleEngine& e, float rpm)
{
    if (rpm <= e.optRPM) {
        const float span = e.optRPM - e.minRPM;
        const float t = span > 0.0f ? std::clamp((rpm - e.minRPM) / span, 0.0f, 1.0f) : 1.0f;
        return e.resistanceFactorAtMinRPM + (e.resistanceFactorAtOptRPM - e.resistanceFactorAtMinRPM) * t;
    }
    const float span = e.maxRPM - e.optRPM;
    const float t = span > 0.0f ? std::clamp((rpm - e.optRPM) / span, 0.0f, 1.0f) : 1.0f;
    return e.resistanceFactorAtOptRPM + (e.resistanceFactorAtMaxRPM - e.resistanceFactorAtOptRPM) * t;
}

class VehicleStepAction : public physics::Action {
public:
    explicit VehicleStepAction(RaycastVehicle* vehicle) : m_vehicle(vehicle) {}
    void Apply(physics::World&, float dt) override { StepVehicle(*m_vehicle, dt); }

private:
    RaycastVehicle* m_vehicle;
};

// Total ratio from the engine to the wheels in the current gear.
float DriveRatio(const RaycastVehicle& v)
{
    const VehicleTransmission& t = *v.transmission;
    float gearRatio = t.reverseGearRatio;
    if (!v.reversing)
        gearRatio = t.gearsRatio.empty() ? 1.0f : t.gearsRatio[size_t(std::clamp(v.gear, 0, int(t.gearsRatio.size()) - 1))];
    return gearRatio * t.primaryTransmissionRatio * (v.reversing ? -1.0f : 1.0f);
}

} // namespace

void StepVehicle(RaycastVehicle& v, float dt)
{
    physics::Body* chassis = AsBody(v.chassis);
    if (!chassis || !chassis->IsDynamic() || dt <= 0.0f || !v.data || !v.suspension || !v.driverStatus)
        return;
    physics::World* world = chassis->GetWorld();
    if (!world)
        return;
    const VehicleKitData& data = *v.data;
    const int wheelCount = std::max(int(data.numWheels), 0);
    v.wheelStates.resize(size_t(wheelCount));

    const ape::Matrix34& frame = chassis->Transform();
    const ape::Vec3 up = Unit(physics::RotateVector(frame, data.up), V(0.0f, 1.0f, 0.0f));
    const ape::Vec3 forward = Unit(physics::RotateVector(frame, data.forward), V(0.0f, 0.0f, 1.0f));
    const ape::Vec3 com = chassis->CenterOfMass();
    const ape::Vec3 linear = chassis->LinearVelocity();
    const ape::Vec3 angular = chassis->AngularVelocity();
    const float mass = chassis->Mass();
    const float forwardSpeed = Dot(linear, forward);
    auto pointVelocity = [&](const ape::Vec3& p) { return Add(linear, Cross(angular, Sub(p, com))); };

    // Driver input and steering.
    VehicleFilteredInput input;
    if (v.driverInput)
        v.driverInput->CalcDriverInput(dt, v, *v.driverStatus, input);
    VehicleSteeringOutput steering;
    if (v.steering)
        v.steering->CalcSteering(forwardSpeed, input, steering);
    v.mainSteeringAngle = steering.mainAngle;

    // Wheel rays.
    int contacts = 0;
    for (int i = 0; i < wheelCount; ++i) {
        VehicleWheelState& w = v.wheelStates[size_t(i)];
        const float radius = size_t(i) < data.wheels.size() ? data.wheels[size_t(i)].radius : 0.0f;
        const VehicleSuspension::Wheel* susp =
            size_t(i) < v.suspension->wheels.size() ? &v.suspension->wheels[size_t(i)] : nullptr;
        const float length = susp ? susp->length : 0.0f;
        w.hardpoint = physics::TransformPoint(frame, susp ? susp->hardpointChassisSpace : V(0.0f, 0.0f, 0.0f));
        w.direction = Unit(physics::RotateVector(frame, susp ? susp->directionChassisSpace : V(0.0f, -1.0f, 0.0f)),
                           Mul(up, -1.0f));
        w.steeringAngle = size_t(i) < steering.wheelAngles.size() ? steering.wheelAngles[size_t(i)] : 0.0f;
        const float reach = length + radius;
        physics::RayResult hit;
        const uint32_t filter = v.wheelCollide ? v.wheelCollide->filterInfo : 0;
        w.inContact = reach > 0.0f &&
                      world->CastRayClosest(w.hardpoint, Add(w.hardpoint, Mul(w.direction, reach)), filter, hit) &&
                      hit.object != static_cast<physics::WorldObject*>(chassis);
        if (w.inContact) {
            w.suspensionLength = std::clamp(hit.fraction * reach - radius, 0.0f, length);
            w.contactNormal = Unit(hit.normal, up);
            w.contactPoint = Add(w.hardpoint, Mul(w.direction, hit.fraction * reach));
            ++contacts;
        } else {
            w.suspensionLength = length;
            w.contactNormal = V(0.0f, 0.0f, 0.0f);
        }
        w.suspensionForce = 0.0f;
        w.skidEnergy = 0.0f;
    }

    // Suspension springs.
    const float massPerWheel = wheelCount > 0 ? mass / float(wheelCount) : mass;
    for (int i = 0; i < wheelCount; ++i) {
        VehicleWheelState& w = v.wheelStates[size_t(i)];
        if (!w.inContact || size_t(i) >= v.suspension->springs.size())
            continue;
        const VehicleSuspension::Spring& spring = v.suspension->springs[size_t(i)];
        const float compression = v.suspension->wheels[size_t(i)].length - w.suspensionLength;
        // Closing speed of the hardpoint towards the ground along the suspension.
        const float closing = Dot(pointVelocity(w.hardpoint), w.direction);
        const float damping = closing > 0.0f ? spring.dampingCompression : spring.dampingRelaxation;
        const float force = std::max(massPerWheel * (spring.strength * compression + damping * closing), 0.0f);
        w.suspensionForce = force;
        chassis->ApplyPointImpulse(Mul(w.contactNormal, force * dt), w.hardpoint);
    }

    // Engine and gearbox.
    float driveTorque = 0.0f;
    if (v.engine && v.transmission) {
        const VehicleEngine& engine = *v.engine;
        VehicleTransmission& gearbox = *v.transmission;
        // Engine speed from the driven wheels' spin.
        float spin = 0.0f, ratioSum = 0.0f;
        for (int i = 0; i < wheelCount; ++i) {
            const float share = size_t(i) < gearbox.wheelsTorqueRatio.size() ? gearbox.wheelsTorqueRatio[size_t(i)] : 0.0f;
            spin += v.wheelStates[size_t(i)].spinVelocity * share;
            ratioSum += share;
        }
        if (ratioSum > 0.0f)
            spin /= ratioSum;
        v.reversing = input.reverse;
        const float ratio = DriveRatio(v);
        v.rpm = std::max(std::fabs(spin * ratio) * kRadPerSecToRpm, engine.minRPM);
        if (v.clutchTimer > 0.0f) {
            v.clutchTimer -= dt;
        } else if (!v.reversing && !gearbox.gearsRatio.empty()) {
            if (v.rpm > gearbox.upshiftRPM && v.gear + 1 < int(gearbox.gearsRatio.size())) {
                ++v.gear;
                v.clutchTimer = gearbox.clutchDelayTime;
            } else if (v.rpm < gearbox.downshiftRPM && v.gear > 0) {
                --v.gear;
                v.clutchTimer = gearbox.clutchDelayTime;
            }
        }
        if (v.clutchTimer <= 0.0f) {
            float torque = engine.maxTorque * TorqueFactor(engine, v.rpm) * input.accelerator;
            torque -= engine.maxTorque * ResistanceFactor(engine, v.rpm) * (1.0f - input.accelerator) *
                      (spin * ratio >= 0.0f ? 1.0f : -1.0f) * (std::fabs(spin) > 0.1f ? 1.0f : 0.0f);
            if (v.rpm >= engine.maxRPM && input.accelerator > 0.0f)
                torque = std::min(torque, 0.0f);   // rev limiter
            driveTorque = torque * DriveRatio(v);
        }
    }

    // Per wheel: drive, brake, side friction; spin.
    for (int i = 0; i < wheelCount; ++i) {
        VehicleWheelState& w = v.wheelStates[size_t(i)];
        const VehicleKitData::Wheel* params = size_t(i) < data.wheels.size() ? &data.wheels[size_t(i)] : nullptr;
        const float radius = params && params->radius > 0.0f ? params->radius : 0.5f;
        const float share = v.transmission && size_t(i) < v.transmission->wheelsTorqueRatio.size()
                                ? v.transmission->wheelsTorqueRatio[size_t(i)]
                                : 0.0f;
        float brakeTorque = 0.0f;
        if (v.brake && size_t(i) < v.brake->wheels.size()) {
            const VehicleBrake::Wheel& b = v.brake->wheels[size_t(i)];
            brakeTorque = b.maxBreakingTorque * input.brake;
            if (input.handbrake && b.isConnectedToHandbrake)
                brakeTorque = b.maxBreakingTorque;
        }
        const float wheelDrive = driveTorque * share;
        const float wheelInertia = std::max(params ? params->mass : 10.0f, 1.0f) * radius * radius * 0.5f;

        // The wheel's rolling and side axes on the ground.
        const ape::Vec3 wheelForward = Rotate(forward, up, w.steeringAngle);
        if (!w.inContact) {
            // Free wheel: driven, braked and slowly losing spin.
            w.spinVelocity += wheelDrive / wheelInertia * dt;
            const float brakeChange = brakeTorque / wheelInertia * dt;
            w.spinVelocity = std::fabs(w.spinVelocity) <= brakeChange
                                 ? 0.0f
                                 : w.spinVelocity - std::copysign(brakeChange, w.spinVelocity);
            w.spinVelocity *= std::max(0.0f, 1.0f - 0.5f * dt);
            w.spinAngle = std::fmod(w.spinAngle + w.spinVelocity * dt, 6.2831855f);
            continue;
        }
        const ape::Vec3 n = w.contactNormal;
        const ape::Vec3 rollDir = Unit(Sub(wheelForward, Mul(n, Dot(wheelForward, n))), wheelForward);
        const ape::Vec3 sideDir = Unit(Cross(n, rollDir), V(1.0f, 0.0f, 0.0f));
        const ape::Vec3 at = w.contactPoint;
        const ape::Vec3 pv = pointVelocity(at);
        const float rollSpeed = Dot(pv, rollDir);
        const float sideSpeed = Dot(pv, sideDir);
        const float friction = params ? std::max(params->friction, 0.0f) : 1.0f;
        const float maxImpulse = friction * w.suspensionForce * dt *
                                 (params && params->maxFriction > 0.0f ? std::min(params->maxFriction, 4.0f) : 1.0f);
        const float shareMass = contacts > 0 ? mass / float(contacts) : mass;

        // Along the rolling direction: drive force less the braking that
        // stops the wheel (never more than stopping it this step).
        float rollImpulse = wheelDrive / radius * dt;
        const float stopImpulse = std::fabs(rollSpeed) * shareMass;
        const float brakeImpulse = std::min(brakeTorque / radius * dt, stopImpulse);
        rollImpulse -= std::copysign(brakeImpulse, rollSpeed);
        // Sideways: cancel the slip.
        float sideImpulse = -sideSpeed * shareMass;

        const float total = std::sqrt(rollImpulse * rollImpulse + sideImpulse * sideImpulse);
        float slip = 0.0f;
        if (total > maxImpulse && total > 0.0f) {
            const float scale = maxImpulse / total;
            slip = (total - maxImpulse) * (std::fabs(sideSpeed) + std::fabs(rollSpeed)) / std::max(shareMass, 1.0f);
            rollImpulse *= scale;
            sideImpulse *= scale;
        }
        w.skidEnergy = sideSpeed >= 0.0f ? slip : -slip;
        chassis->ApplyPointImpulse(Add(Mul(rollDir, rollImpulse), Mul(sideDir, sideImpulse)), at);

        // A gripping wheel rolls with the ground; a blocked one stops.
        const bool blocked = brakeTorque > 0.0f && v.brake && input.brake >= 0.0f &&
                             size_t(i) < v.brake->wheels.size() &&
                             (input.brake >= v.brake->wheels[size_t(i)].minPedalInputToBlock ||
                              (input.handbrake && v.brake->wheels[size_t(i)].isConnectedToHandbrake));
        w.spinVelocity = blocked ? 0.0f : rollSpeed / radius;
        w.spinAngle = std::fmod(w.spinAngle + w.spinVelocity * dt, 6.2831855f);
    }

    // Aerodynamics: drag against the motion, lift along the chassis up axis
    // and the extra gravity (applied as acceleration).
    if (v.aerodynamics) {
        const VehicleAerodynamics& aero = *v.aerodynamics;
        const float speedSq = Dot(linear, linear);
        const float pressure = 0.5f * aero.airDensity * aero.frontalArea * speedSq;
        ape::Vec3 impulse = Mul(Unit(linear, V(0.0f, 0.0f, 0.0f)), -pressure * aero.dragCoefficient * dt);
        impulse = Add(impulse, Mul(up, pressure * aero.liftCoefficient * dt));
        impulse = Add(impulse, Mul(aero.extraGravity, mass * dt));
        chassis->ApplyLinearImpulse(impulse);
    }

    // Spin damping, stronger while the chassis spins fast (a collision).
    if (v.velocityDamper) {
        const VehicleVelocityDamper& damper = *v.velocityDamper;
        ape::Vec3 spin = chassis->AngularVelocity();
        const float rate = Dot(spin, spin) > damper.collisionThreshold * damper.collisionThreshold
                               ? damper.collisionSpinDamping
                               : damper.normalSpinDamping;
        spin = Mul(spin, std::max(0.0f, 1.0f - rate * dt));
        chassis->SetAngularVelocity(spin);
    }
}

void AddVehicleToWorld(RaycastVehicle* vehicle)
{
    if (!vehicle || vehicle->stepAction)
        return;
    auto* action = new VehicleStepAction(vehicle);
    vehicle->stepAction = action;
    physics::EnsureWorld().AddAction(action);
}

void RemoveVehicleFromWorld(RaycastVehicle* vehicle)
{
    if (!vehicle || !vehicle->stepAction)
        return;
    if (physics::World* world = physics::CurrentWorld())
        world->RemoveAction(static_cast<VehicleStepAction*>(vehicle->stepAction));   // the world deletes it
    vehicle->stepAction = nullptr;
}

} // namespace objects
} // namespace sly

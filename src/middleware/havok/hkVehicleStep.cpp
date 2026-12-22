// The vehicle's simulation step (hkpVehicleInstance::stepVehicle and its pieces):
// wheel queries -> components -> friction solver -> new body velocities.
//
// Port notes: the console builds hkpVelocityAccumulators from the rigid bodies' motion
// state; here they are built from the sly::physics bodies. The chassis accumulator works
// in the chassis frame (with the vehicle's friction inertia), grounds in the world frame
// with the port's solid-sphere inertia. The "at last integration" velocities the solver
// uses for its position error are the velocities at the start of the step.
#include "middleware/havok/hkVehicle.h"

#include "ape/math/ApeMatrixOps.h"
#include "middleware/havok/hkMath.h"
#include "sly/physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace hk::vehicle {
namespace {
ape::Vec3 v3(float x, float y, float z) { return ape::Vec3{x, y, z, 0.0f}; }
ape::Vec3 add(const ape::Vec3& a, const ape::Vec3& b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
ape::Vec3 sub(const ape::Vec3& a, const ape::Vec3& b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
ape::Vec3 scale(const ape::Vec3& a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
float dot3(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 cross3(const ape::Vec3& a, const ape::Vec3& b)
{
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
ape::Vec3 normalized(const ape::Vec3& v)
{
    const float lenSq = dot3(v, v);
    return lenSq > 0.0f ? scale(v, 1.0f / std::sqrt(lenSq)) : v3(0.0f, 0.0f, 0.0f);
}

// Chassis-space direction to world space.
ape::Vec3 toWorld(const ape::Matrix34& frame, const ape::Vec3& v)
{
    ape::Vec3 out = v;
    ape::Matrix34RotateVectorInPlace(out, frame);
    return out;
}
// World direction to the frame's local space.
ape::Vec3 toLocal(const ape::Matrix34& frame, const ape::Vec3& v)
{
    return v3(dot3(v, frame.xAxis), dot3(v, frame.yAxis), dot3(v, frame.zAxis));
}

ape::Vec3 chassisAxis(const VehicleData& data, int axis)
{
    return v3(data.chassisOrientation[axis][0], data.chassisOrientation[axis][1], data.chassisOrientation[axis][2]);
}

// v rotated by the unit quaternion q.
ape::Vec3 rotateByQuaternion(const ape::Vec4& q, const ape::Vec3& v)
{
    const ape::Vec3 u = v3(q.x, q.y, q.z);
    const ape::Vec3 t = add(cross3(u, v), scale(v, q.w));
    return add(v, scale(cross3(u, t), 2.0f));
}

float invMassOf(const sly::physics::Body& body)
{
    return body.IsDynamic() && body.Mass() > 0.0f ? 1.0f / body.Mass() : 0.0f;
}

// The port's rotational response of a non-vehicle body: a solid sphere around its shape.
float invInertiaOf(const sly::physics::Body& body)
{
    if (!body.IsDynamic())
        return 0.0f;
    const float radius = std::max(body.GetShape().BoundingRadius(), 0.1f);
    return 1.0f / (0.4f * body.Mass() * radius * radius);
}

void setIdentity(ape::Matrix34& m)
{
    m.xAxis = v3(1.0f, 0.0f, 0.0f);
    m.yAxis = v3(0.0f, 1.0f, 0.0f);
    m.zAxis = v3(0.0f, 0.0f, 1.0f);
    m.translation = v3(0.0f, 0.0f, 0.0f);
}

// A ground body as the friction solver sees it (world frame).
void buildGroundAccumulator(const sly::physics::Body& body, VelocityAccumulator& accum)
{
    accum.type = 1;
    accum.context = 0;
    accum.deactivationClass = 0;
    accum.linearVelocity = body.LinearVelocity();
    accum.angularVelocity = body.AngularVelocity();
    const float invI = invInertiaOf(body);
    accum.invMasses = ape::Vec4{invI, invI, invI, invMassOf(body)};
    setIdentity(accum.coreFromWorld);
    accum.centerOfMassInWorld = body.CenterOfMass();
}

void applyAccumulatorImpulse(VelocityAccumulator& accum, const ape::Vec3& impulse, const ape::Vec3& point)
{
    accum.linearVelocity = add(accum.linearVelocity, scale(impulse, accum.invMasses.w));
    const ape::Vec3 angular = cross3(sub(point, accum.centerOfMassInWorld), impulse);
    accum.angularVelocity.x += angular.x * accum.invMasses.x;
    accum.angularVelocity.y += angular.y * accum.invMasses.y;
    accum.angularVelocity.z += angular.z * accum.invMasses.z;
}

ape::Vec3 clampEach(const ape::Vec3& v, float limit)
{
    return v3(std::min(std::max(v.x, -limit), limit), std::min(std::max(v.y, -limit), limit),
              std::min(std::max(v.z, -limit), limit));
}
} // namespace

VehicleState VehicleInstance::buildVehicleState() const
{
    VehicleState state;
    state.wheels.resize(m_numWheels);
    for (int i = 0; i < m_numWheels; ++i) {
        VehicleState::Wheel& wheel = state.wheels[i];
        wheel.spinVelocity = m_wheelsInfo[i].spinVelocity;
        if (m_data && i < int(m_data->wheelParams.size())) {
            wheel.radius = m_data->wheelParams[i].radius;
            wheel.mass = m_data->wheelParams[i].mass;
        } else if (i < int(m_wheelRadii.size())) {
            wheel.radius = m_wheelRadii[i];
        }
    }
    state.tryingToReverse = m_tryingToReverse;
    state.engineTorque = m_torque;
    const ape::Vec3& v = m_chassis->LinearVelocity();
    state.chassisLinearVelocity = Vec3{v.x, v.y, v.z};
    if (m_data) {
        const ape::Vec3 forward = toWorld(m_chassis->Transform(), chassisAxis(*m_data, 1));
        state.chassisForward = Vec3{forward.x, forward.y, forward.z};
    }
    return state;
}

// @func 0x009F5C30 hkpVehicleAerodynamics::calcAerodynamics
void DefaultAerodynamics::calcAerodynamics(float, const VehicleInstance& vehicle, AerodynamicsDragOutput& out) const
{
    const ape::Matrix34& frame = vehicle.m_chassis->Transform();
    const ape::Vec3 forward = toWorld(frame, chassisAxis(*vehicle.m_data, 1));
    const ape::Vec3 up = toWorld(frame, chassisAxis(*vehicle.m_data, 0));
    const float speed = dot3(vehicle.m_chassis->LinearVelocity(), forward);
    const float drag = -0.5f * m_airDensity * m_dragCoefficient * m_frontalArea * std::fabs(speed) * speed;
    const float lift = 0.5f * m_airDensity * m_liftCoefficient * m_frontalArea * speed * speed;
    const float mass = vehicle.m_chassis->Mass();
    out.aerodynamicsForce = add(add(scale(forward, drag), scale(up, lift)),
                                v3(m_extraGravity.x * mass, m_extraGravity.y * mass, m_extraGravity.z * mass));
    out.aerodynamicsTorque = v3(0.0f, 0.0f, 0.0f);
}

// @func 0x009EE838 hkpVehicleInstance::updateComponents
void VehicleInstance::updateComponents(const StepInfo& stepInfo, const CollisionDetectionWheelOutput* cdInfo,
                                       AerodynamicsDragOutput& aerodynamicsDragInfo,
                                       std::vector<float>& suspensionForceAtWheel,
                                       std::vector<float>& totalLinearForceAtWheel)
{
    const float dt = stepInfo.deltaTime;
    const ape::Matrix34& frame = m_chassis->Transform();
    const ape::Vec3 spinAxisCs = chassisAxis(*m_data, 2);

    // The wheels take this step's contacts; steered wheels turn their spin axis
    // about the suspension by the last steering angle.
    for (int i = 0; i < m_numWheels; ++i) {
        WheelInfo& wheel = m_wheelsInfo[i];
        const CollisionDetectionWheelOutput& cd = cdInfo[i];
        wheel.contactPosition = cd.contactPosition;
        wheel.contactNormal = cd.contactNormal;
        wheel.contactFriction = cd.contactFriction;
        wheel.contactBody = cd.contactBody;
        std::copy(std::begin(cd.contactShapeKeys), std::end(cd.contactShapeKeys), std::begin(wheel.contactShapeKeys));
        wheel.currentSuspensionLength = cd.currentSuspensionLength;

        const float halfAngle = (i < int(m_wheelsSteeringAngle.size()) ? m_wheelsSteeringAngle[i] : 0.0f) * 0.5f;
        const ape::Vec3& axis = m_suspensionDirectionsCs[i];
        ape::Vec4 q{axis.x * halfAngle, axis.y * halfAngle, axis.z * halfAngle, 1.0f};
        const float qLen = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        q = ape::Vec4{q.x / qLen, q.y / qLen, q.z / qLen, q.w / qLen};
        wheel.steeringOrientationCs = q;
        wheel.spinAxisCs = spinAxisCs;
        wheel.spinAxisWs = toWorld(frame, rotateByQuaternion(q, spinAxisCs));
    }

    VehicleState state = buildVehicleState();

    FilteredDriverInput input;
    input.tryingToReverse = m_tryingToReverse;
    if (m_driverInput && m_deviceStatus)
        m_driverInput->calcDriverInput(dt, state, *m_deviceStatus, input);
    m_tryingToReverse = input.tryingToReverse;
    state.tryingToReverse = m_tryingToReverse;

    SteeringOutput steering;
    steering.mainSteeringAngle = m_mainSteeringAngle;
    steering.mainSteeringAngleAssumingNoReduction = m_mainSteeringAngleAssumingNoReduction;
    steering.wheelsSteeringAngle = m_wheelsSteeringAngle;
    if (m_steering)
        m_steering->calcSteering(dt, state, input, steering);
    m_mainSteeringAngle = steering.mainSteeringAngle;
    m_mainSteeringAngleAssumingNoReduction = steering.mainSteeringAngleAssumingNoReduction;
    m_wheelsSteeringAngle = steering.wheelsSteeringAngle;

    TransmissionOutput transmission;
    transmission.isReversing = m_isReversing;
    transmission.currentGear = m_currentGear;
    transmission.delayed = m_delayed;
    transmission.clutchDelayCountdown = m_clutchDelayCountdown;
    transmission.wheelsTransmittedTorque.assign(m_numWheels, 0.0f);
    if (m_transmission)
        m_transmission->calcTransmission(dt, state, transmission);
    m_isReversing = transmission.isReversing;
    m_currentGear = transmission.currentGear;
    m_delayed = transmission.delayed;
    m_clutchDelayCountdown = transmission.clutchDelayCountdown;

    EngineOutput engine;
    engine.torque = m_torque;
    engine.rpm = m_rpm;
    if (m_engine)
        m_engine->calcEngineInfo(dt, state, input, transmission, engine);
    m_torque = engine.torque;
    m_rpm = engine.rpm;

    DefaultBrake::BrakingOutput braking;
    braking.wheelsCurrentlyBlockedTime = m_wheelsTimeSinceMaxPedalInput;
    if (m_brake)
        m_brake->calcBreakingInfo(dt, state, input, braking);
    braking.wheelBrakingTorque.resize(m_numWheels, 0.0f);
    braking.isFixed.resize(m_numWheels, false);
    m_isFixed = braking.isFixed;
    m_wheelsTimeSinceMaxPedalInput = braking.wheelsCurrentlyBlockedTime;

    suspensionForceAtWheel.assign(m_numWheels, 0.0f);
    if (m_suspension)
        m_suspension->calcSuspension(dt, *this, cdInfo, suspensionForceAtWheel.data());

    if (m_aerodynamics)
        m_aerodynamics->calcAerodynamics(dt, *this, aerodynamicsDragInfo);

    // Driving and braking torque become a force where the tyre meets the ground.
    transmission.wheelsTransmittedTorque.resize(m_numWheels, 0.0f);
    totalLinearForceAtWheel.assign(m_numWheels, 0.0f);
    for (int i = 0; i < m_numWheels; ++i) {
        const float radius = m_data->wheelParams[i].radius;
        totalLinearForceAtWheel[i] =
            (braking.wheelBrakingTorque[i] + transmission.wheelsTransmittedTorque[i]) / radius;
    }
}

// @func 0x009EF318 hkpVehicleInstance::simulateVehicle
void VehicleInstance::simulateVehicle(const StepInfo& stepInfo, const AerodynamicsDragOutput& aerodynamicsDragInfo,
                                      const std::vector<float>& suspensionForceAtWheel,
                                      const std::vector<float>& totalLinearForceAtWheel, VehicleJobResults& results)
{
    const float dt = stepInfo.deltaTime;
    const VehicleData& data = *m_data;
    sly::physics::Body& chassis = *m_chassis;
    const ape::Matrix34& frame = chassis.Transform();

    // --- axle parameters: every wheel adds its share to its axle -------------------
    FrictionSolverParams params;
    sly::physics::Body* axleGround[2] = {};
    const float chassisSpeed = std::sqrt(dot3(chassis.LinearVelocity(), chassis.LinearVelocity()));
    for (int i = 0; i < m_numWheels; ++i) {
        const WheelInfo& wheel = m_wheelsInfo[i];
        const VehicleData::WheelComponentParams& wp = data.wheelParams[i];
        const int axle = wp.axle;
        FrictionSolverAxleParams& ap = params.axleParams[axle];

        // The heaviest body under the axle's wheels is its ground.
        if (sly::physics::Body* ground = wheel.contactBody) {
            sly::physics::Body*& current = axleGround[axle];
            if (!current || invMassOf(*current) > invMassOf(*ground))
                current = ground;
        }

        const float share = 1.0f / float(data.numWheelsPerAxle[axle]);
        ape::Vec3 forward = cross3(wheel.contactNormal, wheel.spinAxisWs);
        if (dot3(forward, forward) < 1.1920929e-7f)
            forward = cross3(wheel.spinAxisWs, wheel.suspensionDirectionWs);
        forward = normalized(forward);
        ap.contactPointWs = add(ap.contactPointWs, scale(wheel.contactPosition, share));
        ap.constraintNormalWs = add(ap.constraintNormalWs, cross3(forward, wheel.contactNormal));
        ap.forwardDirWs = add(ap.forwardDirWs, forward);

        const float friction = share * wheel.contactFriction;
        ap.frictionCoefficient += friction * wp.friction;
        ap.viscosityFrictionCoefficient += friction * wp.viscosityFriction;
        ap.maxFrictionCoefficient += friction * wp.maxFriction;
        ap.wheelDownForce += suspensionForceAtWheel[i];
        ap.forwardForce += totalLinearForceAtWheel[i];
        if (!ap.wheelFixed)
            ap.wheelFixed = i < int(m_isFixed.size()) && m_isFixed[i];
        ap.slipVelocityFactor += chassisSpeed * (share * wp.slipAngle);
    }
    params.maxVelocityForPositionalFriction = data.maxVelocityForPositionalFriction;

    // --- ground accumulators ----------------------------------------------------------
    VelocityAccumulator groundAccum[2];
    const float chassisInvMass = invMassOf(chassis);
    for (int a = 0; a < 2; ++a) {
        FrictionSolverAxleParams& ap = params.axleParams[a];
        ap.constraintNormalWs = normalized(ap.constraintNormalWs);
        ap.forwardDirWs = normalized(ap.forwardDirWs);
        sly::physics::Body* ground = axleGround[a];
        if (a == 1 && ground && ground == axleGround[0]) {
            ap.groundObject = params.axleParams[0].groundObject;
        } else if (!ground || !ground->IsDynamic()) {
            handleFixedGroundAccum(ground, groundAccum[a]);
            ap.groundObject = &groundAccum[a];
        } else {
            buildGroundAccumulator(*ground, groundAccum[a]);
            // A light ground must not look lighter than the chassis by more than the
            // solver's mass ratio.
            const float groundInvMass = groundAccum[a].invMasses.w;
            if (chassisInvMass * data.maxFrictionSolverMassRatio < groundInvMass) {
                const float s = data.maxFrictionSolverMassRatio * chassisInvMass / groundInvMass;
                ape::Vec4& m = groundAccum[a].invMasses;
                m = ape::Vec4{m.x * s, m.y * s, m.z * s, m.w * s};
            }
            ap.groundObject = &groundAccum[a];
        }
        ap.groundObjectAtLastIntegration = ap.groundObject;
    }

    // --- chassis velocities (world) with the suspension's push -------------------------
    ape::Vec3 linear = chassis.LinearVelocity();
    ape::Vec3 angular = chassis.AngularVelocity();
    const ape::Vec3 com = chassis.CenterOfMass();
    const ape::Vec4 invInertiaLocal{data.chassisFrictionInertiaInvDiag[0], data.chassisFrictionInertiaInvDiag[1],
                                    data.chassisFrictionInertiaInvDiag[2], chassisInvMass};
    auto applyChassisAngularImpulse = [&](const ape::Vec3& angularImpulse) {
        ape::Vec3 local = toLocal(frame, angularImpulse);
        local = v3(local.x * invInertiaLocal.x, local.y * invInertiaLocal.y, local.z * invInertiaLocal.z);
        angular = add(angular, toWorld(frame, local));
    };

    results.groundBodyImpulses.assign(m_numWheels, v3(0.0f, 0.0f, 0.0f));
    for (int i = 0; i < m_numWheels; ++i) {
        const float force = suspensionForceAtWheel[i];
        if (force <= 0.0f)
            continue;
        const WheelInfo& wheel = m_wheelsInfo[i];
        const VehicleData::WheelComponentParams& wp = data.wheelParams[i];
        const ape::Vec3 impulse = scale(wheel.contactNormal, dt * force);
        linear = add(linear, scale(impulse, chassisInvMass));
        applyChassisAngularImpulse(cross3(sub(wheel.hardPointWs, com), impulse));

        // The ground takes the reaction, scaled by the force feedback and limited to
        // the acceleration the ground may get from it.
        sly::physics::Body* ground = wheel.contactBody;
        if (!ground || !ground->IsDynamic())
            continue;
        ape::Vec3 reaction = scale(impulse, -wp.forceFeedbackMultiplier);
        const float maxImpulse = ground->Mass() * wp.maxContactBodyAcceleration * dt;
        const float reactionSq = dot3(reaction, reaction);
        if (maxImpulse * maxImpulse < reactionSq)
            reaction = scale(reaction, maxImpulse / std::sqrt(reactionSq));
        if (axleGround[wp.axle] == ground) {
            const FrictionSolverAxleParams& ap = params.axleParams[wp.axle];
            applyAccumulatorImpulse(*ap.groundObject, reaction, wheel.hardPointWs);
        } else {
            results.groundBodyImpulses[i] = reaction;
        }
    }

    // Aerodynamics.
    linear = add(linear, scale(aerodynamicsDragInfo.aerodynamicsForce, dt * chassisInvMass));
    applyChassisAngularImpulse(scale(aerodynamicsDragInfo.aerodynamicsTorque, dt));

    // Spin damping, stronger while the chassis spins like after a collision.
    if (m_velocityDamper) {
        const float threshold = m_velocityDamper->m_collisionThreshold;
        const float damping = dot3(angular, angular) > threshold * threshold ? m_velocityDamper->m_collisionSpinDamping
                                                                            : m_velocityDamper->m_normalSpinDamping;
        angular = scale(angular, std::max(1.0f - dt * damping, 0.0f));
    }

    // The grounds' and the chassis's own damping.
    for (int a = 0; a < 2; ++a) {
        sly::physics::Body* ground = axleGround[a];
        if (!ground || !ground->IsDynamic() || (a == 1 && ground == axleGround[0]))
            continue;
        VelocityAccumulator& accum = *params.axleParams[a].groundObject;
        accum.linearVelocity = scale(accum.linearVelocity, std::max(1.0f - dt * ground->LinearDamping(), 0.0f));
        accum.angularVelocity = scale(accum.angularVelocity, std::max(1.0f - dt * ground->AngularDamping(), 0.0f));
    }
    linear = scale(linear, std::max(1.0f - dt * chassis.LinearDamping(), 0.0f));
    angular = scale(angular, std::max(1.0f - dt * chassis.AngularDamping(), 0.0f));

    // Steering adds a yaw torque about the chassis up axis.
    if (data.extraTorqueFactor != 0.0f) {
        const float torque = data.extraTorqueFactor * m_mainSteeringAngleAssumingNoReduction * dt;
        const ape::Vec3 up = chassisAxis(data, 0);
        angular = add(angular, toWorld(frame, v3(up.x * torque * invInertiaLocal.x, up.y * torque * invInertiaLocal.y,
                                                 up.z * torque * invInertiaLocal.z)));
    }

    // --- the friction solver ------------------------------------------------------------
    VelocityAccumulator& chassisAccum = params.chassis;
    chassisAccum.type = 1;
    chassisAccum.linearVelocity = linear;
    chassisAccum.angularVelocity = toLocal(frame, angular);
    chassisAccum.invMasses = invInertiaLocal;
    chassisAccum.coreFromWorld.xAxis = v3(frame.xAxis.x, frame.yAxis.x, frame.zAxis.x);
    chassisAccum.coreFromWorld.yAxis = v3(frame.xAxis.y, frame.yAxis.y, frame.zAxis.y);
    chassisAccum.coreFromWorld.zAxis = v3(frame.xAxis.z, frame.yAxis.z, frame.zAxis.z);
    chassisAccum.centerOfMassInWorld = com;
    params.chassisAtLastIntegration = chassisAccum;
    params.chassisAtLastIntegration.linearVelocity = chassis.LinearVelocity();
    params.chassisAtLastIntegration.angularVelocity = toLocal(frame, chassis.AngularVelocity());

    stepFriction(stepInfo, data.frictionDescription, params, m_frictionStatus);

    results.chassisLinearVel = chassisAccum.linearVelocity;
    results.chassisAngularVel = toWorld(frame, chassisAccum.angularVelocity);

    // Ground velocity changes, limited per component.
    for (int a = 0; a < 2; ++a) {
        results.groundBodyPtr[a] = nullptr;
        sly::physics::Body* ground = axleGround[a];
        if (!ground || !ground->IsDynamic() || (a == 1 && ground == axleGround[0]))
            continue;
        const VelocityAccumulator& accum = *params.axleParams[a].groundObject;
        const float limit = dt * 10.0f;
        results.groundBodyLinearVel[a] =
            add(ground->LinearVelocity(), clampEach(sub(accum.linearVelocity, ground->LinearVelocity()), limit));
        results.groundBodyAngularVel[a] =
            add(ground->AngularVelocity(), clampEach(sub(accum.angularVelocity, ground->AngularVelocity()), limit));
        results.groundBodyPtr[a] = ground;
    }

    // --- wheels: tyre state from the solver, spin from the motion over the ground --------
    const ape::Vec3 forwardWs = toWorld(frame, chassisAxis(data, 1));
    const float chassisForwardSpeed = dot3(results.chassisLinearVel, forwardWs);
    for (int i = 0; i < m_numWheels; ++i) {
        WheelInfo& wheel = m_wheelsInfo[i];
        const VehicleData::WheelComponentParams& wp = data.wheelParams[i];
        const FrictionStatus::AxisStatus& st = m_frictionStatus.axis[wp.axle];
        // Skid marks only on static ground.
        wheel.skidEnergyDensity =
            wheel.contactBody && wheel.contactBody->IsStatic() ? st.skidEnergyDensity : 0.0f;
        wheel.sideForce = st.sideForce;
        wheel.sideSlipVelocity = st.sideSlipVelocity;
        wheel.forwardSlipVelocity = st.forwardSlipVelocity;

        if (i < int(m_isFixed.size()) && m_isFixed[i]) {
            wheel.noSlipIdealSpinVelocity = 0.0f;
            wheel.spinVelocity = 0.0f;
            continue;
        }
        float speed = chassisForwardSpeed;
        if (axleGround[wp.axle])
            speed -= dot3(params.axleParams[wp.axle].groundObject->linearVelocity, forwardWs);
        wheel.noSlipIdealSpinVelocity = speed / wp.radius;
        wheel.spinVelocity = (speed + wheel.forwardSlipVelocity) / wp.radius;
        wheel.spinAngle += dt * wheel.spinVelocity;
    }
}

// @func 0x009ECD78 hkpVehicleInstance::applyForcesFromStep
void VehicleInstance::applyForcesFromStep(const VehicleJobResults& results)
{
    for (int i = 0; i < m_numWheels && i < int(results.groundBodyImpulses.size()); ++i) {
        const ape::Vec3& impulse = results.groundBodyImpulses[i];
        if (impulse.x == 0.0f && impulse.y == 0.0f && impulse.z == 0.0f)
            continue;
        const WheelInfo& wheel = m_wheelsInfo[i];
        if (wheel.contactBody) {
            wheel.contactBody->Activate();
            wheel.contactBody->ApplyPointImpulse(impulse, wheel.hardPointWs);
        }
    }
    m_chassis->SetAngularVelocity(results.chassisAngularVel);
    m_chassis->SetLinearVelocity(results.chassisLinearVel);
    for (int a = 0; a < 2; ++a) {
        if (sly::physics::Body* ground = results.groundBodyPtr[a]) {
            ground->SetAngularVelocity(results.groundBodyAngularVel[a]);
            ground->SetLinearVelocity(results.groundBodyLinearVel[a]);
        }
    }
}

// NOTE: the console compiled updateComponents and simulateVehicle into this copy (and into
// applyAction below).
// @func 0x009F0C40 hkpVehicleInstance::stepVehicleUsingWheelCollideOutput
void VehicleInstance::stepVehicleUsingWheelCollideOutput(const StepInfo& stepInfo,
                                                         const CollisionDetectionWheelOutput* cdInfo,
                                                         VehicleJobResults& results)
{
    std::vector<float> suspensionForceAtWheel(m_numWheels, 0.0f);
    std::vector<float> totalLinearForceAtWheel(m_numWheels, 0.0f);
    AerodynamicsDragOutput aerodynamics;
    updateComponents(stepInfo, cdInfo, aerodynamics, suspensionForceAtWheel, totalLinearForceAtWheel);
    simulateVehicle(stepInfo, aerodynamics, suspensionForceAtWheel, totalLinearForceAtWheel, results);
}

void VehicleInstance::stepVehicle(const StepInfo& stepInfo)
{
    std::vector<CollisionDetectionWheelOutput> cdInfo(m_numWheels);
    VehicleJobResults results;
    updateBeforeCollisionDetection();
    m_wheelCollide->collideWheels(stepInfo.deltaTime, *this, cdInfo.data());
    stepVehicleUsingWheelCollideOutput(stepInfo, cdInfo.data(), results);
    applyForcesFromStep(results);
}

// @func 0x009F3098 hkpVehicleInstance::applyAction
void VehicleInstance::applyAction(const StepInfo& stepInfo) { stepVehicle(stepInfo); }

// @func 0x009EE52C hkpVehicleInstance::calcCurrentPositionAndRotation
void VehicleInstance::calcCurrentPositionAndRotation(const ape::Matrix34& chassisTransform, int wheel,
                                                     ape::Vec3& positionOut, ape::Vec4& rotationOut) const
{
    const WheelInfo& info = m_wheelsInfo[wheel];
    const auto column = [](const ape::Vec3& v) { return Vector4{v.x, v.y, v.z, 0.0f}; };
    const auto times = [](const Quaternion& a, const Quaternion& b) {
        Quaternion product;
        product.vec = a.vec.cross(b.vec) + b.vec * a.vec.w + a.vec * b.vec.w;
        product.vec.w = a.vec.w * b.vec.w - a.vec.dot3(b.vec);
        return product;
    };

    Rotation chassis;
    chassis.col[0] = column(chassisTransform.xAxis);
    chassis.col[1] = column(chassisTransform.yAxis);
    chassis.col[2] = column(chassisTransform.zAxis);
    Quaternion steering;
    steering.vec = {info.steeringOrientationCs.x, info.steeringOrientationCs.y, info.steeringOrientationCs.z,
                    info.steeringOrientationCs.w};
    // From the wheel model's axes to the chassis's.
    Rotation modelAxes;
    modelAxes.col[0] = column(chassisAxis(*m_data, 1));
    modelAxes.col[1] = column(chassisAxis(*m_data, 0));
    modelAxes.col[2] = column(chassisAxis(*m_data, 2));
    const Quaternion modelToChassis = quaternionFromRotation(modelAxes);
    Quaternion roll;
    roll.setAxisAngle(rotatedInverseDir(modelToChassis, column(info.spinAxisCs)), -info.spinAngle);

    const Quaternion total = times(times(times(quaternionFromRotation(chassis), steering), modelToChassis), roll);
    rotationOut = {total.vec.x, total.vec.y, total.vec.z, total.vec.w};

    const float length = std::max(info.currentSuspensionLength, 0.0f);
    positionOut = add(add(toWorld(chassisTransform, m_hardpointsCs[wheel]), chassisTransform.translation),
                      scale(info.suspensionDirectionWs, length));
}

// @func 0x009FAC40 hkpVehicleManager::stepVehicleArray
void VehicleManager::stepVehicleArray(const std::vector<VehicleInstance*>& vehicles, const StepInfo& stepInfo)
{
    for (VehicleInstance* vehicle : vehicles)
        vehicle->stepVehicle(stepInfo);
}

// @func 0x009FA7B8 hkpVehicleManager::getActiveVehicles
void VehicleManager::getActiveVehicles(std::vector<VehicleInstance*>& activeOut) const
{
    for (VehicleInstance* vehicle : m_registeredVehicles)
        if (vehicle->m_chassis && vehicle->m_chassis->IsActive())
            activeOut.push_back(vehicle);
}

// @func 0x009FA2D8 hkpVehicleManager::updateBeforeCollisionDetection
void VehicleManager::updateBeforeCollisionDetection(const std::vector<VehicleInstance*>& vehicles)
{
    for (VehicleInstance* vehicle : vehicles)
        vehicle->updateBeforeCollisionDetection();
}

// @func 0x009FEF30 hkpVehicleDefaultVelocityDamper::applyVelocityDamping
void DefaultVelocityDamper::applyVelocityDamping(float deltaTime, VehicleInstance& vehicle) const
{
    sly::physics::Body& chassis = *vehicle.m_chassis;
    const ape::Vec3 spin = chassis.AngularVelocity();
    const float spinSq = spin.x * spin.x + spin.y * spin.y + spin.z * spin.z;
    const float damping =
        spinSq > m_collisionThreshold * m_collisionThreshold ? m_collisionSpinDamping : m_normalSpinDamping;
    const float factor = std::max(1.0f - deltaTime * damping, 0.0f);
    chassis.SetAngularVelocity(scale(spin, factor));
}

// @func 0x009FB440 hkpVehicleManager::stepVehicles
void VehicleManager::stepVehicles(const StepInfo& stepInfo)
{
    std::vector<VehicleInstance*> active;
    getActiveVehicles(active);
    stepVehicleArray(active, stepInfo);
}

} // namespace hk::vehicle

// openTIT - The wheeled vehicles' simulation: Havok's vehicle kit
// (middleware/havok/hkVehicle.h) driven by the game's component set-up.
//
// The game builds every vehicle in code (WheeledVehicle::
// CreateVehicleComponents, 0x002331C0) and none comes out of a packfile. It
// keeps writing into the components while the vehicle drives (turbo, gears,
// extra torque), so the kit is handed over again before every step. Two of the
// components are the game's own subclasses: the steering, which remembers its
// last output, and the driver input, which adds the idle brake.
#include "sly/objects/VehicleKit.h"

#include "ape/math/ApeMatrixOps.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkStepInfo.h"
#include "middleware/havok/hkVehicle.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/physics/PhysicsWorld.h"

#include <algorithm>
#include <cstddef>

namespace sly {
namespace objects {

physics::Body* AsBody(const PhysicsBody* body);   // VehiclePhysics.cpp

namespace {

namespace kit = hk::vehicle;

// The game's subclass of hkpVehicleDefaultAnalogDriverInput (vtable 0x00B1B960).
class GameDriverInput final : public kit::DefaultAnalogDriverInput {
public:
    explicit GameDriverInput(RaycastVehicle& vehicle) : m_vehicle(vehicle) {}

    void calcDriverInput(float deltaTime, const kit::VehicleState& state, const kit::DriverInputAnalogStatus& status,
                         kit::FilteredDriverInput& out) const override
    {
        kit::DefaultAnalogDriverInput::calcDriverInput(deltaTime, state, status, out);
        VehicleFilteredInput filtered;
        filtered.accelerator = out.acceleratorPedalInput;
        filtered.brake = out.brakePedalInput;
        filtered.steering = out.steeringWheelInput;
        filtered.handbrake = out.handbrakeOn;
        filtered.reverse = out.tryingToReverse;
        m_vehicle.driverInput->CalcDriverInput(deltaTime, m_vehicle, *m_vehicle.driverStatus, filtered);
        out.acceleratorPedalInput = filtered.accelerator;
        out.brakePedalInput = filtered.brake;
        out.steeringWheelInput = filtered.steering;
        out.handbrakeOn = filtered.handbrake;
        out.tryingToReverse = filtered.reverse;
    }

private:
    RaycastVehicle& m_vehicle;
};

// The game's subclass of hkpVehicleDefaultSteering (vtable 0x00B1B940).
class GameSteering final : public kit::DefaultSteering {
public:
    explicit GameSteering(VehicleSteering& steering) : m_steering(steering) {}

    void calcSteering(float deltaTime, const kit::VehicleState& state, const kit::FilteredDriverInput& input,
                      kit::SteeringOutput& out) const override
    {
        kit::DefaultSteering::calcSteering(deltaTime, state, input, out);
        m_steering.CalcSteering({out.mainSteeringAngle, out.mainSteeringAngleAssumingNoReduction, out.wheelsSteeringAngle});
    }

private:
    VehicleSteering& m_steering;
};

} // namespace

// Everything of the kit that one vehicle needs; the instance only points at the
// components.
class VehicleSimulation {
public:
    VehicleSimulation(RaycastVehicle& vehicle, physics::Body* chassis)
        : m_vehicle(vehicle), m_driverInput(vehicle), m_steering(*vehicle.steering), m_instance(chassis)
    {
        SetUpData(*chassis);
        CopyComponents();
        m_wheelCollide.m_wheelCollisionFilterInfo = vehicle.wheelCollide->filterInfo;
        m_instance.m_wheelCollide = &m_wheelCollide;
        m_instance.m_driverInput = &m_driverInput;
        m_instance.m_deviceStatus = &m_status;
        m_instance.m_steering = &m_steering;
        m_instance.m_engine = &m_engine;
        m_instance.m_transmission = &m_transmission;
        m_instance.m_brake = &m_brake;
        m_instance.m_suspension = &m_suspension;
        m_instance.m_aerodynamics = &m_aerodynamics;
        m_instance.m_velocityDamper = &m_velocityDamper;
        m_instance.init();
    }
    ~VehicleSimulation() { LeaveWorld(); }
    VehicleSimulation(const VehicleSimulation&) = delete;
    VehicleSimulation& operator=(const VehicleSimulation&) = delete;

    // The chassis goes in and out on its own; the wheels' phantom comes with it.
    void EnterWorld(physics::World& world)
    {
        if (!m_wheelCollide.m_phantom->GetWorld())
            m_wheelCollide.addToWorld(&world);
    }
    void LeaveWorld()
    {
        if (m_wheelCollide.m_phantom && m_wheelCollide.m_phantom->GetWorld())
            m_wheelCollide.removeFromWorld();
    }

    void Step(float dt)
    {
        CopyComponents();
        hk::StepInfo step;
        step.deltaTime = dt;
        step.endTime = dt;
        step.invDeltaTime = 1.0f / dt;
        m_instance.applyAction(step);
        ReportState();
    }

    ape::Matrix34 WheelFrame(int wheel, const ape::Matrix34& chassis) const
    {
        ape::Vec3 position;
        ape::Vec4 rotation;
        m_instance.calcCurrentPositionAndRotation(chassis, wheel, position, rotation);
        ape::Matrix34 frame;
        ape::Matrix34FromQuat(frame, {rotation.x, rotation.y, rotation.z, rotation.w}, position);
        return frame;
    }

private:
    // hkpVehicleData and what the instance reads from it and the suspension; fixed
    // from here on, as on the console.
    void SetUpData(const physics::Body& chassis)
    {
        const VehicleKitData& in = *m_vehicle.data;
        const std::vector<VehicleSuspension::Wheel>& suspension = m_vehicle.suspension->wheels;
        const ape::Vec3* const axes[3] = {&in.up, &in.forward, &in.right};
        for (int i = 0; i < 3; ++i) {
            m_data.chassisOrientation[i][0] = axes[i]->x;
            m_data.chassisOrientation[i][1] = axes[i]->y;
            m_data.chassisOrientation[i][2] = axes[i]->z;
        }
        m_data.gravity[0] = in.gravity.x;
        m_data.gravity[1] = in.gravity.y;
        m_data.gravity[2] = in.gravity.z;
        m_data.torqueRollFactor = in.torqueRollFactor;
        m_data.torquePitchFactor = in.torquePitchFactor;
        m_data.torqueYawFactor = in.torqueYawFactor;
        m_data.extraTorqueFactor = in.extraTorqueFactor;
        m_data.maxVelocityForPositionalFriction = in.maxVelocityForPositionalFriction;
        m_data.chassisUnitInertiaYaw = in.chassisUnitInertiaYaw;
        m_data.chassisUnitInertiaRoll = in.chassisUnitInertiaRoll;
        m_data.chassisUnitInertiaPitch = in.chassisUnitInertiaPitch;
        m_data.frictionEqualizer = in.frictionEqualizer;
        m_data.normalClippingAngleCos = in.normalClippingAngleCos;
        m_data.maxFrictionSolverMassRatio = in.maxFrictionSolverMassRatio;

        const std::size_t numWheels = std::min({std::size_t(std::max<int>(in.numWheels, 0)), in.wheels.size(),
                                                suspension.size()});
        m_data.numWheels = std::int8_t(numWheels);
        std::vector<kit::VehicleData::SuspensionWheelParameters> suspensionWheels(numWheels);
        m_data.wheelParams.resize(numWheels);
        for (std::size_t i = 0; i < numWheels; ++i) {
            const VehicleKitData::Wheel& wheel = in.wheels[i];
            kit::VehicleData::WheelComponentParams& out = m_data.wheelParams[i];
            out.radius = wheel.radius;
            out.mass = wheel.mass;
            out.width = wheel.width;
            out.friction = wheel.friction;
            out.viscosityFriction = wheel.viscosityFriction;
            out.maxFriction = wheel.maxFriction;
            out.slipAngle = wheel.slipAngle;
            out.forceFeedbackMultiplier = wheel.forceFeedbackMultiplier;
            out.maxContactBodyAcceleration = wheel.maxContactBodyAcceleration;
            // The friction solver knows a front and a rear axle.
            out.axle = std::int8_t(std::clamp<int>(wheel.axle, 0, 1));
            suspensionWheels[i] = {suspension[i].hardpointChassisSpace, suspension[i].directionChassisSpace,
                                   suspension[i].length};
            m_instance.m_suspensionLengths.push_back(suspension[i].length);
            m_instance.m_wheelRadii.push_back(wheel.radius);
            m_instance.m_hardpointsCs.push_back(suspension[i].hardpointChassisSpace);
            m_instance.m_suspensionDirectionsCs.push_back(suspension[i].directionChassisSpace);
        }
        m_data.init(suspensionWheels, chassis);
        m_instance.m_normalClippingAngleCos = in.normalClippingAngleCos;
        m_instance.m_data = &m_data;
    }

    // What the game may have changed since the last step.
    void CopyComponents()
    {
        const VehicleDriverStatus& status = *m_vehicle.driverStatus;
        m_status.positionX = status.positionX;
        m_status.positionY = status.positionY;
        m_status.handbrakeButtonPressed = status.handbrakeButtonPressed;
        m_status.reverseButtonPressed = status.reverseButtonPressed;

        const VehicleDriverInput& input = *m_vehicle.driverInput;
        m_driverInput.m_slopeChangePointX = input.slopeChangePointX;
        m_driverInput.m_initialSlope = input.initialSlope;
        m_driverInput.m_deadZone = input.deadZone;
        m_driverInput.m_autoReverse = input.autoReverse;

        const VehicleSteering& steering = *m_vehicle.steering;
        m_steering.m_maxSteeringAngle = steering.maxSteeringAngle;
        m_steering.m_maxSpeedFullSteeringAngle = steering.maxSpeedFullSteeringAngle;
        m_steering.m_doesWheelSteer.assign(steering.doesWheelSteer.begin(), steering.doesWheelSteer.end());

        const VehicleEngine& engine = *m_vehicle.engine;
        m_engine.m_minRPM = engine.minRPM;
        m_engine.m_optRPM = engine.optRPM;
        m_engine.m_maxRPM = engine.maxRPM;
        m_engine.m_maxTorque = engine.maxTorque;
        m_engine.m_torqueFactorAtMinRPM = engine.torqueFactorAtMinRPM;
        m_engine.m_torqueFactorAtMaxRPM = engine.torqueFactorAtMaxRPM;
        m_engine.m_resistanceFactorAtMinRPM = engine.resistanceFactorAtMinRPM;
        m_engine.m_resistanceFactorAtOptRPM = engine.resistanceFactorAtOptRPM;
        m_engine.m_resistanceFactorAtMaxRPM = engine.resistanceFactorAtMaxRPM;
        m_engine.m_clutchSlipRPM = engine.clutchSlipRPM;

        const VehicleTransmission& transmission = *m_vehicle.transmission;
        m_transmission.m_downshiftRPM = transmission.downshiftRPM;
        m_transmission.m_upshiftRPM = transmission.upshiftRPM;
        m_transmission.m_primaryTransmissionRatio = transmission.primaryTransmissionRatio;
        m_transmission.m_clutchDelayTime = transmission.clutchDelayTime;
        m_transmission.m_reverseGearRatio = transmission.reverseGearRatio;
        m_transmission.m_gearsRatio = transmission.gearsRatio;
        m_transmission.m_wheelsTorqueRatio = transmission.wheelsTorqueRatio;

        const VehicleBrake& brake = *m_vehicle.brake;
        m_brake.m_wheelsMinTimeToBlock = brake.wheelsMinTimeToBlock;
        m_brake.m_wheelBrakingProperties.clear();
        for (const VehicleBrake::Wheel& wheel : brake.wheels)
            m_brake.m_wheelBrakingProperties.push_back(
                {wheel.maxBreakingTorque, wheel.minPedalInputToBlock, wheel.isConnectedToHandbrake});

        m_suspension.m_wheelSpringParams.clear();
        for (const VehicleSuspension::Spring& spring : m_vehicle.suspension->springs)
            m_suspension.m_wheelSpringParams.push_back(
                {spring.strength, spring.dampingCompression, spring.dampingRelaxation});

        const VehicleAerodynamics& aerodynamics = *m_vehicle.aerodynamics;
        m_aerodynamics.m_airDensity = aerodynamics.airDensity;
        m_aerodynamics.m_frontalArea = aerodynamics.frontalArea;
        m_aerodynamics.m_dragCoefficient = aerodynamics.dragCoefficient;
        m_aerodynamics.m_liftCoefficient = aerodynamics.liftCoefficient;
        m_aerodynamics.m_extraGravity = {aerodynamics.extraGravity.x, aerodynamics.extraGravity.y,
                                         aerodynamics.extraGravity.z};

        const VehicleVelocityDamper& damper = *m_vehicle.velocityDamper;
        m_velocityDamper.m_normalSpinDamping = damper.normalSpinDamping;
        m_velocityDamper.m_collisionSpinDamping = damper.collisionSpinDamping;
        m_velocityDamper.m_collisionThreshold = damper.collisionThreshold;
    }

    void ReportState()
    {
        m_vehicle.rpm = m_instance.m_rpm;
        m_vehicle.gear = m_instance.m_currentGear;
        m_vehicle.reversing = m_instance.m_isReversing;
        m_vehicle.tryingToReverse = m_instance.m_tryingToReverse;
        m_vehicle.mainSteeringAngle = m_instance.m_mainSteeringAngle;
        m_vehicle.wheelStates.resize(m_instance.m_wheelsInfo.size());
        for (std::size_t i = 0; i < m_vehicle.wheelStates.size(); ++i) {
            const kit::VehicleInstance::WheelInfo& in = m_instance.m_wheelsInfo[i];
            VehicleWheelState& out = m_vehicle.wheelStates[i];
            out.inContact = in.contactBody != nullptr;
            out.contactPoint = in.contactPosition;
            out.contactNormal = in.contactNormal;
            out.suspensionDirection = in.suspensionDirectionWs;
            out.suspensionLength = in.currentSuspensionLength;
            out.steeringAngle = i < m_instance.m_wheelsSteeringAngle.size() ? m_instance.m_wheelsSteeringAngle[i] : 0.0f;
            out.spinVelocity = in.spinVelocity;
            out.spinAngle = in.spinAngle;
            out.skidEnergyDensity = in.skidEnergyDensity;
            out.sideSlipVelocity = in.sideSlipVelocity;
        }
    }

    RaycastVehicle& m_vehicle;
    kit::VehicleData m_data;
    kit::DriverInputAnalogStatus m_status;
    GameDriverInput m_driverInput;
    GameSteering m_steering;
    kit::DefaultEngine m_engine;
    kit::DefaultTransmission m_transmission;
    kit::DefaultBrake m_brake;
    kit::DefaultSuspension m_suspension;
    kit::DefaultAerodynamics m_aerodynamics;
    kit::DefaultVelocityDamper m_velocityDamper;
    kit::RayCastWheelCollide m_wheelCollide;
    kit::VehicleInstance m_instance;
};

RaycastVehicle::RaycastVehicle(PhysicsBody* chassisBody) : chassis(chassisBody) {}
RaycastVehicle::~RaycastVehicle() = default;

namespace {

class VehicleStepAction final : public physics::Action {
public:
    explicit VehicleStepAction(RaycastVehicle* vehicle) : m_vehicle(vehicle) {}
    void Apply(physics::World&, float dt) override { StepVehicle(*m_vehicle, dt); }

private:
    RaycastVehicle* m_vehicle;
};

} // namespace

void InitVehicle(RaycastVehicle& vehicle)
{
    physics::Body* const chassis = AsBody(vehicle.chassis);
    const bool isComplete = vehicle.data && vehicle.driverInput && vehicle.steering && vehicle.engine
        && vehicle.transmission && vehicle.brake && vehicle.suspension && vehicle.aerodynamics && vehicle.wheelCollide
        && vehicle.velocityDamper && vehicle.driverStatus;
    if (chassis && isComplete && vehicle.data->numWheels > 0)
        vehicle.simulation = std::make_unique<VehicleSimulation>(vehicle, chassis);
}

void StepVehicle(RaycastVehicle& vehicle, float dt)
{
    const physics::Body* const chassis = AsBody(vehicle.chassis);
    // The world leaves the actions of sleeping bodies alone.
    if (!vehicle.simulation || dt <= 0.0f || !chassis || !chassis->GetWorld() || !chassis->IsDynamic()
        || !chassis->IsActive())
        return;
    vehicle.simulation->Step(dt);
}

bool VehicleSimWheelFrame(const RaycastVehicle& vehicle, int wheel, ape::Matrix34& frame)
{
    const physics::Body* const chassis = AsBody(vehicle.chassis);
    if (!vehicle.simulation || !chassis || wheel < 0 || std::size_t(wheel) >= vehicle.wheelStates.size())
        return false;
    frame = vehicle.simulation->WheelFrame(wheel, chassis->Transform());
    return true;
}

void AddVehicleToWorld(RaycastVehicle* vehicle)
{
    if (!vehicle || vehicle->stepAction)
        return;
    physics::World& world = physics::EnsureWorld();
    if (vehicle->simulation)
        vehicle->simulation->EnterWorld(world);
    auto* action = new VehicleStepAction(vehicle);
    vehicle->stepAction = action;
    world.AddAction(action);
}

void RemoveVehicleFromWorld(RaycastVehicle* vehicle)
{
    if (!vehicle || !vehicle->stepAction)
        return;
    if (physics::World* world = physics::CurrentWorld())
        world->RemoveAction(static_cast<VehicleStepAction*>(vehicle->stepAction));   // the world deletes it
    vehicle->stepAction = nullptr;
    if (vehicle->simulation)
        vehicle->simulation->LeaveWorld();
}

} // namespace objects
} // namespace sly

// Default vehicle components; see hkVehicle.h.
#include "middleware/havok/hkVehicle.h"
#include "middleware/havok/hkMemory.h"
#include "ape/math/ApeMatrixOps.h"
#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkWorldQueries.h"

#include "sly/physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace hk::vehicle {

namespace {
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
} // namespace

// --- driver input -------------------------------------------------------------------

// @func 0x009F99BC hkpVehicleDriverInputAnalogStatus::clone
DriverInputAnalogStatus* DriverInputAnalogStatus::clone() const
{
    auto* copy = new DriverInputAnalogStatus();
    copy->positionX = positionX;
    copy->positionY = positionY;
    copy->handbrakeButtonPressed = handbrakeButtonPressed;
    copy->reverseButtonPressed = reverseButtonPressed;
    return copy;
}

// @func 0x009F9CB8 hkpVehicleDefaultAnalogDriverInput::hkpVehicleDefaultAnalogDriverInput
DefaultAnalogDriverInput::DefaultAnalogDriverInput() = default;

// Nothing inside the dead zone; then the initial slope up to the change point, and a
// straight line from there to full lock at |x| = 1.
// @func 0x009F9A60 hkpVehicleDefaultAnalogDriverInput::calcSteeringInput
float DefaultAnalogDriverInput::calcSteeringInput(const DriverInputAnalogStatus& status) const
{
    const float x = status.positionX;
    const float absX = std::fabs(x);
    if (absX < m_deadZone)
        return 0.0f;
    const float sign = x > 0.0f ? 1.0f : -1.0f;
    if (absX < m_slopeChangePointX)
        return sign * (absX - m_deadZone) * m_initialSlope;
    const float valueAtChange = (m_slopeChangePointX - m_deadZone) * m_initialSlope;
    const float span = (1.0f - m_deadZone) - (m_slopeChangePointX - m_deadZone);
    return sign * (valueAtChange + (1.0f - valueAtChange) / span * (absX - m_slopeChangePointX));
}

// With auto-reverse, pulling back while reversing accelerates (backwards).
// @func 0x009F9C20 hkpVehicleDefaultAnalogDriverInput::calcAcceleratorInput
float DefaultAnalogDriverInput::calcAcceleratorInput(const VehicleState& vehicle,
                                                     const DriverInputAnalogStatus& status) const
{
    const float y = (vehicle.tryingToReverse && m_autoReverse) ? -status.positionY : status.positionY;
    return y < 0.0f ? 0.0f : y;
}

// The opposite direction of the stick brakes; reversing without auto-reverse brakes
// fully (the reverse button is held).
// @func 0x009F9CF8 hkpVehicleDefaultAnalogDriverInput::calcTryingToReverse
bool DefaultAnalogDriverInput::calcTryingToReverse(const VehicleState& vehicle,
                                                   const DriverInputAnalogStatus& status) const
{
    if (!m_autoReverse)
        return status.reverseButtonPressed;

    constexpr float kPullBackThreshold = 0.1f;
    constexpr float kSlowSpeed = 1.3888888f;   // 5 km/h in m/s
    constexpr float kMinSpeed = 1.1920929e-7f;
    const bool pullingBack = status.positionY > kPullBackThreshold;

    const Vec3& v = vehicle.chassisLinearVelocity;
    const float speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (pullingBack && speed > kMinSpeed) {
        const Vec3& f = vehicle.chassisForward;
        const float forwardLength = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        const float along = forwardLength > 0.0f ? (v.x * f.x + v.y * f.y + v.z * f.z) / (speed * forwardLength) : 0.0f;
        if (along < kMinSpeed)
            return true;   // already rolling backwards
    }
    const bool slow = speed < kSlowSpeed;
    if (vehicle.tryingToReverse)
        return !slow || pullingBack;
    return slow && pullingBack;
}

// @func 0x009F9ADC hkpVehicleDriverInput::calcDriverInput
void DefaultAnalogDriverInput::calcDriverInput(float deltaTime, const VehicleState& vehicle,
                                               const DriverInputAnalogStatus& status, FilteredDriverInput& out) const
{
    (void)deltaTime;
    out.steeringWheelInput = calcSteeringInput(status);
    out.acceleratorPedalInput = calcAcceleratorInput(vehicle, status);
    out.brakePedalInput = calcBrakeInput(vehicle, status);
    out.handbrakeOn = status.handbrakeButtonPressed;
    out.tryingToReverse = calcTryingToReverse(vehicle, status);
}

// @func 0x009F9C68 hkpVehicleDefaultAnalogDriverInput::calcBrakeInput
float DefaultAnalogDriverInput::calcBrakeInput(const VehicleState& vehicle, const DriverInputAnalogStatus& status) const
{
    if (vehicle.tryingToReverse && !m_autoReverse)
        return 1.0f;
    const float y = (vehicle.tryingToReverse && m_autoReverse) ? -status.positionY : status.positionY;
    return y > 0.0f ? 0.0f : -y;
}

// --- engine -------------------------------------------------------------------------

// @func 0x009FA1A8 hkpVehicleDefaultEngine::hkpVehicleDefaultEngine
DefaultEngine::DefaultEngine()
    : m_minRPM(1000.0f), m_optRPM(4000.0f), m_maxRPM(6000.0f), m_maxTorque(800.0f),
      m_torqueFactorAtMinRPM(1.0f), m_torqueFactorAtMaxRPM(1.0f), m_resistanceFactorAtMinRPM(0.0f),
      m_resistanceFactorAtOptRPM(0.0f), m_resistanceFactorAtMaxRPM(0.0f), m_clutchSlipRPM(2000.0f)
{
}

// @func 0x009FA048 hkpVehicleDefaultEngine::calcEngineInfo
void DefaultEngine::calcEngineInfo(float, const VehicleState&, const FilteredDriverInput& input,
                                   const TransmissionOutput& transmission, EngineOutput& out) const
{
    const float throttle = input.acceleratorPedalInput;
    float rpm = transmission.transmissionRPM;

    // Below the minimum the clutch slips: the engine runs above the wheels' rpm.
    if (rpm < m_minRPM) {
        const float half = m_minRPM * 0.5f;
        const float slip = throttle * m_clutchSlipRPM;
        if (rpm < half)
            rpm = m_minRPM + slip;
        else
            rpm = m_minRPM + slip * (rpm - half) / (m_minRPM - half);
    }

    const float fromOpt = rpm - m_optRPM;
    float torqueFactor;
    float resistance;
    if (fromOpt < 0.0f) {
        const float inv = 1.0f / (m_minRPM - m_optRPM);
        torqueFactor = 1.0f + inv * inv * (m_torqueFactorAtMinRPM - 1.0f) * fromOpt * fromOpt;
        resistance = m_resistanceFactorAtOptRPM + fromOpt * inv * (m_resistanceFactorAtMinRPM - m_resistanceFactorAtOptRPM);
        float resistanceTorque = m_maxTorque * resistance;
        // Fade the resistance in while the wheels are still below the minimum rpm.
        if (transmission.transmissionRPM < m_minRPM)
            resistanceTorque *= transmission.transmissionRPM / m_minRPM;
        out.rpm = rpm;
        out.torque = m_maxTorque * torqueFactor * throttle - resistanceTorque;
        return;
    }
    if (rpm >= m_maxRPM) {
        out.rpm = m_maxRPM;
        out.torque = -m_resistanceFactorAtMaxRPM * m_maxTorque;
        return;
    }
    const float inv = 1.0f / (m_maxRPM - m_optRPM);
    torqueFactor = 1.0f + inv * inv * (m_torqueFactorAtMaxRPM - 1.0f) * fromOpt * fromOpt;
    resistance = m_resistanceFactorAtOptRPM + fromOpt * inv * (m_resistanceFactorAtMaxRPM - m_resistanceFactorAtOptRPM);
    out.rpm = rpm;
    out.torque = m_maxTorque * torqueFactor * throttle - m_maxTorque * resistance;
}

// --- transmission -------------------------------------------------------------------

// @func 0x009FE348 hkpVehicleDefaultTransmission::hkpVehicleDefaultTransmission
DefaultTransmission::DefaultTransmission() = default;

// @func 0x009FDFB0 hkpVehicleDefaultTransmission::calcTransmission
void DefaultTransmission::calcTransmission(float deltaTime, const VehicleState& vehicle, TransmissionOutput& out) const
{
    out.isReversing = calcIsReversing(vehicle, out);
    out.mainTransmittedTorque = calcMainTransmittedTorque(vehicle, out);
    out.transmissionRPM = calcTransmissionRPM(vehicle, out);
    out.wheelsTransmittedTorque.resize(m_wheelsTorqueRatio.size());
    for (std::size_t i = 0; i < m_wheelsTorqueRatio.size(); ++i)
        out.wheelsTransmittedTorque[i] = out.mainTransmittedTorque * m_wheelsTorqueRatio[i];
    updateCurrentGear(deltaTime, vehicle, out);
}

// No torque reaches the wheels while the clutch is disengaged for a gear change.
// @func 0x009FDF3C hkpVehicleDefaultTransmission::calcMainTransmittedTorque
float DefaultTransmission::calcMainTransmittedTorque(const VehicleState& vehicle, const TransmissionOutput& out) const
{
    if (out.delayed)
        return 0.0f;
    return vehicle.engineTorque * getCurrentRatio(out);
}

// The wheels' spin (rad/s -> rpm), weighted by each wheel's share of the torque,
// through the current ratio; never negative.
// @func 0x009FE280 hkpVehicleDefaultTransmission::calcTransmissionRPM
float DefaultTransmission::calcTransmissionRPM(const VehicleState& vehicle, const TransmissionOutput& out) const
{
    constexpr float kRadPerSecToRpm = 60.0f * 0.15915494f;   // 60 / (2 pi)
    float wheelsRpm = 0.0f;
    const std::size_t n = std::min(vehicle.wheels.size(), m_wheelsTorqueRatio.size());
    for (std::size_t i = 0; i < n; ++i)
        wheelsRpm += vehicle.wheels[i].spinVelocity * kRadPerSecToRpm * m_wheelsTorqueRatio[i];
    const float rpm = getCurrentRatio(out) * wheelsRpm;
    return rpm > 0.0f ? rpm : 0.0f;
}

// Reverse gear is engaged when the driver wants to reverse and no forward gear is in.
// @func 0x009FE178 hkpVehicleDefaultTransmission::calcIsReversing
bool DefaultTransmission::calcIsReversing(const VehicleState& vehicle, const TransmissionOutput& out) const
{
    return vehicle.tryingToReverse && out.currentGear <= 0;
}

// Counts the clutch delay down; outside it, shifts down below the downshift rpm and
// up above the upshift rpm, starting a new delay with each change.
// @func 0x009FE1B4 hkpVehicleDefaultTransmission::updateCurrentGear
void DefaultTransmission::updateCurrentGear(float deltaTime, const VehicleState&, TransmissionOutput& out) const
{
    out.clutchDelayCountdown -= deltaTime;
    if (out.delayed && out.clutchDelayCountdown <= 0.0f)
        out.delayed = false;
    if (out.isReversing)
        return;
    if (out.transmissionRPM < m_downshiftRPM && out.currentGear > 0) {
        --out.currentGear;
        out.clutchDelayCountdown = m_clutchDelayTime;
        out.delayed = true;
    }
    if (out.transmissionRPM > m_upshiftRPM && out.currentGear + 1 < int(m_gearsRatio.size())) {
        ++out.currentGear;
        out.clutchDelayCountdown = m_clutchDelayTime;
        out.delayed = true;
    }
}

// @func 0x009FE130 hkpVehicleDefaultTransmission::getCurrentRatio
float DefaultTransmission::getCurrentRatio(const TransmissionOutput& out) const
{
    if (out.isReversing)
        return -m_reverseGearRatio * m_primaryTransmissionRatio;
    return m_gearsRatio[out.currentGear] * m_primaryTransmissionRatio;
}

// --- steering -----------------------------------------------------------------------

// @func 0x009FD9E4 hkpVehicleDefaultSteering::hkpVehicleDefaultSteering
DefaultSteering::DefaultSteering() = default;

// @func 0x009FD904 hkpVehicleDefaultSteering::calcSteering
void DefaultSteering::calcSteering(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                                   SteeringOutput& out) const
{
    calcMainSteeringAngle(deltaTime, vehicle, input, out);
    out.wheelsSteeringAngle.resize(m_doesWheelSteer.size());
    for (std::size_t i = 0; i < m_doesWheelSteer.size(); ++i)
        out.wheelsSteeringAngle[i] = m_doesWheelSteer[i] ? out.mainSteeringAngle : 0.0f;
}

// Above the full-angle speed the angle shrinks with the square of the speed ratio.
// @func 0x009FD830 hkpVehicleDefaultSteering::calcMainSteeringAngle
void DefaultSteering::calcMainSteeringAngle(float, const VehicleState& vehicle, const FilteredDriverInput& input,
                                            SteeringOutput& out) const
{
    const float angle = input.steeringWheelInput * m_maxSteeringAngle;
    out.mainSteeringAngle = angle;
    out.mainSteeringAngleAssumingNoReduction = angle;
    const float forwardSpeed = dot(vehicle.chassisLinearVelocity, vehicle.chassisForward);
    if (forwardSpeed > m_maxSpeedFullSteeringAngle) {
        const float ratio = m_maxSpeedFullSteeringAngle / forwardSpeed;
        out.mainSteeringAngle = ratio * (ratio * out.mainSteeringAngle);
    }
}

// --- other default components -------------------------------------------------------

// @func 0x009FF030 hkpVehicleDefaultVelocityDamper::hkpVehicleDefaultVelocityDamper
DefaultVelocityDamper::DefaultVelocityDamper() = default;

// @func 0x009F5BE8 hkpVehicleDefaultAerodynamics::hkpVehicleDefaultAerodynamics
DefaultAerodynamics::DefaultAerodynamics() = default;

// @func 0x009F6180 hkpVehicleDefaultBrake::hkpVehicleDefaultBrake
DefaultBrake::DefaultBrake() = default;

// Each wheel gets the torque that would stop it within the step, capped by its share of
// the pedal; handbrake wheels lock. Wheels whose blocking threshold the pedal passes lock
// once the pedal has been held that hard for the minimum time.
// @func 0x009F5F40 hkpVehicleDefaultBrake::calcBreakingInfo
void DefaultBrake::calcBreakingInfo(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                                    BrakingOutput& out) const
{
    const std::size_t numWheels = std::min(vehicle.wheels.size(), m_wheelBrakingProperties.size());
    const float pedal = input.brakePedalInput;
    out.wheelBrakingTorque.resize(numWheels);
    out.isFixed.resize(numWheels);
    bool pedalBeyondBlocking = false;
    for (std::size_t i = 0; i < numWheels; ++i) {
        const WheelBrakingProperties& props = m_wheelBrakingProperties[i];
        const VehicleState::Wheel& wheel = vehicle.wheels[i];
        out.isFixed[i] = props.isConnectedToHandbrake && input.handbrakeOn;
        if (props.minPedalInputToBlock < pedal)
            pedalBeyondBlocking = true;
        const float maxTorque = pedal * props.maxBreakingTorque;
        const float stoppingTorque = wheel.radius * (wheel.radius * wheel.spinVelocity) * (-1.0f / deltaTime * wheel.mass);
        if (std::fabs(stoppingTorque) <= maxTorque)
            out.wheelBrakingTorque[i] = stoppingTorque;
        else
            out.wheelBrakingTorque[i] = stoppingTorque > 0.0f ? maxTorque : -maxTorque;
    }
    if (!pedalBeyondBlocking) {
        out.wheelsCurrentlyBlockedTime = 0.0f;
        return;
    }
    if (m_wheelsMinTimeToBlock > out.wheelsCurrentlyBlockedTime) {
        out.wheelsCurrentlyBlockedTime += deltaTime;
        return;
    }
    for (std::size_t i = 0; i < numWheels; ++i)
        if (m_wheelBrakingProperties[i].minPedalInputToBlock < pedal)
            out.isFixed[i] = true;
}

// --- world membership ---------------------------------------------------------------

// @func 0x00A010D8 hkpVehicleRayCastWheelCollide::hkpVehicleRayCastWheelCollide
RayCastWheelCollide::RayCastWheelCollide() = default;

// @func 0x00A01E90 hkpVehicleRayCastWheelCollide::~hkpVehicleRayCastWheelCollide
RayCastWheelCollide::~RayCastWheelCollide()
{
    if (m_phantom)
        m_phantom->RemoveReference();
    m_phantom = nullptr;
}

// @func 0x009FDB20 hkpVehicleDefaultSuspension::calcSuspension
void DefaultSuspension::calcSuspension(float /*deltaTime*/, const VehicleInstance& vehicle,
                                       const CollisionDetectionWheelOutput* cdInfo, float* suspensionForceOut) const
{
    const float chassisMass = vehicle.m_chassis->Mass();
    for (int wheel = 0; wheel < vehicle.m_numWheels; ++wheel) {
        const CollisionDetectionWheelOutput& out = cdInfo[wheel];
        if (!out.contactBody) {
            suspensionForceOut[wheel] = 0.0f;
            continue;
        }
        const WheelSpringParameters& spring = m_wheelSpringParams[wheel];
        const float compression = vehicle.m_suspensionLengths[wheel] - out.currentSuspensionLength;
        const float closingSpeed = out.suspensionClosingSpeed;
        const float damping = closingSpeed < 0.0f ? spring.dampingCompression : spring.dampingRelaxation;
        const float force = compression * spring.strength * out.suspensionScalingFactor - damping * closingSpeed;
        suspensionForceOut[wheel] = force * chassisMass;
    }
}

// @func 0x00A01C80 hkpVehicleRayCastWheelCollide::clone
RayCastWheelCollide* RayCastWheelCollide::clone(const sly::physics::Body& chassis,
                                                const std::vector<sly::physics::Phantom*>& phantoms) const
{
    auto* copy = new RayCastWheelCollide();
    copy->m_phantom = phantoms[0];
    copy->m_phantom->AddReference();
    // The console moves the phantom's reject-chassis overlap listener over to the copy;
    // the port's casts skip the chassis themselves, so only the chassis is recorded.
    copy->m_wheelCollisionFilterInfo = m_wheelCollisionFilterInfo;
    copy->m_chassis = &chassis;
    return copy;
}

// @func 0x00A01DBC hkpVehicleRayCastWheelCollide::~hkpVehicleRayCastWheelCollide (deleting)
void RayCastWheelCollide::destroyAndFree(RayCastWheelCollide* collide)
{
    const int size = collide->m_memSizeAndFlags;
    collide->~RayCastWheelCollide();
    hk::MemoryRouter::getInstance().heap().blockFree(collide, size);
}

// NOTE: the console wheel state also holds the cast shape; the port's phantom
// carries its own shape.
// @func 0x00A00290 hkpVehicleLinearCastWheelCollide::~hkpVehicleLinearCastWheelCollide
LinearCastWheelCollide::~LinearCastWheelCollide()
{
    for (WheelState& wheel : m_wheelStates) {
        if (wheel.phantom)
            wheel.phantom->RemoveReference();
        wheel.phantom = nullptr;
    }
}

// @func 0x00A000C8 hkpVehicleLinearCastWheelCollide::~hkpVehicleLinearCastWheelCollide (deleting)
void LinearCastWheelCollide::destroyAndFree(LinearCastWheelCollide* collide)
{
    const int size = collide->m_memSizeAndFlags;
    collide->~LinearCastWheelCollide();
    hk::MemoryRouter::getInstance().heap().blockFree(collide, size);
}

// @func 0x00A01234 hkpVehicleRayCastWheelCollide::getPhantoms
void RayCastWheelCollide::getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut)
{
    phantomsOut.push_back(m_phantom);
}

// @func 0x00A01198 hkpVehicleRayCastWheelCollide::addToWorld
void RayCastWheelCollide::addToWorld(sly::physics::World* world) { world->Add(m_phantom); }

// @func 0x00A01168 hkpVehicleRayCastWheelCollide::removeFromWorld
void RayCastWheelCollide::removeFromWorld() { m_phantom->GetWorld()->Remove(m_phantom); }

// @func 0x009FF408 hkpVehicleLinearCastWheelCollide::getPhantoms
void LinearCastWheelCollide::getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut)
{
    for (const WheelState& wheel : m_wheelStates)
        phantomsOut.push_back(wheel.phantom);
}

// @func 0x009FF378 hkpVehicleLinearCastWheelCollide::addToWorld
void LinearCastWheelCollide::addToWorld(sly::physics::World* world)
{
    for (const WheelState& wheel : m_wheelStates)
        world->Add(wheel.phantom);
}

// @func 0x009FF2F0 hkpVehicleLinearCastWheelCollide::removeFromWorld
void LinearCastWheelCollide::removeFromWorld()
{
    for (const WheelState& wheel : m_wheelStates)
        wheel.phantom->GetWorld()->Remove(wheel.phantom);
}

// @func 0x009FF6F0 hkpVehicleLinearCastWheelCollide::setCollisionFilterInfo
void LinearCastWheelCollide::setCollisionFilterInfo(std::uint32_t filterInfo)
{
    m_wheelCollisionFilterInfo = filterInfo;
    for (const WheelState& wheel : m_wheelStates) {
        if (wheel.phantom)
            wheel.phantom->SetFilterInfo(filterInfo);
    }
}

namespace {
float chassisSpeed(const sly::physics::Body& chassis)
{
    const ape::Vec3& v = chassis.LinearVelocity();
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}
} // namespace

// @func 0x009ECB54 hkpVehicleInstance::hkpVehicleInstance
VehicleInstance::VehicleInstance(sly::physics::Body* chassis) : m_chassis(chassis) {}

// @func 0x009ED188 hkpVehicleInstance::~hkpVehicleInstance
// @func 0x009EE2A0 hkpVehicleInstance::~hkpVehicleInstance (base object copy)
VehicleInstance::~VehicleInstance() = default;

// m/s to km/h: / 1000 m * 3600 s.
// @func 0x009ECCE8 hkpVehicleInstance::calcKMPH
float VehicleInstance::calcKMPH() const { return chassisSpeed(*m_chassis) / 1000.0f * 3600.0f; }

// m/s to mph: / 1609.3 m * 3600 s.
// @func 0x009ECC58 hkpVehicleInstance::calcMPH
float VehicleInstance::calcMPH() const { return chassisSpeed(*m_chassis) / 1609.3f * 3600.0f; }

// @func 0x009EC798 hkpVehicleInstance::getPhantoms
void VehicleInstance::getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut)
{
    m_wheelCollide->getPhantoms(phantomsOut);
}

// The chassis goes in first (activated), then the wheel collision objects.
// @func 0x009ECAE0 hkpVehicleInstance::addToWorld
void VehicleInstance::addToWorld(sly::physics::World* world)
{
    world->Add(m_chassis);
    m_wheelCollide->addToWorld(world);
}

// @func 0x009ECA78 hkpVehicleInstance::removeFromWorld
void VehicleInstance::removeFromWorld()
{
    m_wheelCollide->removeFromWorld();
    m_chassis->GetWorld()->Remove(m_chassis);
}

// @func 0x009FDF0C hkpVehicleDefaultTransmission::calculatePrimaryTransmissionRatio
float DefaultTransmission::calculatePrimaryTransmissionRatio(float vehicleTopSpeed, float wheelRadius,
                                                            float maxEngineRpm, float topGearRatio)
{
    constexpr float kMphToKmph = 1.605f;
    constexpr float kKmphPerMps = 3.6f;
    constexpr float kTwoPi = 6.2831855f;
    const float speed = vehicleTopSpeed * kMphToKmph / kKmphPerMps;   // m/s
    const float wheelRpm = speed / wheelRadius * 60.0f / kTwoPi;
    return maxEngineRpm / wheelRpm / topGearRatio;
}

// The member initialisers hold the defaults.
// @func 0x009EBFF0 hkpVehicleData::hkpVehicleData
VehicleData::VehicleData() = default;

namespace {
ape::Vec3 absVec(const float (&v)[4]) { return ape::Vec3{std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2]), 0.0f}; }
} // namespace

// @func 0x009EC320 hkpVehicleData::init
void VehicleData::init(const std::vector<SuspensionWheelParameters>& suspensionWheelParams,
                       const sly::physics::Body& chassis)
{
    alreadyInitialised = true;

    int numAxles = 0;
    for (const WheelComponentParams& wheel : wheelParams)
        numAxles = std::max(numAxles, wheel.axle + 1);
    numWheelsPerAxle.assign(std::size_t(numAxles), 0);
    for (const WheelComponentParams& wheel : wheelParams)
        ++numWheelsPerAxle[std::size_t(wheel.axle)];

    // The chassis orientation's columns are up (yaw axis), forward (roll) and right
    // (pitch). The friction inertia scales each axis by its torque factor over its
    // unit inertia, then by the inverse mass.
    const ape::Vec3 up = absVec(chassisOrientation[0]);
    const ape::Vec3 front = absVec(chassisOrientation[1]);
    const ape::Vec3 right = absVec(chassisOrientation[2]);
    const float yaw = torqueYawFactor / chassisUnitInertiaYaw;
    const float roll = torqueRollFactor / chassisUnitInertiaRoll;
    const float pitch = torquePitchFactor / chassisUnitInertiaPitch;
    const float mass = chassis.Mass();
    const float massInv = mass == 0.0f ? 0.0f : 1.0f / mass;
    chassisFrictionInertiaInvDiag[0] = (up.x * yaw + front.x * roll + right.x * pitch) * massInv;
    chassisFrictionInertiaInvDiag[1] = (up.y * yaw + front.y * roll + right.y * pitch) * massInv;
    chassisFrictionInertiaInvDiag[2] = (up.z * yaw + front.z * roll + right.z * pitch) * massInv;
    chassisFrictionInertiaInvDiag[3] = massInv;

    FrictionDescription::Cinfo ci;
    // The diagonal turned into the chassis's current frame: R * diag * R^T, with the
    // chassis axes as the columns of R.
    const ape::Matrix34& frame = chassis.Transform();
    const ape::Vec3* axes[3] = {&frame.xAxis, &frame.yAxis, &frame.zAxis};
    ape::Vec3* rows[3] = {&ci.chassisFrictionInertiaInv.xAxis, &ci.chassisFrictionInertiaInv.yAxis,
                          &ci.chassisFrictionInertiaInv.zAxis};
    for (int i = 0; i < 3; ++i) {
        float row[3] = {};
        for (int k = 0; k < 3; ++k) {
            const float* a = &axes[k]->x;
            for (int j = 0; j < 3; ++j)
                row[j] += a[i] * chassisFrictionInertiaInvDiag[k] * a[j];
        }
        *rows[i] = ape::Vec3{row[0], row[1], row[2], 0.0f};
    }
    // NOTE: the console reads the chassis's swept-transform vector at rigid body +0x160;
    // the positions and directions here are all chassis space, so the local centre of
    // mass is what it stands for.
    ci.chassisCenterOfMass = chassis.LocalCenterOfMass();
    // NOTE: the console takes absolute values of the orientation columns here too.
    ci.directionRight = right;
    ci.directionFront = front;
    ci.directionUp = up;
    ci.chassisMassInv = massInv;
    ci.frictionEqualizer = frictionEqualizer;
    for (std::size_t i = 0; i < wheelParams.size() && i < suspensionWheelParams.size(); ++i) {
        const WheelComponentParams& wheel = wheelParams[i];
        const SuspensionWheelParameters& suspension = suspensionWheelParams[i];
        const int axle = wheel.axle;
        ci.wheelRadius[axle] = wheel.radius;
        ci.wheelPosition[axle] = ape::Vec3{
            suspension.hardpointChassisSpace.x + suspension.directionChassisSpace.x * suspension.length,
            suspension.hardpointChassisSpace.y + suspension.directionChassisSpace.y * suspension.length,
            suspension.hardpointChassisSpace.z + suspension.directionChassisSpace.z * suspension.length, 0.0f};
        ci.wheelAxleAngularInertia[axle] += wheel.radius * wheel.mass;
    }
    FrictionDescription::init(ci, frictionDescription);
}

// ---- vehicle manager -----------------------------------------------------------------

// @func 0x009FAA38 hkpVehicleManager::~hkpVehicleManager
// @func 0x009FB358 hkpMultithreadedVehicleManager::~hkpMultithreadedVehicleManager
// NOTE: the class of the manager with vtable 0x00F29880 is unnamed (it derives from the
// multithreaded one and adds nothing to destroy).
// @func 0x009FC7A8 hkpMultithreadedVehicleManager subclass (vtable 0x00F29880)::~destructor
// The cast batching managers add nothing that needs destroying (the port's
// manager does the batching itself):
// @func 0x009FA2A4 hkpVehicleCastBatchingManager::~hkpVehicleCastBatchingManager
// @func 0x009FBD78 hkpVehicleLinearCastBatchingManager::~hkpVehicleLinearCastBatchingManager
// @func 0x009FCF20 hkpVehicleRayCastBatchingManager::~hkpVehicleRayCastBatchingManager
VehicleManager::~VehicleManager()
{
    for (VehicleInstance* vehicle : m_registeredVehicles)
        vehicle->removeReference();
    m_registeredVehicles.clear();
}

// @func 0x009FAB20 hkpVehicleManager::~hkpVehicleManager (deleting)
// @func 0x009FA3F0 hkpVehicleCastBatchingManager::~hkpVehicleCastBatchingManager (deleting)
// @func 0x009FBDB4 hkpVehicleLinearCastBatchingManager::~hkpVehicleLinearCastBatchingManager (deleting)
// @func 0x009FCFC8 hkpVehicleRayCastBatchingManager::~hkpVehicleRayCastBatchingManager (deleting)
// @func 0x009FC7E8 hkpMultithreadedVehicleManager subclass (vtable 0x00F29880)::~destructor (deleting)
void VehicleManager::destroyAndFree(VehicleManager* manager)
{
    const int size = manager->m_memSizeAndFlags;
    manager->~VehicleManager();
    hk::MemoryRouter::getInstance().heap().blockFree(manager, size);
}

// @func 0x009FA970 hkpVehicleManager::addVehicle
void VehicleManager::addVehicle(VehicleInstance* vehicle)
{
    vehicle->addReference();
    m_registeredVehicles.push_back(vehicle);
}

// @func 0x009FA8B0 hkpVehicleManager::removeVehicle
void VehicleManager::removeVehicle(VehicleInstance* vehicle)
{
    auto it = std::find(m_registeredVehicles.begin(), m_registeredVehicles.end(), vehicle);
    if (it != m_registeredVehicles.end()) {
        *it = m_registeredVehicles.back();
        m_registeredVehicles.pop_back();
    }
    vehicle->removeReference();
}

// @func 0x009FA3A0 hkpMultithreadedVehicleManager::addVehicle
void MultithreadedVehicleManager::addVehicle(VehicleInstance* vehicle)
{
    VehicleManager::addVehicle(vehicle);
    m_totalNumWheels = std::uint16_t(m_totalNumWheels + vehicle->m_numWheels);
}

// @func 0x009FA350 hkpMultithreadedVehicleManager::removeVehicle
void MultithreadedVehicleManager::removeVehicle(VehicleInstance* vehicle)
{
    // The wheel count is read after the base call, as the console does (the manager's
    // own reference is gone, the caller's keeps the vehicle alive).
    VehicleManager::removeVehicle(vehicle);
    m_totalNumWheels = std::uint16_t(m_totalNumWheels - vehicle->m_numWheels);
}

// --- ray-cast wheel collide phantom ---------------------------------------------------

// @func 0x00A015F8 hkpVehicleRayCastWheelCollide::calcWheelsAABB
void RayCastWheelCollide::calcWheelsAabb(const VehicleInstance& vehicle, ape::Aabb& aabbOut) const
{
    const auto& wheels = vehicle.m_wheelsInfo;
    ape::AabbFromPoint(aabbOut, wheels[0].hardPointWs);
    ape::AabbAddPoint(aabbOut, wheels[0].rayEndPointWs);
    for (int i = 1; i < vehicle.m_numWheels; ++i) {
        ape::AabbAddPoint(aabbOut, wheels[i].rayEndPointWs);
        ape::AabbAddPoint(aabbOut, wheels[i].hardPointWs);
    }
}

// @func 0x00A011C8 hkpVehicleRayCastWheelCollide::updateBeforeCollisionDetection
void RayCastWheelCollide::updateBeforeCollisionDetection(const VehicleInstance& vehicle)
{
    ape::Aabb aabb;
    calcWheelsAabb(vehicle, aabb);
    m_phantom->SetBox(aabb);
}

namespace {
// Velocity of the point `p` carried by `body`.
ape::Vec3 pointVelocity(const sly::physics::Body& body, const ape::Vec3& p)
{
    const ape::Vec3 com = body.CenterOfMass();
    const ape::Vec3 arm{p.x - com.x, p.y - com.y, p.z - com.z, 0.0f};
    const ape::Vec3& w = body.AngularVelocity();
    const ape::Vec3& v = body.LinearVelocity();
    return {v.x + w.y * arm.z - w.z * arm.y, v.y + w.z * arm.x - w.x * arm.z, v.z + w.x * arm.y - w.y * arm.x, 0.0f};
}
} // namespace

// @func 0x00A019E0 hkpVehicleRayCastWheelCollide::getCollisionOutputFromCastResult
void RayCastWheelCollide::getCollisionOutputFromCastResult(const VehicleInstance& vehicle, int wheel,
                                                           const WorldRayCastOutput& hit,
                                                           CollisionDetectionWheelOutput& out)
{
    const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[wheel];
    const float length = vehicle.m_suspensionLengths[wheel];
    const float radius = vehicle.m_wheelRadii.empty() ? 0.0f : vehicle.m_wheelRadii[wheel];

    out.contactNormal = {hit.normal.x, hit.normal.y, hit.normal.z, out.contactNormal.pad};
    for (int i = 0; i < 8; ++i)
        out.contactShapeKeys[i] = hit.shapeKeys[i];

    sly::physics::Body* ground = nullptr;
    if (sly::physics::WorldObject* object = hit.rootCollidable ? worldObjectOf(hit.rootCollidable) : nullptr)
        if (object->Type() == sly::physics::ObjectType::Body)
            ground = static_cast<sly::physics::Body*>(object);
    out.contactBody = ground;

    // The ray runs from the hard point over the suspension plus the wheel radius.
    const float travel = (length + radius) * hit.hitFraction;
    out.currentSuspensionLength = travel - radius;
    const ape::Vec3& down = info.suspensionDirectionWs;
    out.contactPosition = {info.hardPointWs.x + down.x * travel, info.hardPointWs.y + down.y * travel,
                           info.hardPointWs.z + down.z * travel, out.contactPosition.pad};
    out.contactNormal.pad = out.currentSuspensionLength;   // w: suspension length
    out.contactFriction = ground ? ground->Friction() : 0.0f;

    const ape::Vec3& n = out.contactNormal;
    const float denominator = n.x * down.x + n.y * down.y + n.z * down.z;
    if (denominator >= -vehicle.m_normalClippingAngleCos) {
        // Too steep a contact: no closing speed, the clipping angle's scale.
        out.suspensionClosingSpeed = 0.0f;
        out.suspensionScalingFactor = 1.0f / vehicle.m_normalClippingAngleCos;
        return;
    }
    const float inverse = -1.0f / denominator;
    out.suspensionScalingFactor = inverse;
    const ape::Vec3 chassisVelocity = vehicle.m_chassis ? pointVelocity(*vehicle.m_chassis, out.contactPosition)
                                                        : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    const ape::Vec3 groundVelocity = ground ? pointVelocity(*ground, out.contactPosition)
                                            : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    const float relative = n.x * (groundVelocity.x - chassisVelocity.x) + n.y * (groundVelocity.y - chassisVelocity.y) +
                           n.z * (groundVelocity.z - chassisVelocity.z);
    out.suspensionClosingSpeed = relative * inverse;
}

namespace {
// Keeps the closest hit that is not on the chassis (hkpRejectChassisListener's job on
// the console, where the chassis never enters the phantom's overlap list).
class ClosestNonChassisCollector : public RayHitCollector {
public:
    ClosestNonChassisCollector(const sly::physics::Body* chassis, WorldRayCastOutput& output)
        : m_chassis(chassis), m_output(output)
    {
    }
    void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo) override
    {
        const Collidable& root = rootCollidable(cdBody);
        const sly::physics::WorldObject* object = worldObjectOf(&root);
        if (object && object == m_chassis)
            return;
        if (hitInfo.hitFraction >= m_output.hitFraction)
            return;
        static_cast<ShapeRayCastCollectorOutput&>(m_output) = hitInfo;
        m_output.rootCollidable = &root;
        m_earlyOutHitFraction = hitInfo.hitFraction;
    }

private:
    const sly::physics::Body* m_chassis;
    WorldRayCastOutput& m_output;
};
} // namespace

// @func 0x00A012EC hkpVehicleRayCastWheelCollide::init
void RayCastWheelCollide::init(const VehicleInstance& vehicle)
{
    ape::Aabb aabb;
    calcWheelsAabb(vehicle, aabb);
    m_phantom = new sly::physics::Phantom(aabb);
    m_phantom->SetFilterInfo(m_wheelCollisionFilterInfo);
    m_chassis = vehicle.m_chassis;
}

// @func 0x00A016C0 hkpVehicleRayCastWheelCollide::castSingleWheel
void RayCastWheelCollide::castSingleWheel(const VehicleInstance& vehicle, int wheel, WorldRayCastOutput& output) const
{
    const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[wheel];
    WorldRayCastInput input;
    input.m_from = {{info.hardPointWs.x, info.hardPointWs.y, info.hardPointWs.z, 0.0f}};
    input.m_to = {{info.rayEndPointWs.x, info.rayEndPointWs.y, info.rayEndPointWs.z, 0.0f}};
    input.m_enableShapeCollectionFilter = true;
    input.m_filterInfo = m_wheelCollisionFilterInfo;
    const sly::physics::World* world = m_phantom ? m_phantom->GetWorld() : nullptr;
    if (!world)
        return;
    ClosestNonChassisCollector collector(m_chassis, output);
    worldCastRay(*world, input, collector);
}

// The console first puts the phantom's overlap list in deterministic order; the
// PC phantom keeps its overlaps in world order already.
// @func 0x00A01738 hkpVehicleRayCastWheelCollide::buildRayCastCommands
int RayCastWheelCollide::buildRayCastCommands(const VehicleInstance& vehicle, const void* collisionFilter,
                                              RayCastCommand* commands, WorldRayCastOutput* outputs) const
{
    if (!m_phantom || m_phantom->Overlaps().empty())
        return 0;
    const int numWheels = vehicle.m_numWheels;
    for (int wheel = 0; wheel < numWheels; ++wheel) {
        const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[wheel];
        RayCastCommand& command = commands[wheel];
        command.from = info.hardPointWs;
        command.to = info.rayEndPointWs;
        command.filterInfo = m_wheelCollisionFilterInfo;
        command.collisionFilter = collisionFilter;
        command.targets = &m_phantom->Overlaps();
        command.result = &outputs[wheel];
        command.resultsCapacity = 1;
        command.numResultsOut = 0;
    }
    return numWheels;
}

// @func 0x00A013F0 hkpVehicleRayCastWheelCollide::collideWheels
void RayCastWheelCollide::collideWheels(float deltaTime, const VehicleInstance& vehicle,
                                        CollisionDetectionWheelOutput* outputs) const
{
    (void)deltaTime;
    for (int wheel = 0; wheel < vehicle.m_numWheels; ++wheel) {
        WorldRayCastOutput hit;
        castSingleWheel(vehicle, wheel, hit);
        if (hit.rootCollidable)
            getCollisionOutputFromCastResult(vehicle, wheel, hit, outputs[wheel]);
        else
            getCollisionOutputWithoutHit(vehicle, wheel, outputs[wheel]);
        // NOTE: the console then calls an empty per-wheel virtual hook (0x0075D4CC).
    }
}

// --- linear-cast wheels -------------------------------------------------------------

namespace {
// The suspension's closing speed and scale for a contact with normal `out.contactNormal`
// at `out.contactPosition` (shared by both wheel collides).
void setSuspensionContactSpeed(const VehicleInstance& vehicle, const ape::Vec3& down,
                               sly::physics::Body* ground, CollisionDetectionWheelOutput& out)
{
    const ape::Vec3& n = out.contactNormal;
    const float denominator = n.x * down.x + n.y * down.y + n.z * down.z;
    if (denominator >= -vehicle.m_normalClippingAngleCos) {
        out.suspensionClosingSpeed = 0.0f;
        out.suspensionScalingFactor = 1.0f / vehicle.m_normalClippingAngleCos;
        return;
    }
    const float inverse = -1.0f / denominator;
    out.suspensionScalingFactor = inverse;
    const ape::Vec3 chassisVelocity = vehicle.m_chassis ? pointVelocity(*vehicle.m_chassis, out.contactPosition)
                                                        : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    const ape::Vec3 groundVelocity = ground ? pointVelocity(*ground, out.contactPosition)
                                            : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    const float relative = n.x * (groundVelocity.x - chassisVelocity.x) + n.y * (groundVelocity.y - chassisVelocity.y) +
                           n.z * (groundVelocity.z - chassisVelocity.z);
    out.suspensionClosingSpeed = relative * inverse;
}

// The box swept by a wheel of `radius` whose centre runs from `from` to `to`.
ape::Aabb wheelSweepBox(const ape::Vec3& from, const ape::Vec3& to, float radius)
{
    ape::Aabb box;
    box.min = {std::min(from.x, to.x) - radius, std::min(from.y, to.y) - radius, std::min(from.z, to.z) - radius, 0.0f};
    box.max = {std::max(from.x, to.x) + radius, std::max(from.y, to.y) + radius, std::max(from.z, to.z) + radius, 0.0f};
    return box;
}
} // namespace

// @func 0x00A00980 hkpVehicleLinearCastWheelCollide::init
void LinearCastWheelCollide::init(const VehicleInstance& vehicle)
{
    m_chassis = vehicle.m_chassis;
    m_wheelStates.resize(size_t(vehicle.m_numWheels));
    for (int wheel = 0; wheel < vehicle.m_numWheels; ++wheel) {
        WheelState& state = m_wheelStates[size_t(wheel)];
        state.radius = size_t(wheel) < vehicle.m_wheelRadii.size() ? vehicle.m_wheelRadii[size_t(wheel)] : 0.0f;
        float width = 0.0f;
        if (vehicle.m_data && size_t(wheel) < vehicle.m_data->wheelParams.size())
            width = vehicle.m_data->wheelParams[size_t(wheel)].width;
        state.halfWidth = 0.5f * width;
        const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[size_t(wheel)];
        if (!state.phantom) {
            state.phantom = new sly::physics::Phantom(wheelSweepBox(info.hardPointWs, info.rayEndPointWs, state.radius));
            state.phantom->SetFilterInfo(m_wheelCollisionFilterInfo);
        }
    }
}

// @func 0x00A004C0 hkpVehicleLinearCastWheelCollide::updateBeforeCollisionDetection
void LinearCastWheelCollide::updateBeforeCollisionDetection(const VehicleInstance& vehicle)
{
    for (int wheel = 0; wheel < vehicle.m_numWheels && size_t(wheel) < m_wheelStates.size(); ++wheel) {
        const WheelState& state = m_wheelStates[size_t(wheel)];
        const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[size_t(wheel)];
        if (state.phantom)
            state.phantom->SetBox(wheelSweepBox(info.hardPointWs, info.rayEndPointWs, state.radius));
    }
}

// @func 0x009FF748 hkpVehicleLinearCastWheelCollide::buildCastCommands (NOTE: name guessed)
int LinearCastWheelCollide::buildCastCommands(int wheel, std::vector<CastCommand>& commands) const
{
    commands.clear();
    const WheelState& state = m_wheelStates[size_t(wheel)];
    if (!state.phantom)
        return 0;
    for (const sly::physics::WorldObject* object : state.phantom->Overlaps()) {
        if (object == m_chassis)
            continue;
        CastCommand command;
        command.target = object;
        commands.push_back(command);
    }
    return int(commands.size());
}

// @func 0x009FF638 hkpVehicleLinearCastWheelCollide::getClosestCastOutput (NOTE: name guessed)
const LinearCastWheelCollide::WheelCastResult*
LinearCastWheelCollide::getClosestCastOutput(int wheel, const std::vector<CastCommand>& commands) const
{
    (void)wheel;   // the console reads the wheel's command count; the vector carries it
    const WheelCastResult* closest = nullptr;
    for (const CastCommand& command : commands)
        if (command.result.hit && (!closest || command.result.fraction < closest->fraction))
            closest = &command.result;
    return closest;
}

// NOTE: the console keeps a transform per wheel state and zeroes the point's local z
// in it; the port takes that axis to be the wheel's spin axis through the hard point.
// @func 0x00A00420 hkpVehicleLinearCastWheelCollide::projectOntoWheelPlane (NOTE: name guessed)
void LinearCastWheelCollide::projectOntoWheelPlane(const VehicleInstance& vehicle, int wheel, ape::Vec3& point) const
{
    const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[size_t(wheel)];
    const ape::Vec3& axis = info.spinAxisWs;
    const float lenSq = axis.x * axis.x + axis.y * axis.y + axis.z * axis.z;
    if (lenSq <= 0.0f)
        return;
    const float d = ((point.x - info.hardPointWs.x) * axis.x + (point.y - info.hardPointWs.y) * axis.y +
                     (point.z - info.hardPointWs.z) * axis.z) / lenSq;
    point.x -= axis.x * d;
    point.y -= axis.y * d;
    point.z -= axis.z * d;
}

// @func 0x009FFE50 hkpVehicleLinearCastWheelCollide::clone
LinearCastWheelCollide* LinearCastWheelCollide::clone(const sly::physics::Body& chassis,
                                                      const std::vector<sly::physics::Phantom*>& phantoms) const
{
    auto* copy = new LinearCastWheelCollide();
    copy->m_wheelCollisionFilterInfo = m_wheelCollisionFilterInfo;
    copy->m_wheelStates.resize(m_wheelStates.size());
    for (size_t wheel = 0; wheel < m_wheelStates.size(); ++wheel) {
        WheelState& state = copy->m_wheelStates[wheel];
        state.radius = m_wheelStates[wheel].radius;
        state.halfWidth = m_wheelStates[wheel].halfWidth;
        if (wheel < phantoms.size() && phantoms[wheel]) {
            state.phantom = phantoms[wheel];
            state.phantom->AddReference();
        }
    }
    // The console also moves each phantom's reject-chassis overlap listener to the
    // copy; the port's sweeps skip the chassis themselves.
    copy->m_chassis = &chassis;
    return copy;
}

// The wheel is a cylinder of the wheel's radius and width around its spin axis; its
// centre moves from the hard point over the suspension length. One cast command per
// body the wheel's phantom overlaps; the closest hit wins.
// @func 0x009FFC70 hkpVehicleLinearCastWheelCollide::castSingleWheel
void LinearCastWheelCollide::castSingleWheel(const VehicleInstance& vehicle, int wheel, WheelCastResult& result) const
{
    result = WheelCastResult{};
    const WheelState& state = m_wheelStates[size_t(wheel)];
    const sly::physics::World* world = state.phantom ? state.phantom->GetWorld() : nullptr;
    if (!world || !vehicle.m_chassis)
        return;
    std::vector<CastCommand> commands;
    if (buildCastCommands(wheel, commands) == 0)
        return;

    const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[size_t(wheel)];
    const ape::Vec3& axis = info.spinAxisCs;
    const ape::Vec3 a{-axis.x * state.halfWidth, -axis.y * state.halfWidth, -axis.z * state.halfWidth, 0.0f};
    const ape::Vec3 b{axis.x * state.halfWidth, axis.y * state.halfWidth, axis.z * state.halfWidth, 0.0f};
    const sly::physics::Shape shape = sly::physics::Shape::MakeCylinder(a, b, state.radius);

    ape::Matrix34 frame = vehicle.m_chassis->Transform();
    frame.translation = info.hardPointWs;
    const float length = vehicle.m_suspensionLengths[size_t(wheel)];
    const ape::Vec3& down = info.suspensionDirectionWs;
    const ape::Vec3 to{info.hardPointWs.x + down.x * length, info.hardPointWs.y + down.y * length,
                       info.hardPointWs.z + down.z * length, 0.0f};

    std::vector<sly::physics::ShapeCastResult> hits;
    world->CastShapeAll(shape, frame, to, m_wheelCollisionFilterInfo, vehicle.m_chassis, hits);
    for (const sly::physics::ShapeCastResult& hit : hits) {   // nearest first
        sly::physics::Body* body = hit.object ? hit.object->AsBody() : nullptr;
        if (!body)
            continue;
        for (CastCommand& command : commands) {
            if (command.target != hit.object || command.result.hit)
                continue;
            command.result.hit = true;
            command.result.fraction = hit.fraction;
            command.result.position = hit.position;
            command.result.normal = hit.normal;
            command.result.body = body;
        }
    }
    if (const WheelCastResult* closest = getClosestCastOutput(wheel, commands))
        result = *closest;
}

// @func 0x009FFA50 hkpVehicleLinearCastWheelCollide::getCollisionOutputFromCastResult
void LinearCastWheelCollide::getCollisionOutputFromCastResult(const VehicleInstance& vehicle, int wheel,
                                                              const WheelCastResult& hit,
                                                              CollisionDetectionWheelOutput& out)
{
    const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[size_t(wheel)];
    const float length = vehicle.m_suspensionLengths[size_t(wheel)];
    out.contactPosition = {hit.position.x, hit.position.y, hit.position.z, out.contactPosition.pad};
    out.currentSuspensionLength = length * hit.fraction;
    out.contactNormal = {hit.normal.x, hit.normal.y, hit.normal.z, out.currentSuspensionLength};
    for (std::uint32_t& key : out.contactShapeKeys)
        key = 0xFFFFFFFFu;
    out.contactBody = hit.body;
    out.contactFriction = hit.body ? hit.body->Friction() : 0.0f;
    setSuspensionContactSpeed(vehicle, info.suspensionDirectionWs, hit.body, out);
}

// @func 0x009FF0FC hkpVehicleLinearCastWheelCollide::collideWheels
void LinearCastWheelCollide::collideWheels(float deltaTime, const VehicleInstance& vehicle,
                                           CollisionDetectionWheelOutput* outputs) const
{
    (void)deltaTime;
    for (int wheel = 0; wheel < vehicle.m_numWheels && size_t(wheel) < m_wheelStates.size(); ++wheel) {
        WheelCastResult hit;
        castSingleWheel(vehicle, wheel, hit);
        if (hit.hit)
            getCollisionOutputFromCastResult(vehicle, wheel, hit, outputs[wheel]);
        else
            getCollisionOutputWithoutHit(vehicle, wheel, outputs[wheel]);
    }
}

// --- wheel query batching -----------------------------------------------------------

// @func 0x009FF520 hkpVehicleLinearCastWheelCollide::getTotalNumCommands
int LinearCastWheelCollide::getTotalNumCommands() const
{
    int total = 0;
    for (int wheel = 0; wheel < int(m_wheelStates.size()); ++wheel)
        total += getNumCommands(wheel);
    return total;
}

// NOTE: the console first asks the phantom to sort its overlap list into a deterministic
// order; the port's overlap list is already kept in a stable order.
// @func 0x009FF5C8 hkpVehicleLinearCastWheelCollide::getNumCommands
int LinearCastWheelCollide::getNumCommands(int wheel) const
{
    return int(m_wheelStates[wheel].phantom->Overlaps().size());
}

namespace {
constexpr int kJobHeaderSize = 0x10;     // per job
constexpr int kPerWheelSize = 0x50;      // ray / cast command + output per wheel
constexpr int kPerCastCommandSize = 0x70;// shape cast command + collector per overlap
} // namespace

// Per job a header, per vehicle 16-byte aligned bookkeeping (one byte each), per wheel a
// ray command and its output.
// @func 0x009FCF60 hkpVehicleRayCastBatchingManager::getBufferSize
int RayCastBatchingManager::getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles)
{
    int numWheels = 0;
    for (const VehicleInstance* vehicle : vehicles)
        numWheels += vehicle->m_numWheels;
    const int vehicleBytes = (int(vehicles.size()) + 15) & ~15;
    return vehicleBytes + numWheels * kPerWheelSize + numJobs * kJobHeaderSize;
}

// Per job a header, per wheel its command block and per overlapping body one linear
// cast command with its collector.
// @func 0x009FBE48 hkpVehicleLinearCastBatchingManager::getBufferSize
int LinearCastBatchingManager::getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles)
{
    int numCommands = 0;
    int numWheels = 0;
    for (const VehicleInstance* vehicle : vehicles) {
        numCommands += static_cast<const LinearCastWheelCollide*>(vehicle->m_wheelCollide)->getTotalNumCommands();
        numWheels += vehicle->m_numWheels;
    }
    return numJobs * kJobHeaderSize + numCommands * kPerCastCommandSize + numWheels * kPerWheelSize;
}

} // namespace hk::vehicle

namespace hk::vehicle {

// @func 0x00A01948 hkpVehicleRayCastWheelCollide::getCollisionOutputWithoutHit
// @func 0x009FF9B8 hkpVehicleLinearCastWheelCollide::getCollisionOutputWithoutHit
void WheelCollide::getCollisionOutputWithoutHit(const VehicleInstance& vehicle, int wheel,
                                                CollisionDetectionWheelOutput& out)
{
    const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[wheel];
    const float length = vehicle.m_suspensionLengths[wheel];
    const ape::Vec3& down = info.suspensionDirectionWs;
    out.contactPosition = info.rayEndPointWs;
    out.contactNormal = {-down.x, -down.y, -down.z, length};
    out.contactFriction = 0.0f;
    out.contactBody = nullptr;
    out.currentSuspensionLength = length;
    out.suspensionClosingSpeed = 0.0f;
    out.suspensionScalingFactor = 1.0f;
}

} // namespace hk::vehicle

namespace hk::vehicle {

// @func 0x009EC858 hkpVehicleInstance::updateBeforeCollisionDetection
void VehicleInstance::updateBeforeCollisionDetection()
{
    const ape::Matrix34& chassis = m_chassis->Transform();
    for (int i = 0; i < m_numWheels; ++i) {
        WheelInfo& info = m_wheelsInfo[i];
        info.suspensionDirectionWs = m_suspensionDirectionsCs[i];
        ape::Matrix34RotateVectorInPlace(info.suspensionDirectionWs, chassis);
        ape::Matrix34TransformPoint(info.hardPointWs, m_hardpointsCs[i], chassis);
        const float reach = m_suspensionLengths[i] + m_wheelRadii[i];
        info.rayEndPointWs = {info.hardPointWs.x + info.suspensionDirectionWs.x * reach,
                              info.hardPointWs.y + info.suspensionDirectionWs.y * reach,
                              info.hardPointWs.z + info.suspensionDirectionWs.z * reach, 0.0f};
    }
    m_wheelCollide->updateBeforeCollisionDetection(*this);
}

// @func 0x009EDD60 hkpVehicleInstance::init
void VehicleInstance::init()
{
    // NOTE: the console first runs hkpVehicleData::init on data that is not yet
    // initialised; the port's VehicleData is filled in complete by its owner.

    // Chassis inertia: each unit factor applies along its chassis axis (yaw, roll,
    // pitch rows of the chassis orientation), as a diagonal body-space tensor.
    const float factors[3] = {m_data->chassisUnitInertiaYaw, m_data->chassisUnitInertiaRoll,
                              m_data->chassisUnitInertiaPitch};
    float diag[3] = {};
    for (int row = 0; row < 3; ++row)
        for (int axis = 0; axis < 3; ++axis)
            diag[axis] += std::fabs(m_data->chassisOrientation[row][axis]) * factors[row];
    const float mass = m_chassis->Mass();
    ape::Matrix34 inertia{};
    inertia.xAxis.x = diag[0] * mass;
    inertia.yAxis.y = diag[1] * mass;
    inertia.zAxis.z = diag[2] * mass;
    m_chassis->SetMass(mass);
    m_chassis->SetInertiaLocal(inertia);

    // Wheels: no contact, nothing fixed, no steering.
    m_numWheels = m_data->numWheels;
    m_wheelsInfo.assign(m_numWheels, WheelInfo{});
    m_isFixed.assign(m_numWheels, false);
    m_wheelsSteeringAngle.assign(m_numWheels, 0.0f);

    // Drivetrain at rest in neutral.
    m_wheelsTimeSinceMaxPedalInput = 0.0f;
    m_mainSteeringAngle = 0.0f;
    m_mainSteeringAngleAssumingNoReduction = 0.0f;
    m_torque = 0.0f;
    m_rpm = 0.0f;
    m_clutchDelayCountdown = 0.0f;
    m_isReversing = false;
    m_currentGear = 0;
    m_delayed = false;

    m_wheelCollide->init(*this);
    m_wheelCollide->m_alreadyUsed = true;
}

// @func 0x009EC7E4 hkpVehicleInstance::handleFixedGroundAccum
void VehicleInstance::handleFixedGroundAccum(const sly::physics::Body* ground, VelocityAccumulator& accum) const
{
    (void)ground;
    accum.type = 1;   // HK_RIGID_BODY
    accum.context = 0;
    accum.deactivationClass = 0;
    accum.linearVelocity = {};
    accum.angularVelocity = {};
    accum.invMasses = {};
    accum.coreFromWorld.xAxis = {1.0f, 0.0f, 0.0f, 0.0f};
    accum.coreFromWorld.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};
    accum.coreFromWorld.zAxis = {0.0f, 0.0f, 1.0f, 0.0f};
    accum.centerOfMassInWorld = {};
}

// @func 0x009ED460 hkpVehicleInstance::clone
VehicleInstance* VehicleInstance::clone(sly::physics::Body* newChassis,
                                        const std::vector<sly::physics::Phantom*>& newPhantoms) const
{
    auto* copy = new VehicleInstance();
    copy->m_chassis = newChassis;
    copy->m_data = m_data;
    copy->m_numWheels = m_numWheels;
    copy->m_suspensionLengths = m_suspensionLengths;
    copy->m_wheelRadii = m_wheelRadii;
    copy->m_hardpointsCs = m_hardpointsCs;
    copy->m_suspensionDirectionsCs = m_suspensionDirectionsCs;
    copy->m_normalClippingAngleCos = m_normalClippingAngleCos;
    copy->m_wheelsInfo = m_wheelsInfo;
    copy->m_isFixed = m_isFixed;
    copy->m_wheelsTimeSinceMaxPedalInput = m_wheelsTimeSinceMaxPedalInput;
    copy->m_torque = m_torque;
    copy->m_rpm = m_rpm;
    copy->m_mainSteeringAngle = m_mainSteeringAngle;
    copy->m_mainSteeringAngleAssumingNoReduction = m_mainSteeringAngleAssumingNoReduction;
    copy->m_wheelsSteeringAngle = m_wheelsSteeringAngle;
    copy->m_isReversing = m_isReversing;
    copy->m_currentGear = m_currentGear;
    copy->m_delayed = m_delayed;
    copy->m_clutchDelayCountdown = m_clutchDelayCountdown;
    if (m_wheelCollide && newChassis) {
        copy->m_wheelCollide = m_wheelCollide->clone(*newChassis, newPhantoms);
        if (copy->m_wheelCollide)
            copy->m_wheelCollide->m_alreadyUsed = true;
    }
    return copy;
}

} // namespace hk::vehicle

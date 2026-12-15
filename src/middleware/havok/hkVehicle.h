// The default components of Havok's ray-cast vehicle (hkpVehicleDefault* and the analog
// driver input). Each component turns the vehicle's state plus the previous component's
// output into its own output once per step; the vehicle instance strings them together.
// Only the state the components read is modelled here.
#pragma once

#include "middleware/havok/hkReferencedObject.h"

#include <cstdint>
#include <vector>

namespace sly::physics {
class World;
class Body;
class Phantom;
} // namespace sly::physics

namespace hk::vehicle {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

// The parts of hkpVehicleInstance (and its chassis) the components read.
struct VehicleState {
    struct Wheel {
        float spinVelocity = 0.0f;   // rad/s
        float radius = 0.0f;         // hkpVehicleData::WheelComponentParams
        float mass = 0.0f;
    };
    std::vector<Wheel> wheels;
    bool tryingToReverse = false;    // the driver input's last decision
    float engineTorque = 0.0f;       // the engine's last output
    Vec3 chassisLinearVelocity;      // world space
    Vec3 chassisForward;             // world-space forward axis of the chassis
};

// hkpVehicleDriverInput::FilteredDriverInputOutput
struct FilteredDriverInput {
    float acceleratorPedalInput = 0.0f;
    float brakePedalInput = 0.0f;
    float steeringWheelInput = 0.0f;
    bool handbrakeOn = false;
    bool tryingToReverse = false;
};

// hkpVehicleDriverInputAnalogStatus: a joystick-like device state.
class DriverInputAnalogStatus : public ReferencedObject {
public:
    float positionX = 0.0f;   // steering, -1..1
    float positionY = 0.0f;   // accelerator (+) / brake (-)
    bool handbrakeButtonPressed = false;
    bool reverseButtonPressed = false;

    DriverInputAnalogStatus* clone() const;
};

// hkpVehicleDefaultAnalogDriverInput: maps the analog status onto pedal and wheel
// inputs, with a dead zone and a two-slope steering response.
class DefaultAnalogDriverInput : public ReferencedObject {
public:
    DefaultAnalogDriverInput();

    float calcSteeringInput(const DriverInputAnalogStatus& status) const;
    float calcAcceleratorInput(const VehicleState& vehicle, const DriverInputAnalogStatus& status) const;
    float calcBrakeInput(const VehicleState& vehicle, const DriverInputAnalogStatus& status) const;

    float m_slopeChangePointX = 0.0f;
    float m_initialSlope = 0.0f;
    float m_deadZone = 0.0f;
    bool m_autoReverse = false;
};

// hkpVehicleEngine::EngineOutput
struct EngineOutput {
    float torque = 0.0f;
    float rpm = 0.0f;
};

// hkpVehicleTransmission::TransmissionOutput
struct TransmissionOutput {
    float transmissionRPM = 0.0f;
    float mainTransmittedTorque = 0.0f;
    std::vector<float> wheelsTransmittedTorque;
    bool isReversing = false;
    std::int8_t currentGear = 0;
    bool delayed = false;
    float clutchDelayCountdown = 0.0f;
};

// hkpVehicleDefaultEngine: torque and internal resistance as quadratic / linear curves
// around the optimal rpm, with clutch slip below the minimum rpm.
class DefaultEngine : public ReferencedObject {
public:
    DefaultEngine();
    void calcEngineInfo(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                        const TransmissionOutput& transmission, EngineOutput& out) const;

    float m_minRPM;
    float m_optRPM;
    float m_maxRPM;
    float m_maxTorque;
    float m_torqueFactorAtMinRPM;
    float m_torqueFactorAtMaxRPM;
    float m_resistanceFactorAtMinRPM;
    float m_resistanceFactorAtOptRPM;
    float m_resistanceFactorAtMaxRPM;
    float m_clutchSlipRPM;
};

// hkpVehicleDefaultTransmission: a gearbox with automatic up/down shifting and a clutch
// delay while changing gear.
class DefaultTransmission : public ReferencedObject {
public:
    DefaultTransmission();
    virtual ~DefaultTransmission() = default;

    void calcTransmission(float deltaTime, const VehicleState& vehicle, TransmissionOutput& out) const;
    virtual float calcMainTransmittedTorque(const VehicleState& vehicle, const TransmissionOutput& out) const;
    virtual float calcTransmissionRPM(const VehicleState& vehicle, const TransmissionOutput& out) const;
    virtual bool calcIsReversing(const VehicleState& vehicle, const TransmissionOutput& out) const;
    virtual void updateCurrentGear(float deltaTime, const VehicleState& vehicle, TransmissionOutput& out) const;
    virtual float getCurrentRatio(const TransmissionOutput& out) const;

    float m_downshiftRPM = 0.0f;
    float m_upshiftRPM = 0.0f;
    float m_primaryTransmissionRatio = 0.0f;
    float m_clutchDelayTime = 0.0f;
    float m_reverseGearRatio = 0.0f;
    std::vector<float> m_gearsRatio;
    std::vector<float> m_wheelsTorqueRatio;
};

// hkpVehicleSteering::SteeringAnglesOutput
struct SteeringOutput {
    float mainSteeringAngle = 0.0f;
    float mainSteeringAngleAssumingNoReduction = 0.0f;
    std::vector<float> wheelsSteeringAngle;
};

// hkpVehicleDefaultSteering: the steering wheel input scaled to the maximum angle,
// reduced quadratically above a speed, applied to the wheels that steer.
class DefaultSteering : public ReferencedObject {
public:
    DefaultSteering();
    virtual ~DefaultSteering() = default;

    void calcSteering(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                      SteeringOutput& out) const;
    virtual void calcMainSteeringAngle(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                                       SteeringOutput& out) const;

    float m_maxSteeringAngle = 0.0f;
    float m_maxSpeedFullSteeringAngle = 0.0f;
    std::vector<bool> m_doesWheelSteer;
};

// hkpVehicleDefaultVelocityDamper: spin damping of the chassis.
class DefaultVelocityDamper : public ReferencedObject {
public:
    DefaultVelocityDamper();

    float m_normalSpinDamping = 0.0f;
    float m_collisionSpinDamping = 0.0f;
    float m_collisionThreshold = 1.0f;
};

// hkpVehicleDefaultAerodynamics
class DefaultAerodynamics : public ReferencedObject {
public:
    DefaultAerodynamics();

    float m_airDensity = 0.0f;
    float m_frontalArea = 0.0f;
    float m_dragCoefficient = 0.0f;
    float m_liftCoefficient = 0.0f;
    Vec3 m_extraGravity;
};

// hkpVehicleDefaultBrake
class DefaultBrake : public ReferencedObject {
public:
    struct WheelBrakingProperties {
        float maxBreakingTorque = 0.0f;
        float minPedalInputToBlock = 0.0f;
        bool isConnectedToHandbrake = false;
    };
    // hkpVehicleBrake::WheelBreakingOutput
    struct BrakingOutput {
        std::vector<float> wheelBrakingTorque;
        std::vector<bool> isFixed;
        float wheelsCurrentlyBlockedTime = 0.0f;
    };

    DefaultBrake();
    void calcBreakingInfo(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                          BrakingOutput& out) const;

    std::vector<WheelBrakingProperties> m_wheelBrakingProperties;
    float m_wheelsMinTimeToBlock = 0.0f;
};

// hkpVehicleWheelCollide: how the wheels find the ground. It owns world objects of its
// own (the ray-cast version one AABB phantom around all wheels) that follow the vehicle
// into and out of the world.
class WheelCollide : public ReferencedObject {
public:
    // hkpVehicleWheelCollide::WheelCollideType
    enum class Type : std::uint8_t { Invalid = 0, RayCast = 1, LinearCast = 2 };

    virtual ~WheelCollide() = default;
    virtual void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut) = 0;
    virtual void addToWorld(sly::physics::World* world) = 0;
    virtual void removeFromWorld() = 0;
};

class RayCastWheelCollide : public WheelCollide {
public:
    RayCastWheelCollide();
    void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut) override;
    void addToWorld(sly::physics::World* world) override;
    void removeFromWorld() override;

    bool m_alreadyUsed = false;
    Type m_type = Type::RayCast;
    std::uint32_t m_wheelCollisionFilterInfo = 0;
    sly::physics::Phantom* m_phantom = nullptr;
    // The embedded hkpRejectChassisListener keeps the wheel rays off the chassis; the
    // port's ray queries skip the chassis body directly.
};

// hkpVehicleInstance as a world action: the chassis body plus the wheel collision.
class VehicleInstance : public ReferencedObject {
public:
    void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut);
    void addToWorld(sly::physics::World* world);
    void removeFromWorld();

    sly::physics::Body* m_chassis = nullptr;
    WheelCollide* m_wheelCollide = nullptr;
};

} // namespace hk::vehicle

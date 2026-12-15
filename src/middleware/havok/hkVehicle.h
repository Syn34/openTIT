// The default components of Havok's ray-cast vehicle (hkpVehicleDefault* and the analog
// driver input). Each component turns the vehicle's state plus the previous component's
// output into its own output once per step; the vehicle instance strings them together.
// Only the state the components read is modelled here.
#pragma once

#include "middleware/havok/hkReferencedObject.h"

#include <cstdint>

#include "ape/math/ApeBounds.h"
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
    // With auto-reverse, pulling back on the stick reverses once the vehicle is slow
    // (below 5 km/h) or already rolling backwards; a reversing vehicle keeps reversing
    // until it is fast again or the stick is released. Without it, the reverse button decides.
    bool calcTryingToReverse(const VehicleState& vehicle, const DriverInputAnalogStatus& status) const;
    // hkpVehicleDriverInput::calcDriverInput: all filtered inputs for this step.
    void calcDriverInput(float deltaTime, const VehicleState& vehicle, const DriverInputAnalogStatus& status,
                         FilteredDriverInput& out) const;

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

    // The primary ratio that makes the vehicle reach `vehicleTopSpeed` (mph) in its top
    // gear (`topGearRatio`) with the engine at `maxEngineRpm` and wheels of `wheelRadius`.
    static float calculatePrimaryTransmissionRatio(float vehicleTopSpeed, float wheelRadius, float maxEngineRpm,
                                                   float topGearRatio);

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
class VehicleInstance;
} // namespace hk::vehicle
namespace hk { struct WorldRayCastOutput; }
namespace hk::vehicle {

// hkpVehicleWheelCollide::CollisionDetectionWheelOutput: what one wheel found below it.
struct CollisionDetectionWheelOutput {
    ape::Vec3 contactPosition{};          // +0x00
    ape::Vec3 contactNormal{};            // +0x10 (w: distance along the suspension)
    float contactFriction = 0.0f;         // +0x20
    sly::physics::Body* contactBody = nullptr;   // +0x24
    std::uint32_t contactShapeKeys[8] = {0xFFFFFFFFu};   // +0x28 key path of the hit shape
    float currentSuspensionLength = 0.0f; // +0x48
    float suspensionClosingSpeed = 0.0f;  // +0x4C
    float suspensionScalingFactor = 1.0f; // +0x50
};

class WheelCollide : public ReferencedObject {
public:
    // hkpVehicleWheelCollide::WheelCollideType
    enum class Type : std::uint8_t { Invalid = 0, RayCast = 1, LinearCast = 2 };

    // The output of a wheel that touches nothing: fully extended, the contact at the
    // end of its ray facing back up the suspension, no body, no friction.
    static void getCollisionOutputWithoutHit(const VehicleInstance& vehicle, int wheel,
                                             CollisionDetectionWheelOutput& out);

    virtual ~WheelCollide() = default;
    virtual void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut) = 0;
    virtual void addToWorld(sly::physics::World* world) = 0;
    virtual void removeFromWorld() = 0;
};

class RayCastWheelCollide : public WheelCollide {
public:
    RayCastWheelCollide();
    // Drops the wheels' phantom (the console first detaches the reject-chassis
    // overlap listener from it).
    ~RayCastWheelCollide() override;
    static void destroyAndFree(RayCastWheelCollide* collide);
    // The box around every wheel's ray (hard point to ray end), world space.
    void calcWheelsAabb(const VehicleInstance& vehicle, ape::Aabb& aabbOut) const;
    // Fits the phantom around the wheel rays before collision detection.
    void updateBeforeCollisionDetection(const VehicleInstance& vehicle);
    // The wheel output for a ray that hit: contact point and normal, the length the
    // suspension is squeezed to, the hit body's friction and how fast the chassis
    // closes on the ground along the suspension.
    static void getCollisionOutputFromCastResult(const VehicleInstance& vehicle, int wheel,
                                                 const WorldRayCastOutput& hit,
                                                 CollisionDetectionWheelOutput& out);
    // Builds the phantom around the vehicle's wheel rays (with the wheel filter word)
    // and remembers the chassis the rays must ignore.
    void init(const VehicleInstance& vehicle);
    // One wheel's ray from its hard point to its ray end, against everything but the
    // chassis that the wheel filter word lets through; closest hit.
    void castSingleWheel(const VehicleInstance& vehicle, int wheel, WorldRayCastOutput& output) const;
    // Every wheel cast, turned into its collision output (`outputs` has one per wheel).
    void collideWheels(float deltaTime, const VehicleInstance& vehicle, CollisionDetectionWheelOutput* outputs) const;
    void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut) override;
    void addToWorld(sly::physics::World* world) override;
    void removeFromWorld() override;

    bool m_alreadyUsed = false;
    Type m_type = Type::RayCast;
    std::uint32_t m_wheelCollisionFilterInfo = 0;
    sly::physics::Phantom* m_phantom = nullptr;
    const sly::physics::Body* m_chassis = nullptr;   // the reject-chassis listener's chassis
    // The embedded hkpRejectChassisListener keeps the wheel rays off the chassis; the
    // port's ray queries skip the chassis body directly.
};

// hkpVehicleLinearCastWheelCollide: each wheel is swept as a shape phantom.
class LinearCastWheelCollide : public WheelCollide {
public:
    struct WheelState {
        sly::physics::Phantom* phantom = nullptr;
    };
    LinearCastWheelCollide() = default;
    // Drops every wheel's phantom.
    ~LinearCastWheelCollide() override;
    static void destroyAndFree(LinearCastWheelCollide* collide);
    void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut) override;
    void addToWorld(sly::physics::World* world) override;
    void removeFromWorld() override;
    // Every wheel phantom uses the new filter word.
    void setCollisionFilterInfo(std::uint32_t filterInfo);
    // Cast commands a step needs: one per body overlapping each wheel's phantom.
    int getTotalNumCommands() const;
    int getNumCommands(int wheel) const;

    std::uint32_t m_wheelCollisionFilterInfo = 0;
    std::vector<WheelState> m_wheelStates;
};

// hkpVehicleData: the vehicle's static set-up (filled in by the game, then init()ed).
class VehicleData : public ReferencedObject {
public:
    // Havok's defaults: no wheels, zero gravity and chassis orientation, only yaw
    // torque applied, unit chassis inertia factors.
    VehicleData();

    float gravity[4] = {};                       // +0x10
    std::int8_t numWheels = 0;                   // +0x20
    float chassisOrientation[3][4] = {};         // +0x30
    float torqueRollFactor = 0.0f;               // +0x60
    float torquePitchFactor = 0.0f;              // +0x64
    float torqueYawFactor = 1.0f;                // +0x68
    float extraTorqueFactor = 0.0f;              // +0x6C
    float maxVelocityForPositionalFriction = 10.0f;   // +0x70
    float chassisUnitInertiaYaw = 1.0f;          // +0x74
    float chassisUnitInertiaRoll = 1.0f;         // +0x78
    float chassisUnitInertiaPitch = 1.0f;        // +0x7C
    float frictionEqualizer = 0.0f;              // +0x80
    float normalClippingAngleCos = 0.1f;         // +0x84
    float maxFrictionSolverMassRatio = 30.0f;    // +0x88
    std::vector<float> wheelRadii;               // +0x8C (wheel params, radius only)
    std::vector<std::int8_t> numWheelsPerAxle;   // +0x98
    float chassisFrictionInertiaInvDiag[4] = {}; // +0x180
    bool alreadyInitialised = false;             // +0x190
};

// hkpVehicleInstance as a world action: the chassis body plus the wheel collision.
class VehicleInstance : public ReferencedObject {
public:
    // Speed of the chassis in km/h and in miles per hour.
    float calcKMPH() const;
    float calcMPH() const;

    void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut);
    void addToWorld(sly::physics::World* world);
    void removeFromWorld();

    sly::physics::Body* m_chassis = nullptr;
    WheelCollide* m_wheelCollide = nullptr;
    int m_numWheels = 0;   // console: m_data->m_numWheels

    // hkpVehicleInstance::WheelInfo: the world-space ends of each wheel's suspension ray.
    struct WheelInfo {
        ape::Vec3 hardPointWs;
        ape::Vec3 rayEndPointWs;
        ape::Vec3 suspensionDirectionWs;
    };
    // The suspension's rest length per wheel (console: m_suspension->m_wheelParams[i].m_length).
    std::vector<float> m_suspensionLengths;
    // Wheel radius per wheel (console: m_data->m_wheelParams[i].m_radius).
    std::vector<float> m_wheelRadii;
    // Cosine of the steepest contact normal the suspension still takes fully
    // (console: m_data->m_normalClippingAngleCos).
    float m_normalClippingAngleCos = 0.1f;
    std::vector<WheelInfo> m_wheelsInfo;
};

// The multithreaded vehicle managers batch the wheel queries of all vehicles into one
// job buffer; getBufferSize is the bytes that buffer needs for `numJobs` jobs.
struct RayCastBatchingManager {
    static int getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles);
};
struct LinearCastBatchingManager {
    static int getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles);
};

// hkpVehicleManager: the vehicles stepped together. The manager holds a reference on
// each registered vehicle.
class VehicleManager : public ReferencedObject {
public:
    VehicleManager() = default;
    VehicleManager(const VehicleManager&) = delete;
    VehicleManager& operator=(const VehicleManager&) = delete;
    virtual ~VehicleManager();
    // Deleting destructor: destroys and returns the object's bytes to the heap.
    static void destroyAndFree(VehicleManager* manager);

    virtual void addVehicle(VehicleInstance* vehicle);
    // Unregisters the vehicle (the last one takes its slot) and drops the reference.
    virtual void removeVehicle(VehicleInstance* vehicle);

    std::vector<VehicleInstance*> m_registeredVehicles;   // +0x08
};

// hkpMultithreadedVehicleManager: also keeps the wheel count of all its vehicles, which
// sizes the batched wheel-query jobs.
class MultithreadedVehicleManager : public VehicleManager {
public:
    void addVehicle(VehicleInstance* vehicle) override;
    void removeVehicle(VehicleInstance* vehicle) override;

    std::uint16_t m_totalNumWheels = 0;   // +0x14
};

} // namespace hk::vehicle

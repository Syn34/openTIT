// The default components of Havok's ray-cast vehicle (hkpVehicleDefault* and the analog
// driver input). Each component turns the vehicle's state plus the previous component's
// output into its own output once per step; the vehicle instance strings them together.
// Only the state the components read is modelled here.
#pragma once

#include "middleware/havok/hkReferencedObject.h"

#include <cstdint>

#include "ape/math/ApeBounds.h"
#include "middleware/havok/hkVehicleFriction.h"
#include <vector>

namespace sly::physics {
class World;
class Body;
class Phantom;
class WorldObject;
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
    float positionY = 0.0f;   // accelerator (-) / brake (+)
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
    virtual void calcDriverInput(float deltaTime, const VehicleState& vehicle, const DriverInputAnalogStatus& status,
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

    virtual void calcSteering(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                              SteeringOutput& out) const;
    virtual void calcMainSteeringAngle(float deltaTime, const VehicleState& vehicle, const FilteredDriverInput& input,
                                       SteeringOutput& out) const;

    float m_maxSteeringAngle = 0.0f;
    float m_maxSpeedFullSteeringAngle = 0.0f;
    std::vector<bool> m_doesWheelSteer;
};

class VehicleInstance;

// hkpVehicleDefaultVelocityDamper: spin damping of the chassis.
class DefaultVelocityDamper : public ReferencedObject {
public:
    DefaultVelocityDamper();
    // Damps the chassis spin over `deltaTime`: by the collision rate while it spins
    // faster than the threshold, by the normal rate otherwise (wakes the chassis).
    void applyVelocityDamping(float deltaTime, VehicleInstance& vehicle) const;

    float m_normalSpinDamping = 0.0f;
    float m_collisionSpinDamping = 0.0f;
    float m_collisionThreshold = 1.0f;
};

class VehicleInstance;

// hkpVehicleAerodynamics::AerodynamicsDragOutput (world space).
struct AerodynamicsDragOutput {
    ape::Vec3 aerodynamicsForce{};
    ape::Vec3 aerodynamicsTorque{};
};

// hkpVehicleDefaultAerodynamics
class DefaultAerodynamics : public ReferencedObject {
public:
    DefaultAerodynamics();
    // Drag along the chassis forward axis and lift along its up axis for the current
    // forward speed, plus the extra gravity on the chassis mass; no torque.
    void calcAerodynamics(float deltaTime, const VehicleInstance& vehicle, AerodynamicsDragOutput& out) const;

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
    // Gets ready for this step's wheel queries (the wheel rays are already in world space).
    virtual void updateBeforeCollisionDetection(const VehicleInstance& vehicle) { (void)vehicle; }
    // Sets the collide up for `vehicle` (called once, from VehicleInstance::init).
    virtual void init(const VehicleInstance& vehicle) { (void)vehicle; }
    // A collide for a copy of the vehicle driving `chassis`, sharing `phantoms`.
    // NOTE: only the ray-cast collide is ported; others give none.
    // Finds the ground under every wheel (`outputs` has one per wheel).
    virtual void collideWheels(float deltaTime, const VehicleInstance& vehicle,
                               CollisionDetectionWheelOutput* outputs) const
    {
        (void)deltaTime;
        (void)vehicle;
        (void)outputs;
    }
    virtual WheelCollide* clone(const sly::physics::Body& chassis,
                                const std::vector<sly::physics::Phantom*>& phantoms) const
    {
        (void)chassis;
        (void)phantoms;
        return nullptr;
    }

    bool m_alreadyUsed = false;   // +0x08 set once a vehicle has initialised the collide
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
    void updateBeforeCollisionDetection(const VehicleInstance& vehicle) override;
    // The wheel output for a ray that hit: contact point and normal, the length the
    // suspension is squeezed to, the hit body's friction and how fast the chassis
    // closes on the ground along the suspension.
    static void getCollisionOutputFromCastResult(const VehicleInstance& vehicle, int wheel,
                                                 const WorldRayCastOutput& hit,
                                                 CollisionDetectionWheelOutput& out);
    // Builds the phantom around the vehicle's wheel rays (with the wheel filter word)
    // and remembers the chassis the rays must ignore.
    void init(const VehicleInstance& vehicle) override;
    // One wheel's ray from its hard point to its ray end, against everything but the
    // chassis that the wheel filter word lets through; closest hit.
    void castSingleWheel(const VehicleInstance& vehicle, int wheel, WorldRayCastOutput& output) const;
    // Every wheel cast, turned into its collision output (`outputs` has one per wheel).
    void collideWheels(float deltaTime, const VehicleInstance& vehicle,
                       CollisionDetectionWheelOutput* outputs) const override;
    void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut) override;
    void addToWorld(sly::physics::World* world) override;
    void removeFromWorld() override;
    // One wheel ray of the multithreaded vehicle job (hkpShapeRayCastCommand): the
    // ray, the wheel filter word, the bodies it is cast against (the phantom's
    // overlaps) and where its single closest result goes.
    struct RayCastCommand {
        ape::Vec3 from{};
        ape::Vec3 to{};
        std::uint32_t filterInfo = 0;
        const void* collisionFilter = nullptr;   // the world's filter, when one is used
        const std::vector<sly::physics::WorldObject*>* targets = nullptr;
        WorldRayCastOutput* result = nullptr;
        int resultsCapacity = 1;
        int numResultsOut = 0;
        const sly::physics::Body* ignored = nullptr;   // the chassis (on the console never a target)
    };
    // Casts one command's ray in `world`.
    static void runRayCastCommand(const sly::physics::World& world, RayCastCommand& command);
    // Fills one command per wheel into `commands` (outputs[i] receives wheel i's
    // hit). Returns the number of commands, 0 when the phantom overlaps nothing.
    int buildRayCastCommands(const VehicleInstance& vehicle, const void* collisionFilter,
                             RayCastCommand* commands, WorldRayCastOutput* outputs) const;
    // A collide for a copy of the vehicle: it shares the phantom given (the first of
    // `phantoms`, as getPhantoms lists them), keeps this one's filter word and ignores
    // the new chassis.
    RayCastWheelCollide* clone(const sly::physics::Body& chassis,
                               const std::vector<sly::physics::Phantom*>& phantoms) const override;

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
        sly::physics::Phantom* phantom = nullptr;   // box around the wheel's sweep
        float radius = 0.0f;      // the swept wheel: a cylinder along the spin axis
        float halfWidth = 0.0f;
    };
    // One wheel's sweep result (the closest hit of the console's linear cast output).
    struct WheelCastResult {
        bool hit = false;
        float fraction = 1.0f;    // along the suspension
        ape::Vec3 position{};
        ape::Vec3 normal{};
        sly::physics::Body* body = nullptr;
    };
    LinearCastWheelCollide() = default;
    // Builds every wheel's cylinder and overlap phantom (with the wheel filter word)
    // and remembers the chassis the sweeps must ignore.
    void init(const VehicleInstance& vehicle) override;
    // Fits each wheel's phantom around the wheel's sweep from hard point to ray end.
    void updateBeforeCollisionDetection(const VehicleInstance& vehicle) override;
    // One linear cast command: the wheel swept against one body its phantom overlaps.
    struct CastCommand {
        const sly::physics::WorldObject* target = nullptr;
        WheelCastResult result;   // hit == false when the sweep misses the target
    };
    // One command per body overlapping the wheel's phantom (the chassis excluded);
    // returns how many were written.
    int buildCastCommands(int wheel, std::vector<CastCommand>& commands) const;
    // The command whose sweep hit closest, or null when none hit.
    const WheelCastResult* getClosestCastOutput(int wheel, const std::vector<CastCommand>& commands) const;
    // Moves `point` onto the plane through the wheel's centre across its spin axis.
    void projectOntoWheelPlane(const VehicleInstance& vehicle, int wheel, ape::Vec3& point) const;
    // A collide for a copy of the vehicle: wheel i uses phantoms[i] (as getPhantoms
    // lists them), the wheel shapes and filter word are kept, the new chassis ignored.
    LinearCastWheelCollide* clone(const sly::physics::Body& chassis,
                                  const std::vector<sly::physics::Phantom*>& phantoms) const override;
    // Sweeps wheel `wheel` down its suspension against what its phantom overlaps.
    void castSingleWheel(const VehicleInstance& vehicle, int wheel, WheelCastResult& result) const;
    // The wheel output for a sweep that hit.
    static void getCollisionOutputFromCastResult(const VehicleInstance& vehicle, int wheel,
                                                 const WheelCastResult& hit, CollisionDetectionWheelOutput& out);
    void collideWheels(float deltaTime, const VehicleInstance& vehicle,
                       CollisionDetectionWheelOutput* outputs) const override;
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
    const sly::physics::Body* m_chassis = nullptr;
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
    std::vector<float> wheelRadii;               // +0x8C (wheel params: radius)
    std::vector<float> wheelWidths;              // +0x8C (wheel params: width)
    std::vector<std::int8_t> numWheelsPerAxle;   // +0x98
    float chassisFrictionInertiaInvDiag[4] = {}; // +0x180
    bool alreadyInitialised = false;             // +0x190

    // hkpVehicleData::WheelComponentParams (0x28 bytes on the console, at +0x8C).
    struct WheelComponentParams {
        float radius = 0.0f;
        float mass = 0.0f;
        float width = 0.0f;
        float friction = 0.0f;
        float viscosityFriction = 0.0f;
        float maxFriction = 0.0f;
        float slipAngle = 0.0f;
        float forceFeedbackMultiplier = 0.0f;
        float maxContactBodyAcceleration = 0.0f;
        std::int8_t axle = 0;   // +0x24
    };
    std::vector<WheelComponentParams> wheelParams;
    // The friction solver's set-up, built by init() (console +0xA4).
    FrictionDescription frictionDescription;

    // hkpVehicleSuspension::SuspensionWheelParameters: where a wheel's suspension sits.
    struct SuspensionWheelParameters {
        ape::Vec3 hardpointChassisSpace{};
        ape::Vec3 directionChassisSpace{};
        float length = 0.0f;
    };

    // Completes the set-up once the wheels are known: counts the wheels of every axle,
    // derives the chassis's friction inertia from the torque factors and the unit
    // inertias, and builds the friction description (one wheel per axle stands for the
    // axle: its suspension end point and radius; the axle's angular inertia sums
    // mass x radius over its wheels).
    void init(const std::vector<SuspensionWheelParameters>& suspensionWheelParams, const sly::physics::Body& chassis);
};

// hkpVehicleJobResults: the velocities a vehicle step computed, applied afterwards.
struct VehicleJobResults {
    ape::Vec3 chassisLinearVel{};                 // +0x00
    ape::Vec3 chassisAngularVel{};                // +0x10
    ape::Vec3 groundBodyLinearVel[2]{};           // +0x20
    ape::Vec3 groundBodyAngularVel[2]{};          // +0x40
    sly::physics::Body* groundBodyPtr[2] = {};    // +0x60 grounds whose velocity changes
    std::vector<ape::Vec3> groundBodyImpulses;    // +0x70 per wheel, at its hard point
};

class DefaultAnalogDriverInput;
class DriverInputAnalogStatus;
class DefaultSteering;
class DefaultEngine;
class DefaultTransmission;
class DefaultBrake;
class DefaultSuspension;
class DefaultAerodynamics;
class DefaultVelocityDamper;

// hkpVehicleInstance as a world action: the chassis body plus the wheel collision.
class VehicleInstance : public ReferencedObject {
public:
    VehicleInstance() = default;
    // hkpVehicleInstance(chassis): a vehicle on `chassis` with no set-up or components
    // yet, every state zeroed and no wheels (init() fills them in).
    explicit VehicleInstance(sly::physics::Body* chassis);
    // The console releases the chassis, the wheel collide and every component here;
    // the port instance holds no references on them (see clone), so only its own
    // per-wheel arrays go.
    ~VehicleInstance() override;

    // Speed of the chassis in km/h and in miles per hour.
    float calcKMPH() const;
    float calcMPH() const;

    void getPhantoms(std::vector<sly::physics::Phantom*>& phantomsOut);
    void addToWorld(sly::physics::World* world);
    void removeFromWorld();

    // Puts every wheel's suspension ray into world space for this step (hard point,
    // direction and ray end, which lies suspension length + wheel radius down the
    // suspension), then lets the wheel collide prepare its queries.
    void updateBeforeCollisionDetection();

    // Gets the vehicle ready to drive: gives the chassis the vehicle's inertia (the
    // unit inertia factors along the chassis axes, scaled by the chassis mass), resets
    // every wheel's state and the drivetrain state, then initialises the wheel collide.
    void init();

    // A copy of the vehicle for a cloned chassis: shares the set-up and the components,
    // copies every wheel's and the drivetrain's state, and gets a wheel collide of its
    // own (marked used) that works with the cloned phantoms.
    // NOTE: the console clone also takes references on its shared components; the port
    // instance does not own references.
    VehicleInstance* clone(sly::physics::Body* newChassis, const std::vector<sly::physics::Phantom*>& newPhantoms) const;

    // hkpVelocityAccumulator as the vehicle's friction solver uses it (hkVehicleFriction.h).
    using VelocityAccumulator = hk::vehicle::VelocityAccumulator;
    // The ground accumulator for a wheel standing on a fixed body: at rest, infinitely
    // heavy, identity frame. `ground` is not looked at.
    virtual void handleFixedGroundAccum(const sly::physics::Body* ground, VelocityAccumulator& accum) const;

    // One simulation step: wheel rays, ground queries, components, friction, then the new
    // velocities go onto the bodies.
    void stepVehicle(const StepInfo& stepInfo);
    // hkpAction::applyAction: the vehicle as a world action steps itself.
    void applyAction(const StepInfo& stepInfo);
    // The part of the step that only touches the vehicle itself, from what the wheels found:
    // updateComponents, then simulateVehicle. Vehicles may do this in parallel; the results
    // are applied afterwards.
    void stepVehicleUsingWheelCollideOutput(const StepInfo& stepInfo, const CollisionDetectionWheelOutput* cdInfo,
                                            VehicleJobResults& results);
    // Where to draw wheel `wheel` with the chassis at `chassisTransform`: at the end of its
    // suspension (never above the hard point), steered and rolled. The wheel model's axes are
    // the chassis's (forward, up, right).
    void calcCurrentPositionAndRotation(const ape::Matrix34& chassisTransform, int wheel, ape::Vec3& positionOut,
                                        ape::Vec4& rotationOut) const;
    // Feeds the step's wheel contacts to every component in turn (driver input,
    // steering, transmission, engine, brakes, suspension, aerodynamics) and sums each
    // wheel's driving and braking torque into a force at the tyre.
    void updateComponents(const StepInfo& stepInfo, const CollisionDetectionWheelOutput* cdInfo,
                          AerodynamicsDragOutput& aerodynamicsDragInfo, std::vector<float>& suspensionForceAtWheel,
                          std::vector<float>& totalLinearForceAtWheel);
    // Turns the component outputs into new chassis and ground velocities: suspension
    // and aerodynamic impulses, spin damping, the friction solver, then each wheel's
    // spin from the chassis motion over the ground.
    void simulateVehicle(const StepInfo& stepInfo, const AerodynamicsDragOutput& aerodynamicsDragInfo,
                         const std::vector<float>& suspensionForceAtWheel,
                         const std::vector<float>& totalLinearForceAtWheel, VehicleJobResults& results);
    // Sets the step's velocities on the chassis and grounds and applies the
    // suspension's push on dynamic grounds.
    void applyForcesFromStep(const VehicleJobResults& results);

    // The vehicle as the components see it.
    VehicleState buildVehicleState() const;

    sly::physics::Body* m_chassis = nullptr;
    WheelCollide* m_wheelCollide = nullptr;
    // The components (console +0x20..+0x44, +0x9C), shared with clones.
    DefaultAnalogDriverInput* m_driverInput = nullptr;
    DriverInputAnalogStatus* m_deviceStatus = nullptr;
    DefaultSteering* m_steering = nullptr;
    DefaultEngine* m_engine = nullptr;
    DefaultTransmission* m_transmission = nullptr;
    DefaultBrake* m_brake = nullptr;
    DefaultSuspension* m_suspension = nullptr;
    DefaultAerodynamics* m_aerodynamics = nullptr;
    DefaultVelocityDamper* m_velocityDamper = nullptr;
    // The friction solver's per-axle memory (console +0x54).
    FrictionStatus m_frictionStatus;
    bool m_tryingToReverse = false;   // +0xB0
    int m_numWheels = 0;   // console: m_data->m_numWheels

    // hkpVehicleInstance::WheelInfo: the world-space ends of each wheel's suspension ray.
    struct WheelInfo {
        ape::Vec3 hardPointWs;
        ape::Vec3 rayEndPointWs;
        ape::Vec3 suspensionDirectionWs;
        ape::Vec3 contactPosition{};      // +0x00 where the wheel touches the ground
        ape::Vec3 contactNormal{};        // +0x10
        float contactFriction = 0.0f;     // +0x20
        sly::physics::Body* contactBody = nullptr;   // +0x24
        std::uint32_t contactShapeKeys[8] = {0xFFFFFFFFu};   // +0x28
        float currentSuspensionLength = 0.0f;   // +0x70
        ape::Vec3 spinAxisCs{};           // +0x90
        ape::Vec3 spinAxisWs{};           // +0xA0
        ape::Vec4 steeringOrientationCs{0.0f, 0.0f, 0.0f, 1.0f};   // +0xB0 quaternion
        float spinVelocity = 0.0f;        // +0xC0 rad/s
        float noSlipIdealSpinVelocity = 0.0f;   // +0xC4
        float spinAngle = 0.0f;           // +0xC8
        float skidEnergyDensity = 0.0f;   // +0xCC how hard the tyre is skidding
        float sideForce = 0.0f;           // +0xD0
        float forwardSlipVelocity = 0.0f; // +0xD4
        float sideSlipVelocity = 0.0f;    // +0xD8
    };
    // The vehicle's set-up (console: m_data).
    const VehicleData* m_data = nullptr;
    // The suspension's rest length per wheel (console: m_suspension->m_wheelParams[i].m_length).
    std::vector<float> m_suspensionLengths;
    // Wheel radius per wheel (console: m_data->m_wheelParams[i].m_radius).
    std::vector<float> m_wheelRadii;
    // Each wheel's suspension hard point and direction in chassis space (console:
    // m_suspension->m_wheelParams[i].m_hardpointChassisSpace / m_directionChassisSpace).
    std::vector<ape::Vec3> m_hardpointsCs;
    std::vector<ape::Vec3> m_suspensionDirectionsCs;
    // Cosine of the steepest contact normal the suspension still takes fully
    // (console: m_data->m_normalClippingAngleCos).
    float m_normalClippingAngleCos = 0.1f;
    std::vector<WheelInfo> m_wheelsInfo;
    // Drivetrain state reset by init() (console +0xA0..+0xD4).
    std::vector<bool> m_isFixed;                       // +0xA0
    float m_wheelsTimeSinceMaxPedalInput = 0.0f;       // +0xAC
    float m_torque = 0.0f;                             // +0xB4
    float m_rpm = 0.0f;                                // +0xB8
    float m_mainSteeringAngle = 0.0f;                  // +0xBC
    float m_mainSteeringAngleAssumingNoReduction = 0.0f;   // +0xC0
    std::vector<float> m_wheelsSteeringAngle;          // +0xC4
    bool m_isReversing = false;                        // +0xD0
    std::int8_t m_currentGear = 0;                     // +0xD1
    bool m_delayed = false;                            // +0xD2
    float m_clutchDelayCountdown = 0.0f;               // +0xD4
};

// hkpVehicleDefaultSuspension: a spring and damper on every wheel. The rest lengths
// are the vehicle's (VehicleInstance::m_suspensionLengths, the hkpVehicleSuspension base
// part on the console).
class DefaultSuspension : public ReferencedObject {
public:
    // hkpVehicleDefaultSuspension::WheelSpringSuspensionParameters
    struct WheelSpringParameters {
        float strength = 0.0f;             // spring constant per unit of mass
        float dampingCompression = 0.0f;   // damping while the wheel closes on the ground
        float dampingRelaxation = 0.0f;    // damping while it moves away
    };

    // The force of each wheel's suspension, scaled by the chassis mass: the squeezed
    // spring pushes, the damper resists the closing speed; wheels in the air get none.
    // `deltaTime` is not used.
    void calcSuspension(float deltaTime, const VehicleInstance& vehicle, const CollisionDetectionWheelOutput* cdInfo,
                        float* suspensionForceOut) const;

    std::vector<WheelSpringParameters> m_wheelSpringParams;   // +0x14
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
    // Steps the given vehicles one after the other.
    static void stepVehicleArray(const std::vector<VehicleInstance*>& vehicles, const StepInfo& stepInfo);
    // Steps every registered vehicle whose chassis is awake.
    void stepVehicles(const StepInfo& stepInfo);
    // Appends the registered vehicles whose chassis is awake.
    void getActiveVehicles(std::vector<VehicleInstance*>& activeOut) const;
    // Prepares the wheel queries of each of `vehicles` for the coming collision step.
    static void updateBeforeCollisionDetection(const std::vector<VehicleInstance*>& vehicles);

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

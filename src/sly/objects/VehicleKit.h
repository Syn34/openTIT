// openTIT - The raycast vehicle kit the wheeled vehicles drive with.
//
// On the console a wheeled vehicle owns a Havok hkpVehicleInstance (0xD8
// bytes) built from separately allocated components: vehicle data (chassis
// frame, wheel parameters), an analog driver input (a game subclass, vtable
// 0x00B1B960), steering, engine, transmission, brakes, suspension,
// aerodynamics, velocity damper, wheel collision (raycasts), tyre marks and
// a driver input status. The game fills each component from its wheeled
// vehicle definition (WheeledVehicle::SetUpVehicleComponents, 0x00232F00).
//
// The port keeps the same breakdown as plain data: each struct below holds
// what the game writes into the matching Havok component, and VehicleSim.cpp
// hands it to the vehicle kit of middleware/havok before every step.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace sly {
namespace entity { class Entity; }
namespace objects {

struct PhysicsBody;

// Vehicle data (hkpVehicleData, 0x1A0 bytes).
struct VehicleKitData {
    // One wheel (WheelComponentParams, 0x28 bytes).
    struct Wheel {
        float radius = 0.0f;                       // +0x00
        float mass = 0.0f;                         // +0x04
        float width = 0.0f;                        // +0x08
        float friction = 0.0f;                     // +0x0C
        float viscosityFriction = 0.0f;            // +0x10
        float maxFriction = 0.0f;                  // +0x14
        float slipAngle = 0.0f;                    // +0x18
        float forceFeedbackMultiplier = 0.0f;      // +0x1C
        float maxContactBodyAcceleration = 0.0f;   // +0x20
        int8_t axle = 0;                           // +0x24
    };

    ape::Vec3 gravity{};                       // +0x10
    int8_t numWheels = 0;                      // +0x20
    // Chassis frame (+0x30): up, forward and right axes.
    ape::Vec3 up{}, forward{}, right{};
    float torqueRollFactor = 0.0f;             // +0x60
    float torquePitchFactor = 0.0f;            // +0x64
    float torqueYawFactor = 0.0f;              // +0x68
    float extraTorqueFactor = 0.0f;            // +0x6C
    float maxVelocityForPositionalFriction = 0.0f;   // +0x70
    float chassisUnitInertiaYaw = 0.0f;        // +0x74
    float chassisUnitInertiaRoll = 0.0f;       // +0x78
    float chassisUnitInertiaPitch = 0.0f;      // +0x7C
    float frictionEqualizer = 0.0f;            // +0x80
    float normalClippingAngleCos = 0.0f;       // +0x84
    float maxFrictionSolverMassRatio = 0.0f;   // +0x88
    std::vector<Wheel> wheels;                 // +0x8C
    std::vector<int8_t> numWheelsPerAxle;      // +0x98
};

struct RaycastVehicle;
struct VehicleDriverStatus;
class VehicleSimulation;   // VehicleSim.cpp

// What the driver input hands to the other components each step
// (hkpVehicleDriverInput::FilteredDriverInputOutput).
struct VehicleFilteredInput {
    float accelerator = 0.0f;                  // +0x00 0..1
    float brake = 0.0f;                        // +0x04 0..1
    float steering = 0.0f;                     // +0x08 -1..1
    bool handbrake = false;                    // +0x0C
    bool reverse = false;                      // +0x0D
};

// What the steering hands on (hkpVehicleSteering::SteeringAnglesOutput).
struct VehicleSteeringOutput {
    float mainAngle = 0.0f;                    // +0x00 after the speed reduction
    float mainAngleNoReduction = 0.0f;         // +0x04
    std::vector<float> wheelAngles;            // +0x08 per wheel
};

// Analog driver input (hkpVehicleDefaultAnalogDriverInput, 0x20 bytes; the
// game subclass, vtable 0x00B1B960, also knows its vehicle entity).
struct VehicleDriverInput {
    ~VehicleDriverInput();
    // The game's part, applied to what the default analog input made of the
    // driver status (`inOut`), the idle brake: a wheeled vehicle whose
    // <Controls> enable it (flag +0x37) and that stands with all wheels on
    // the ground and the throttle released (|y| < 0.05) brakes at least
    // min..max of its controls (+0x38/+0x3C) ramped in with t^4 over +0x40
    // seconds, with the handbrake once slower than 0.5 u/s; field_1C
    // counts the idle time (0 again otherwise).
    void CalcDriverInput(float dt, const RaycastVehicle& vehicle, const VehicleDriverStatus& status,
                         VehicleFilteredInput& inOut);

    float slopeChangePointX = 0.0f;            // +0x08
    float initialSlope = 0.0f;                 // +0x0C
    float deadZone = 0.0f;                     // +0x10
    bool autoReverse = false;                  // +0x14
    entity::Entity* owner = nullptr;           // +0x18 the game subclass's vehicle
    float field_1C = 0.0f;                     // +0x1C idle time of the idle brake
};

// Steering (hkpVehicleDefaultSteering; the game subclass, vtable
// 0x00B1B940, keeps the last output for the wheel visuals).
struct VehicleSteering {
    ~VehicleSteering();
    // The game's part: keeps what the default steering came up with.
    void CalcSteering(const VehicleSteeringOutput& output);

    float maxSteeringAngle = 0.0f;             // +0x08 radians
    float maxSpeedFullSteeringAngle = 0.0f;    // +0x0C
    std::vector<uint8_t> doesWheelSteer;       // +0x10
    float lastMainAngle = 0.0f;                // +0x1C game subclass: last output
    float lastMainAngleNoReduction = 0.0f;     // +0x20
    std::vector<float> lastWheelAngles;        // +0x24
};

// Engine (hkpVehicleDefaultEngine, 0x30 bytes).
struct VehicleEngine {
    float minRPM = 0.0f;                       // +0x08
    float optRPM = 0.0f;                       // +0x0C
    float maxRPM = 0.0f;                       // +0x10
    float maxTorque = 0.0f;                    // +0x14
    float torqueFactorAtMinRPM = 0.0f;         // +0x18
    float torqueFactorAtMaxRPM = 0.0f;         // +0x1C
    float resistanceFactorAtMinRPM = 0.0f;     // +0x20
    float resistanceFactorAtOptRPM = 0.0f;     // +0x24
    float resistanceFactorAtMaxRPM = 0.0f;     // +0x28
    float clutchSlipRPM = 0.0f;                // +0x2C
};

// Transmission (hkpVehicleDefaultTransmission, 0x34 bytes).
struct VehicleTransmission {
    float downshiftRPM = 0.0f;                 // +0x08
    float upshiftRPM = 0.0f;                   // +0x0C
    float primaryTransmissionRatio = 0.0f;     // +0x10
    float clutchDelayTime = 0.0f;              // +0x14
    float reverseGearRatio = 0.0f;             // +0x18
    std::vector<float> gearsRatio;             // +0x1C
    std::vector<float> wheelsTorqueRatio;      // +0x28
};

// The primary transmission ratio that gives `topSpeed` (mph) in the top
// gear at `maxRPM` with wheels of `wheelRadius` (hkpVehicleDefaultTransmission::
// calculatePrimaryTransmissionRatio, 0x009FDF0C).
float PrimaryTransmissionRatio(float topSpeed, float wheelRadius, float maxRPM, float topGearRatio);

// Brakes (hkpVehicleDefaultBrake, 0x18 bytes).
struct VehicleBrake {
    struct Wheel {
        float maxBreakingTorque = 0.0f;        // +0x00
        float minPedalInputToBlock = 0.0f;     // +0x04
        bool isConnectedToHandbrake = false;   // +0x08
    };
    std::vector<Wheel> wheels;                 // +0x08
    float wheelsMinTimeToBlock = 0.0f;         // +0x14
};

// Suspension (hkpVehicleDefaultSuspension, 0x20 bytes).
struct VehicleSuspension {
    struct Wheel {
        ape::Vec3 hardpointChassisSpace{};     // +0x00
        ape::Vec3 directionChassisSpace{};     // +0x10
        float length = 0.0f;                   // +0x20
    };
    struct Spring {
        float strength = 0.0f;                 // +0x00
        float dampingCompression = 0.0f;       // +0x04
        float dampingRelaxation = 0.0f;        // +0x08
    };
    std::vector<Wheel> wheels;                 // +0x08
    std::vector<Spring> springs;               // +0x14
};

// Aerodynamics (hkpVehicleDefaultAerodynamics, 0x30 bytes).
struct VehicleAerodynamics {
    float airDensity = 0.0f;                   // +0x08
    float frontalArea = 0.0f;                  // +0x0C
    float dragCoefficient = 0.0f;              // +0x10
    float liftCoefficient = 0.0f;              // +0x14
    ape::Vec3 extraGravity{};                  // +0x20
};

// Velocity damper (hkpVehicleDefaultVelocityDamper, 0x14 bytes).
struct VehicleVelocityDamper {
    float normalSpinDamping = 0.0f;            // +0x08
    float collisionSpinDamping = 0.0f;         // +0x0C
    float collisionThreshold = 0.0f;           // +0x10
};

// Wheel collision (hkpVehicleRaycastWheelCollide, 0x24 bytes).
struct VehicleWheelCollide {
    uint32_t filterInfo = 0;                   // +0x0C filter word of the wheel raycasts
};

// Tyre marks (hkpTyremarksInfo, 0x1C bytes): a strip of points per wheel.
struct VehicleTyremarks {
    VehicleTyremarks(const VehicleKitData& data, int pointsPerWheel);   // 0x009FE8B0
    float minTyremarkEnergy = 0.0f;            // +0x08
    float maxTyremarkEnergy = 0.0f;            // +0x0C
    int pointsPerWheel = 0;
    std::vector<std::vector<ape::Vec3>> strips;   // one per wheel
};

// Driver input status (hkpVehicleDriverInputAnalogStatus, 0x14 bytes, vehicle
// instance +0x9C): the stick and pedals the driver input reads.
struct VehicleDriverStatus {
    float positionX = 0.0f;                    // +0x04 steering
    float positionY = 0.0f;                    // +0x08 throttle (negative: brake / reverse)
    bool handbrakeButtonPressed = false;       // +0x0C
    bool reverseButtonPressed = false;         // +0x0D
    bool field_10 = false;                     // +0x10 NOTE: meaning unknown; set, the wheels are not placed
    bool field_11 = false;                     // +0x11 NOTE: as field_10
};

// What the game reads of a wheel after a step (hkpVehicleInstance::WheelInfo,
// 0xE0 bytes each from instance +0x48 on the console).
struct VehicleWheelState {
    bool inContact = false;                    // the wheel ray hit something (+0x24 contact body)
    ape::Vec3 contactPoint{};                  // where (world)
    ape::Vec3 contactNormal{};                 // ground normal (+0x10)
    float suspensionLength = 0.0f;             // current hardpoint-to-wheel-centre distance (+0x70)
    float steeringAngle = 0.0f;                // radians
    float spinVelocity = 0.0f;                 // radians per second (+0xC0)
    float spinAngle = 0.0f;                    // radians
    float skidEnergyDensity = 0.0f;            // how hard the tyre rubs on static ground (+0xCC)
    ape::Vec3 suspensionDirection{};           // world, unit, downwards (+0x80)
    float sideSlipVelocity = 0.0f;             // sideways sliding, signed (+0xD8)
};

// The vehicle instance (hkpVehicleInstance): the chassis body and the
// components, each made by WheeledVehicle::CreateVehicleComponents.
struct RaycastVehicle {
    explicit RaycastVehicle(PhysicsBody* chassisBody);
    ~RaycastVehicle();

    PhysicsBody* chassis = nullptr;                          // +0x18
    std::unique_ptr<VehicleKitData> data;                    // +0x1C
    std::unique_ptr<VehicleDriverInput> driverInput;         // +0x20
    std::unique_ptr<VehicleSteering> steering;               // +0x24
    std::unique_ptr<VehicleEngine> engine;                   // +0x28
    std::unique_ptr<VehicleTransmission> transmission;       // +0x2C
    std::unique_ptr<VehicleBrake> brake;                     // +0x30
    std::unique_ptr<VehicleSuspension> suspension;           // +0x34
    std::unique_ptr<VehicleAerodynamics> aerodynamics;       // +0x38
    std::unique_ptr<VehicleWheelCollide> wheelCollide;       // +0x3C
    std::unique_ptr<VehicleTyremarks> tyremarks;             // +0x40
    std::unique_ptr<VehicleVelocityDamper> velocityDamper;   // +0x44
    std::unique_ptr<VehicleDriverStatus> driverStatus;       // +0x9C
    bool tryingToReverse = false;                            // +0xB0 m_tryingToReverse

    // The vehicle kit's side of it, made by InitVehicle, and what it reports
    // after every step.
    std::unique_ptr<VehicleSimulation> simulation;
    std::vector<VehicleWheelState> wheelStates;
    float rpm = 0.0f;                                        // engine revolutions per minute
    int gear = 0;                                            // current forward gear
    bool reversing = false;
    float mainSteeringAngle = 0.0f;
    void* stepAction = nullptr;                              // the world action while stepped
};

// Readies the vehicle once its components are filled in
// (hkpVehicleInstance::init, virtual slot 9): the chassis gets the vehicle's
// inertia, the wheels and the drivetrain start at rest.
void InitVehicle(RaycastVehicle& vehicle);
// One step of the raycast vehicle (hkpVehicleInstance::applyAction): wheel
// rays and suspension, driver input, steering, engine and gearbox, brakes,
// tyre friction, aerodynamics and spin damping, applied to the chassis.
void StepVehicle(RaycastVehicle& vehicle, float dt);
// Where wheel `wheel` is: x forward, y up and z along the axle, steered and
// rolled (hkpVehicleInstance::calcCurrentPositionAndRotation, virtual slot 12).
// False before InitVehicle or the first step.
bool VehicleSimWheelFrame(const RaycastVehicle& vehicle, int wheel, ape::Matrix34& frame);
// Puts the vehicle into / takes it out of the game physics world's actions
// (hkpWorld::addAction / removeAction).
void AddVehicleToWorld(RaycastVehicle* vehicle);
void RemoveVehicleFromWorld(RaycastVehicle* vehicle);

} // namespace objects
} // namespace sly

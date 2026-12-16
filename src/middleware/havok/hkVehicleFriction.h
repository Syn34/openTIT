// hkVehicleFrictionDescription: the precomputed set-up of Havok's vehicle friction
// solver. A vehicle is reduced to two axles; for each the solver needs the wheel's
// surface inertia, how the chassis resists a sideways push at the axle's contact
// point, how the down force is shared between the axles, and a table that shapes the
// friction circle.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace hk::vehicle {

struct FrictionDescription {
    // Everything the description is built from (hkVehicleFrictionDescription::Cinfo).
    // Directions and positions are in world space.
    struct Cinfo {
        ape::Vec3 wheelPosition[2];        // +0x00 one representative wheel per axle
        ape::Vec3 chassisCenterOfMass;     // +0x20
        ape::Vec3 directionRight;          // +0x30 the sideways friction direction
        ape::Vec3 directionFront;          // +0x40
        ape::Vec3 directionUp;             // +0x50
        ape::Matrix34 chassisFrictionInertiaInv;   // +0x60 rows of the world-space matrix
        float chassisMassInv = 0.0f;       // +0x90
        float wheelAxleAngularInertia[2] = {};   // +0x94
        float wheelRadius[2] = {};         // +0x9C
        float frictionEqualizer = 0.0f;    // +0xA4
    };

    // hkVehicleFrictionDescription::AxisDescription (0x64 bytes on the console).
    struct AxisDescription {
        // y values of the friction circle sampled at xStart * xStep^i; the last one is 1.
        float frictionCircleYtab[16] = {};
        float xStep = 0.0f;
        float xStart = 0.0f;
        float wheelSurfaceInertia = 0.0f;
        float wheelSurfaceInertiaInv = 0.0f;
        float wheelChassisMassRatio = 0.0f;
        float wheelRadius = 0.0f;
        float wheelRadiusInv = 0.0f;
        // Share of the down force the axle keeps, and the share of the other axle's.
        float wheelDownForceFactor = 0.0f;
        float wheelDownForceSumFactor = 0.0f;
    };

    // Fills the description from `ci`.
    static void init(const Cinfo& ci, FrictionDescription& out);

    float wheelDistance = 0.0f;   // +0x00 distance between the axles along the front
    float chassisMassInv = 0.0f;  // +0x04
    AxisDescription axleDescr[2];   // +0x08
};


// hkpVelocityAccumulator as the vehicle friction solver sees a body: its velocities,
// its inverse inertia (xyz, in the core frame) and inverse mass (w), and the rotation
// that takes world directions into the core frame.
struct VelocityAccumulator {
    std::uint8_t type = 0;                 // +0x00 (1: a rigid body)
    std::uint8_t context = 0;              // +0x01
    std::uint32_t deactivationClass = 0;   // +0x08
    ape::Vec3 linearVelocity{};            // +0x10
    ape::Vec3 angularVelocity{};           // +0x20 core frame
    ape::Vec4 invMasses{};                 // +0x30 xyz inverse inertia, w inverse mass
    ape::Matrix34 coreFromWorld{};         // +0x40 rotation (translation unused)
    ape::Vec3 centerOfMassInWorld{};       // +0x70
};

// hkStepInfo as the solver reads it.
struct StepInfo {
    float deltaTime = 0.0f;
    float invDeltaTime = 0.0f;
};

// hkpVehicleFrictionSolverAxleParams (0x60 bytes): one axle, averaged over its wheels.
struct FrictionSolverAxleParams {
    ape::Vec3 contactPointWs{};             // +0x00
    ape::Vec3 constraintNormalWs{};         // +0x10 the sideways direction
    ape::Vec3 forwardDirWs{};               // +0x20
    VelocityAccumulator* groundObject = nullptr;                  // +0x30
    const VelocityAccumulator* groundObjectAtLastIntegration = nullptr;   // +0x34
    float frictionCoefficient = 0.0f;       // +0x38
    float viscosityFrictionCoefficient = 0.0f;   // +0x3C
    float maxFrictionCoefficient = 0.0f;    // +0x40
    float wheelDownForce = 0.0f;            // +0x44
    float forwardForce = 0.0f;              // +0x48 engine / brake force along forward
    float slipVelocityFactor = 0.0f;        // +0x4C chassis speed x slip angle
    bool wheelFixed = false;                // +0x50 the wheel is blocked (brakes)
};

// hkpVehicleFrictionSolverParams
struct FrictionSolverParams {
    FrictionSolverAxleParams axleParams[2];       // +0x00
    float maxVelocityForPositionalFriction = 0.0f;   // +0xC0
    VelocityAccumulator chassis;                  // +0xD0
    VelocityAccumulator chassisAtLastIntegration; // +0x150 (only the velocities are read)
};

// hkVehicleFrictionStatus: what the solver keeps per axle from step to step and reports.
struct FrictionStatus {
    struct AxisStatus {                     // 0x24 bytes
        float forwardSlipVelocity = 0.0f;   // +0x00
        float sideSlipVelocity = 0.0f;      // +0x04
        float skidEnergyDensity = 0.0f;     // +0x08
        float sideForce = 0.0f;             // +0x0C
        float delayedForwardImpulse = 0.0f; // +0x10 applied at the start of the next step
        float sideRhs = 0.0f;               // +0x14 accumulated positional error, sideways
        float forwardRhs = 0.0f;            // +0x18 ... and forwards
        float relativeSideForce = 0.0f;     // +0x1C share of the friction circle used
        float relativeForwardForce = 0.0f;  // +0x20
    };
    AxisStatus axis[2];
};

// hkVehicleStepFriction: the vehicle's two-axle friction solver. Solves the coupled
// sideways friction of both axles exactly, clips each axle's (forward, side) impulse to
// its friction circle, applies the sideways impulses to the chassis and ground now and
// keeps the forward impulses to apply at the start of the next step.
void stepFriction(const StepInfo& stepInfo, const FrictionDescription& descr, FrictionSolverParams& params,
                  FrictionStatus& status);

} // namespace hk::vehicle

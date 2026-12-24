// openTIT - Parts of the wheeled vehicle definition read from XML: the
// <Engine> and <Transmission> blocks of the definition's parser (0x0022DFD8).
// The fields follow the physics engine's default vehicle engine and
// transmission; names come from the attribute hashes where they are known,
// the rest keep their offset.
#pragma once

#include "ape/container/ApeTSortedMap.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>
#include <deque>

namespace ape::xml { class XmlElement; }
namespace ape::world { class ApeDef; }

namespace sly {
namespace objects {

// <Engine> (element 0x7A2AEE42, 0x68 bytes). Every attribute defaults to the
// value already held (the parent definition's); the member defaults are
// those of the definition description (0x0075CBEC).
struct WheeledVehicleEngineDesc {
    // Reads the attributes of `elem` (nothing without one); `root` is not
    // used. The attributes 0xB9929A14 / 0xFE6B4E76, when given, are stored
    // relative to MaxTorque (0x0022CDE4).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    float minRPM = 1000.0f;                     // +0x00 "MinRPM"
    float optimalRPM = 5500.0f;                 // +0x04 "OptimalRPM"
    float maxRPM = 7500.0f;                     // +0x08 "MaxRPM"
    float maxTorque = 500.0f;                   // +0x0C "MaxTorque"
    float field_10 = 0.0f;                      // +0x10 attribute 0xB9929A14
    float maxPitchAngle = 0.0f;                 // +0x14 attribute "MaxPitchAngle"
    float field_18 = 0.0f;                      // +0x18 attribute 0xFE6B4E76
    float torqueFactorAtMinRPM = 0.8f;          // +0x1C "TorqueFactorAtMinRPM"
    float torqueFactorAtMaxRPM = 0.8f;          // +0x20 "TorqueFactorAtMaxRPM"
    float resistanceFactorAtMinRPM = 0.05f;     // +0x24 "ResistanceFactorAtMinRPM"
    float resistanceFactorAtOptimalRPM = 0.1f;  // +0x28 "ResistanceFactorAtOptimalRPM"
    float resistanceFactorAtMaxRPM = 0.3f;      // +0x2C "ResistanceFactorAtMaxRPM"
    float clutchSlipRPM = 500.0f;               // +0x30 "ClutchSlipRPM"
    // +0x34..+0x54: attributes 0xC1430B1E, 0x199012B5, 0x3C62C907,
    // 0x5497B0D4, 0xA2F8435A, 0x41DDD71A, 0xE8255C41, 0xDB0B8253, 0x4B4910D7.
    // NOTE: names unknown.
    float field_34[9] = {130.0f, 0.0f, 0.0f, 0.0f, 15.0f, 1.0f, 0.0f, -1.0f, 0.0f};
    bool setMaxLinearVelocity = false;          // +0x58 attribute "SetMaxLinearVelocity"
    float field_5C = 0.0f;                      // +0x5C attribute 0x87B7924C
    float field_60 = 0.0f;                      // +0x60 attribute 0xDD3EA7BA
    float field_64 = 0.0f;                      // +0x64 attribute 0xCA98C11E
};

// <Transmission> block: shift points and the gear ratios (one <Gear Ratio=>
// child per forward gear, ratio 2 by default).
struct WheeledVehicleTransmissionDesc {
    // Reads the attributes and appends the gears of `elem` (nothing without
    // one); `root` is not used (0x0022D1E0).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    float downshiftRPM = 3500.0f;               // +0x00 "DownshiftRPM"
    float upshiftRPM = 6500.0f;                 // +0x04 "UpshiftRPM"
    float clutchDelayTime = 0.0f;               // +0x08 "ClutchDelayTime"
    float reverseGearRatio = 1.0f;              // +0x0C "ReverseGearRatio"
    ape::ApeTArray<float> gearRatios;           // +0x10
};

// <Controls> block (element 0x0CDB36B6, 0x48 bytes). NOTE: the attribute
// names are unknown; the fields keep their offsets.
struct WheeledVehicleControlsDesc {
    // Reads the attributes of `elem` (nothing without one), each defaulting
    // to the value held, except +0x10 and +0x14 which default to +0x0C; then
    // keeps +0x08 within 0..1 (0x0022A7B0). `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    // +0x00..+0x30: attributes 0x073FDA26, 0x828A472C, 0x830581A9,
    // 0x656C2768, 0x8CAF155E, 0xB12704BB, 0x20541870, 0x800468F9,
    // 0xE71A7685, 0xC5998708, 0x6F1FE90F, 0x78B2E37F, 0xE627F803.
    float values[13] = {10.0f, 10.0f, 0.0f, 0.2f, 0.2f, 0.2f, 0.0f, 4.0f, 4.0f, 4.0f, 0.5f, 0.5f, 0.5f};
    // +0x34..+0x37: attributes "AllowHandbrake", 0xAF71B899, 0xE36D9B92, 0xCBEB973F.
    bool flags[4] = {false, true, true, true};
    // +0x38..+0x40: attributes 0x2F0F9838, 0x1C738971, 0x5D88B981.
    float values38[3] = {0.0f, 1.0f, 1.0f};
    bool flag44 = true;                         // +0x44 attribute 0x4587F608
};

// One <Effect> child of the <Effects> block (element 0xEDA93D29, 0x40
// bytes): an effect placed on the vehicle. NOTE: most attribute names are
// unknown.
struct WheeledVehicleEffectDesc {
    // Reads the attributes of `elem` (nothing without one), each defaulting
    // to the value held; "Rot" (Euler angles in degrees) becomes the
    // rotation, and +0x2C / +0x30 are kept within 0..1 (0x00229F70).
    void Parse(ape::xml::XmlElement* elem);

    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x00 quaternion ("Rot")
    ape::Vec3 offset{};                          // +0x10 "Offset"
    uint32_t emitterDef = 0;                     // +0x20 attribute "EmitterDef" (hash)
    float field_24 = 0.0f;                       // +0x24 attribute 0x08DD8365
    float field_28 = 0.0f;                       // +0x28 attribute 0x12E79A42
    float field_2C = 0.0f;                       // +0x2C attribute 0xF7654CCA (0..1)
    float field_30 = 1.0f;                       // +0x30 attribute 0xF7654BDC (0..1)
    bool field_34 = true;                        // +0x34 attribute 0x5312BD7B
    bool field_35 = false;                       // +0x35 attribute 0x0F59A2EC
    bool field_36 = true;                        // +0x36 attribute 0x8B8C3D4B
    float field_38 = -1.0f;                      // +0x38 attribute 0x9526986B
    float field_3C = -1.0f;                      // +0x3C attribute 0x0FC125FC
};

// <Effects> block (element 0xBD7C04E2): the effects and six hashes.
struct WheeledVehicleEffectsDesc {
    // Reads the hashes and the float, then appends one effect per <Effect>
    // child (0x0022A310). `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);
    // Appends the effects of `from` to `to`; with `onlyField36` only those
    // with field_36 set (0x0022A610). NOTE: used when definitions inherit
    // or combine effect lists.
    static void AppendEffects(ape::ApeTArray<WheeledVehicleEffectDesc>& to,
                              const ape::ApeTArray<WheeledVehicleEffectDesc>& from, bool onlyField36);

    ape::ApeTArray<WheeledVehicleEffectDesc> effects;   // +0x00
    // +0x14..+0x28: attributes 0x1B080CD1, 0x29B8712A, 0xAEFB8B49,
    // 0x21EB6449, 0x6B85440E, 0x6350BDB4 (hashes). NOTE: names unknown.
    uint32_t hashes[6] = {};
    float field_2C = 0.0f;                       // +0x2C attribute 0xC4EC7385
};

// <Sounds> block (element 0x92234D44, 0x4C bytes): sound names and their
// values. NOTE: attribute names unknown; +0x0C/+0x10, +0x14/+0x18 and
// +0x1C/+0x20 look like sound / value pairs.
struct WheeledVehicleSoundsDesc {
    // Reads the attributes of `elem` (nothing without one), each defaulting
    // to the value held except +0x00, which is 0 when missing (0x00229CC4).
    // `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    uint32_t soundBank = 0;     // +0x00 attribute "SoundBank" (hash)
    uint32_t field_04 = 0;      // +0x04 attribute 0x736363FD (hash)
    float field_08 = 0.0f;      // +0x08 NOTE: not read; lowest engine band speed (mph) of UpdateEngineSounds
    uint32_t field_0C = 0;      // +0x0C attribute 0x35453DCF (hash)
    float field_10 = 0.0f;      // +0x10 attribute 0x7F549444: speed (mph) of engine band 1
    uint32_t field_14 = 0;      // +0x14 attribute 0x35454047 (hash)
    float field_18 = 0.0f;      // +0x18 attribute 0x52CCA2BC
    uint32_t field_1C = 0;      // +0x1C attribute 0x73609267 (hash)
    float field_20 = 0.0f;      // +0x20 attribute 0x9CD41A9E
    // +0x24..+0x34: attributes 0x79930AF1, 0x6E695AF2, 0xA26189D4,
    // 0x2289ADF9, 0x228D0181 (hashes).
    uint32_t hashes24[5] = {};
    // +0x38..+0x48 (defaults of the definition description).
    float field_38 = 0.4f;               // +0x38 attribute 0x37D348F8
    float impactSoundSpeed = 25.0f;      // +0x3C attribute 0x45C73F02: separating speed of a hit that plays the impact sound
    float impactSoundInterval = 0.5f;    // +0x40 attribute 0x85FDED67: time between impact sounds
    float field_44 = 25.0f;              // +0x44 attribute 0x459F3B32
    float field_48 = 0.5f;               // +0x48 attribute 0x012409E4
};

// One wheel of the vehicle definition (0x154 bytes, 0x160 in the arrays).
// Most fields follow the physics engine's vehicle wheel, brake and
// suspension settings; names come from the attributes where they are known.
struct WheeledVehicleWheelDesc {
    // Sets the defaults below and five empty effect lists (0x0022AB00).
    WheeledVehicleWheelDesc();
    WheeledVehicleWheelDesc(const WheeledVehicleWheelDesc&) = delete;
    WheeledVehicleWheelDesc& operator=(const WheeledVehicleWheelDesc&) = delete;
    // Takes the settings of `other` (a parent definition's wheel) and appends
    // its effect lists to these. +0x58 and +0x84..+0xA0 (with the friction
    // curve) are not copied (0x0022C01C).
    void CopyFrom(const WheeledVehicleWheelDesc& other);
    // Reads a <Wheel> element: first the wheel registered under "inherit",
    // then the child blocks; a "name" registers a copy for later wheels
    // (0x0022AD08). `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    ape::Vec3 rotation{};           // +0x00 attribute "VisualRot" (Euler angles; degrees in the XML)
    ape::Vec3 visualOffset{};       // +0x10 attribute "VisualOffset"
    uint32_t field_20 = 0;          // +0x20 attribute 0xDA62FB8A (hash)
    uint32_t field_24 = 0;          // +0x24 attribute 0x6EBA722C (hash)
    bool mirror = false;            // +0x28 attribute "Mirror"
    char rbDefName[0x21] = {};      // +0x29 "rbDefName"
    // +0x4C geometry definition of the wheel (attribute 0xA9F6D134), looked
    // up by the definition's constructor (+0x54); +0x50 holds a physics
    // object reference the definition releases.
    uint32_t geomName = 0;
    void* physicsObject = nullptr;  // +0x50
    ape::world::ApeDef* geomDef = nullptr;   // +0x54
    uint32_t field_58[2] = {};      // +0x58 NOTE: not set by the constructor
    float radius = 0.4f;            // +0x60 "Radius"
    float mass = 10.0f;             // +0x64 "Mass"
    float width = 0.2f;             // +0x68 "Width"
    float friction = 1.5f;          // +0x6C "Friction"
    float field_70 = -1.0f;         // +0x70 attribute 0xB41852CC
    float viscosityFriction = 0.25f;  // +0x74 attribute 0x0BAD15C7 (the vehicle data's)
    float maxFriction = 3.0f;       // +0x78 "maxFriction" (1.5 * 2 on the console)
    float slipAngle = 0.0f;         // +0x7C "slipAngle" (radians; degrees in the XML)
    float forceFeedbackMultiplier = 0.1f;      // +0x80
    float maxContactBodyAcceleration = 19.6f;  // +0x84 NOTE: twice the gravity, by the look of it
    float field_88 = 1.0f;          // +0x88 attribute 0x5B1809E3
    // +0x8C..+0xA0: the <Friction> children, two points of a friction curve
    // (angles in radians; the frictions default to friction / maxFriction).
    // NOTE: the names are guessed from the defaults.
    float lowAngle = -1.0f;         // +0x8C attribute 0xC213B9FF
    float lowFriction = -1.0f;      // +0x90 attribute 0xFD2FC1F9
    float lowMaxFriction = -1.0f;   // +0x94 attribute 0xEF327CDF
    float highAngle = -1.0f;        // +0x98 attribute 0x7CE4E051
    float highFriction = -1.0f;     // +0x9C attribute 0xFD66764B
    float highMaxFriction = -1.0f;  // +0xA0 attribute 0xCD348F4D
    bool steers = false;            // +0xA4 attribute 0x049A10B7: the wheel steers (also splits the wheelbase sums of the chassis)
    float torqueRatio = 0.2f;       // +0xA8 attribute 0xA4B1B821: the wheel's share of the engine torque
    float maxBreakingTorque = 1500.0f;      // +0xAC
    float minPedalInputToBlock = 0.9f;      // +0xB0
    bool isConnectedToHandbrake = false;    // +0xB4
    ape::Vec3 hardpointChassisSpace{};      // +0xC0
    ape::Vec3 directionChassisSpace{0.0f, -1.0f, 0.0f, 0.0f};   // +0xD0 straight down
    float springLength = 0.35f;             // +0xE0
    float springStrength = 50.0f;           // +0xE4
    float dampingCompression = 3.0f;        // +0xE8
    float dampingRelaxation = 3.0f;         // +0xEC
    ape::ApeTArray<WheeledVehicleEffectDesc> effects[5];   // +0xF0 (0x14 bytes each)

private:
    // The settings CopyFrom takes; with `onlyField36` only the effects with
    // field_36 set are appended (the "inherit" copy of Parse).
    void CopySettings(const WheeledVehicleWheelDesc& other, bool onlyField36);
};

// One <Axle> of the chassis (0x20 bytes): its wheels and a geometry.
struct WheeledVehicleAxleDesc {
    // Reads the axle attributes and appends one wheel per <Wheel> child,
    // adding each wheel's radius to *radiusSum (0x0022C2B0).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, float* radiusSum);

    std::deque<WheeledVehicleWheelDesc> wheels;   // +0x00 (array of 0x160-byte records)
    uint32_t geomName = 0;                  // +0x14 attribute 0xA9F6D134
    ape::world::ApeDef* geomDef = nullptr;  // +0x18 looked up by the definition's constructor
    bool mirror = false;                    // +0x1C attribute "Mirror"
};

// <Chassis> block (element 0x56D96206, 0xA4 bytes): the physics engine's
// vehicle data (chassis frame, torque factors, inertia, friction) and the
// axles. NOTE: names from the attributes where known.
struct WheeledVehicleChassisDesc {
    WheeledVehicleChassisDesc() = default;
    WheeledVehicleChassisDesc(const WheeledVehicleChassisDesc&) = delete;
    WheeledVehicleChassisDesc& operator=(const WheeledVehicleChassisDesc&) = delete;
    // Reads the attributes and up to two <Axle> children, then the average
    // wheel radius (0.4 without wheels) and the difference between the mean
    // hardpoint z of the wheels with steers and that of the others (the
    // wheelbase, by the look of it) (0x0022C840). `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);
    // Takes the values of `other` and appends copies of its axles and their
    // wheels (0x0022C4A8).
    void CopyFrom(const WheeledVehicleChassisDesc& other);

    ape::Vec3 axisX{1.0f, 0.0f, 0.0f, 0.0f};   // +0x00 attribute 0xB5DC4B5D (chassis frame)
    ape::Vec3 axisY{0.0f, 1.0f, 0.0f, 0.0f};   // +0x10 attribute 0xB5DC4B5E
    ape::Vec3 axisZ{0.0f, 0.0f, 1.0f, 0.0f};   // +0x20 attribute 0xB5DC4B5F
    float torqueRollFactor = 0.625f;           // +0x30
    float torquePitchFactor = 0.5f;            // +0x34
    float torqueYawFactor = 0.35f;             // +0x38
    float field_3C = 0.625f;                   // +0x3C attribute 0x2DD35596
    float field_40 = 0.5f;                     // +0x40 attribute 0x167F1025
    float extraTorqueFactor = -0.5f;           // +0x44
    float maxVelocityForPositionalFriction = 0.0f;   // +0x48
    float chassisUnitInertiaYaw = 1.0f;        // +0x4C
    float chassisUnitInertiaRoll = 1.0f;       // +0x50
    float chassisUnitInertiaPitch = 1.0f;      // +0x54
    float frictionEqualizer = 0.5f;            // +0x58
    float normalClippingAngleCos = 0.2f;       // +0x5C
    float maxFrictionSolverMassRatio = 30.0f;  // +0x60
    float chassisMass = 750.0f;                // +0x64
    float chassisFriction = 0.4f;              // +0x68 attribute "ChassisFriction"
    ape::Vec3 chassisCenterOfMass{0.0f, 0.143f, -0.037f, 0.0f};  // +0x70 attribute "chassisCenterOfMass" (0x3E126E98, 0xBD178D50)
    float chassisRestitution = 0.4f;           // +0x80 attribute "ChassisRestitution"
    std::deque<WheeledVehicleAxleDesc> axles;  // +0x84 (array of 0x20-byte records, at most two read)
    uint32_t wheelCount = 0;                   // +0x98 wheels on all axles
    float averageRadius = 0.4f;                // +0x9C
    float field_A0 = 0.0f;                     // +0xA0
};

// Wheel descriptions registered by name hash (the vehicle code's file-local
// map 0x01056C00, 4 entries to start with, bucket allocated): a named wheel
// of a definition can be inherited by later wheels.
ape::ApeTSortedMap<WheeledVehicleWheelDesc*>& WheelDescRegistry();
// Deletes every registered wheel description and empties the registry
// (0x00234558; run when the level's entities are unloaded).
void ClearWheelDescRegistry();

} // namespace objects
} // namespace sly
